package dev.companion.console.data

import dev.companion.console.core.SessionPreferences
import dev.companion.console.core.gateway.DeviceGateway
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.AlarmItem
import dev.companion.console.core.model.AlarmSnapshot
import dev.companion.console.core.model.BioKind
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.EnvironmentSnapshot
import dev.companion.console.core.model.IntentAck
import dev.companion.console.core.model.IntentTokens
import dev.companion.console.core.model.LoginGrant
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.MoodDay
import dev.companion.console.core.model.MoodToday
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.ProtocolTokens
import dev.companion.console.core.model.RadioKind
import dev.companion.console.core.model.RadioSnapshot
import dev.companion.console.core.model.Role
import dev.companion.console.core.model.StatusSnapshot
import java.time.ZonedDateTime
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/** No sessions survive process death by design: a cold start always shows S0 login. */
sealed interface ConnectionState {
    data object Disconnected : ConnectionState
    data class Connected(
        val config: ConnectionConfig,
        val session: DeviceSession,
        val person: Person,
    ) : ConnectionState
}

sealed interface TextOutcome {
    data class Reply(
        val text: String,
        val sourceTag: String,
        val reason: String?,
    ) : TextOutcome

    data class Failed(val reason: String) : TextOutcome
    data object Pending : TextOutcome
}

/**
 * Console-side orchestration over the transport-neutral gateway: identity
 * login, session lifecycle, bounded chat polling, media requests, people and
 * mood projections, and the single admitted STOP intent. The repository never
 * invents device facts; failures surface as stable tokens.
 */
class ConsoleRepository(
    private val gateway: DeviceGateway,
    private val preferences: SessionPreferences,
) {

    private val _sessionState = MutableStateFlow<ConnectionState>(ConnectionState.Disconnected)
    val sessionState: StateFlow<ConnectionState> = _sessionState.asStateFlow()
    private val identityLock = Any()
    private var identityGeneration = 0L

    private val requestCounter = AtomicInteger(
        ((System.currentTimeMillis() and POSITIVE_INT_MASK).toInt()).coerceAtLeast(1),
    )

    private fun connected(): ConnectionState.Connected? =
        _sessionState.value as? ConnectionState.Connected

    fun currentPerson(): Person? = connected()?.person

    fun currentBaseUrl(): String = preferences.baseUrl

    fun configureDevice(baseUrl: String) {
        synchronized(identityLock) {
            val previous = connectionConfig()
            preferences.baseUrl = baseUrl.trim().trimEnd('/')
            if (connectionConfig() != previous) identityGeneration++
        }
    }

    // -- identity ---------------------------------------------------------------

    suspend fun loginWithPassword(password: String): GatewayResult<Person> {
        val attempt = beginIdentityAttempt()
        return acceptLogin(attempt, gateway.loginPassword(attempt.config, password))
    }

    private data class IdentityAttempt(val config: ConnectionConfig, val generation: Long)

    private fun beginIdentityAttempt() = synchronized(identityLock) {
        IdentityAttempt(connectionConfig(), ++identityGeneration)
    }

    private fun attemptIsCurrent(attempt: IdentityAttempt) =
        identityGeneration == attempt.generation && connectionConfig() == attempt.config

    private fun acceptLogin(
        attempt: IdentityAttempt,
        result: GatewayResult<LoginGrant>,
    ): GatewayResult<Person> = synchronized(identityLock) {
        if (!attemptIsCurrent(attempt)) return@synchronized GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED)
        when (result) {
            is GatewayResult.Ok -> {
                enterSession(attempt.config, result.value)
                GatewayResult.Ok(result.value.person)
            }
            is GatewayResult.Rejected -> result
            is GatewayResult.Offline -> result
            is GatewayResult.Malformed -> GatewayResult.Malformed
        }
    }

    suspend fun requestOwnerPairing(): GatewayResult<String> =
        gateway.requestOwnerPairing(connectionConfig())

    suspend fun provisionOwner(name: String, password: String, proof: String): GatewayResult<Person> {
        val attempt = beginIdentityAttempt()
        val result = provisionAndLoginOwner(gateway, attempt.config, name, password, proof) {
            synchronized(identityLock) { attemptIsCurrent(attempt) }
        }
        return acceptLogin(attempt, result)
    }

    private fun connectionConfig(): ConnectionConfig =
        ConnectionConfig(preferences.baseUrl.ifEmpty { DEFAULT_BASE_URL })

    suspend fun loginWithBiometric(kind: BioKind): GatewayResult<Person> {
        val attempt = beginIdentityAttempt()
        return acceptLogin(attempt, gateway.loginBiometric(kind))
    }

    fun disconnect() {
        synchronized(identityLock) {
            identityGeneration++
            _sessionState.value = ConnectionState.Disconnected
        }
    }

    private fun enterSession(config: ConnectionConfig, grant: LoginGrant) {
        preferences.baseUrl = config.baseUrl
        preferences.sessionId = grant.session.id
        preferences.roleWire = grant.session.role.wireValue
        _sessionState.value = ConnectionState.Connected(
            config = config,
            session = grant.session,
            person = grant.person,
        )
    }

    // -- device readouts ----------------------------------------------------------

    suspend fun status(): GatewayResult<StatusSnapshot> =
        withConnection { config, session -> gateway.fetchStatus(config, session) }

    suspend fun environment(): GatewayResult<EnvironmentSnapshot> =
        withConnection { config, session -> gateway.fetchEnvironment(config, session) }

    // -- chat ------------------------------------------------------------------------

    suspend fun sendText(text: String): TextOutcome {
        val (config, session) = when (val pair = activePair()) {
            is GatewayResult.Ok -> pair.value
            is GatewayResult.Rejected -> return TextOutcome.Failed(pair.reason)
            is GatewayResult.Offline -> return TextOutcome.Failed(ProtocolTokens.OFFLINE)
            is GatewayResult.Malformed -> return TextOutcome.Failed(ProtocolTokens.MALFORMED_RESPONSE)
        }
        val requestId = nextRequestId()
        return when (val submitted = gateway.submitText(config, session, requestId, text)) {
            is GatewayResult.Ok -> pollChat(config, session, requestId)
            is GatewayResult.Rejected -> TextOutcome.Failed(submitted.reason)
            is GatewayResult.Offline -> TextOutcome.Failed(ProtocolTokens.OFFLINE)
            is GatewayResult.Malformed -> TextOutcome.Failed(ProtocolTokens.MALFORMED_RESPONSE)
        }
    }

    // -- media ------------------------------------------------------------------------

    suspend fun requestPhoto(): GatewayResult<ByteArray> {
        val (config, session) = when (val pair = activePair()) {
            is GatewayResult.Ok -> pair.value
            is GatewayResult.Rejected -> return pair
            is GatewayResult.Offline -> return pair
            is GatewayResult.Malformed -> return pair
        }
        return gateway.requestPhoto(config, session, nextRequestId())
    }

    /**
     * Delivers JPEG frames through [onFrame]. frames=0 selects the server's
     * administrator live session. Cancelling the caller closes the connection.
     */
    suspend fun streamLiveClip(
        fps: Int = LIVE_CLIP_FPS,
        frames: Int = LIVE_CLIP_FRAMES,
        onFrame: (ByteArray) -> Unit,
    ): GatewayResult<Int> {
        val (config, session) = when (val pair = activePair()) {
            is GatewayResult.Ok -> pair.value
            is GatewayResult.Rejected -> return pair
            is GatewayResult.Offline -> return pair
            is GatewayResult.Malformed -> return pair
        }
        return gateway.streamVideo(config, session, nextRequestId(), fps, frames, onFrame)
    }

    // -- STOP (never permission-gated) -----------------------------------------------

    suspend fun sendStop(): GatewayResult<IntentAck> {
        val (config, session) = when (val pair = activePair()) {
            is GatewayResult.Ok -> pair.value
            is GatewayResult.Rejected -> return pair
            is GatewayResult.Offline -> return pair
            is GatewayResult.Malformed -> return pair
        }
        return gateway.sendIntent(config, session, nextRequestId(), IntentTokens.STOP)
    }

    // -- people management -------------------------------------------------------------

    suspend fun members(): GatewayResult<List<Person>> =
        withConnection { config, session -> gateway.fetchMembers(config, session) }

    suspend fun addMember(draft: MemberDraft): GatewayResult<Person> =
        withConnection { config, session -> gateway.addMember(config, session, draft) }

    suspend fun updateMember(member: Person): GatewayResult<Person> =
        withConnection { config, session -> gateway.updateMember(config, session, member) }

    suspend fun resetMemberPassword(memberId: String): GatewayResult<String> =
        withConnection { config, session -> gateway.resetMemberPassword(config, session, memberId) }

    suspend fun removeMember(memberId: String): GatewayResult<Unit> =
        withConnection { config, session -> gateway.removeMember(config, session, memberId) }

    // -- device controls / enrollments ---------------------------------------------------

    suspend fun radios(): GatewayResult<RadioSnapshot> =
        withConnection { config, session -> gateway.fetchRadios(config, session) }

    suspend fun setRadio(radio: RadioKind, enabled: Boolean): GatewayResult<RadioSnapshot> =
        withConnection { config, session -> gateway.setRadio(config, session, radio, enabled) }

    suspend fun enrollBiometric(kind: BioKind): GatewayResult<String> = gateway.enrollBiometric(kind)

    // -- mood projections ------------------------------------------------------------------

    suspend fun moodToday(): GatewayResult<MoodToday> =
        withConnection { config, session -> gateway.fetchMoodToday(config, session) }

    suspend fun moodWeek(): GatewayResult<List<MoodDay>> =
        withConnection { config, session -> gateway.fetchMoodWeek(config, session) }

    // -- alarms ------------------------------------------------------------------------------

    suspend fun alarms(): GatewayResult<AlarmSnapshot> =
        withConnection { config, session ->
            val now = ZonedDateTime.now()
            when (val result = gateway.syncAlarmClock(config, session, now.toEpochSecond(), now.offset.totalSeconds / 60)) {
                is GatewayResult.Ok -> gateway.fetchAlarms(config, session)
                is GatewayResult.Rejected -> result
                is GatewayResult.Offline -> result
                is GatewayResult.Malformed -> result
            }
        }

    suspend fun upsertAlarm(alarm: AlarmItem): GatewayResult<AlarmItem> =
        withConnection { config, session -> gateway.upsertAlarm(config, session, alarm) }

    suspend fun removeAlarm(alarmId: String): GatewayResult<Unit> =
        withConnection { config, session -> gateway.removeAlarm(config, session, alarmId) }

    // -- helpers ---------------------------------------------------------------------------

    private suspend fun <T> withConnection(
        block: suspend (ConnectionConfig, DeviceSession) -> GatewayResult<T>,
    ): GatewayResult<T> = when (val pair = activePair()) {
        is GatewayResult.Ok -> block(pair.value.first, pair.value.second)
        is GatewayResult.Rejected -> pair
        is GatewayResult.Offline -> pair
        is GatewayResult.Malformed -> pair
    }

    private fun activePair(): GatewayResult<Pair<ConnectionConfig, DeviceSession>> {
        val connected = connected() ?: return GatewayResult.Rejected(ProtocolTokens.AUTH_REQUIRED)
        return GatewayResult.Ok(connected.config to connected.session)
    }

    private suspend fun pollChat(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): TextOutcome {
        repeat(CHAT_POLL_ATTEMPTS) {
            when (val poll = gateway.pollText(config, session, requestId)) {
                is GatewayResult.Ok -> {
                    val value = poll.value
                    when (value.state) {
                        ProtocolTokens.COMPLETED -> return TextOutcome.Reply(
                            text = value.text ?: "",
                            sourceTag = gateway.replySourceTag,
                            reason = value.reason,
                        )
                        ProtocolTokens.REJECTED -> return TextOutcome.Failed(value.reason ?: value.state)
                    }
                }
                is GatewayResult.Rejected -> return TextOutcome.Failed(poll.reason)
                is GatewayResult.Offline -> return TextOutcome.Failed(ProtocolTokens.OFFLINE)
                is GatewayResult.Malformed -> return TextOutcome.Failed(ProtocolTokens.MALFORMED_RESPONSE)
            }
            delay(CHAT_POLL_INTERVAL_MS)
        }
        return TextOutcome.Pending
    }

    private fun nextRequestId(): Long = requestCounter.updateAndGet { current ->
        if (current >= Int.MAX_VALUE - 1) 1 else current + 1
    }.toLong()

    private companion object {
        const val CHAT_POLL_ATTEMPTS = 30
        const val CHAT_POLL_INTERVAL_MS = 500L
        const val LIVE_CLIP_FPS = 2
        const val LIVE_CLIP_FRAMES = 6
        const val POSITIVE_INT_MASK = 0x7FFFFFFFL
        const val DEFAULT_BASE_URL = "http://192.168.4.1"
    }
}
