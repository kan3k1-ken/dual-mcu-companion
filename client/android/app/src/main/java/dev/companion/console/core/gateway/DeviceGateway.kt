package dev.companion.console.core.gateway

import dev.companion.console.core.model.AlarmItem
import dev.companion.console.core.model.AlarmSnapshot
import dev.companion.console.core.model.BioKind
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.EnvironmentSnapshot
import dev.companion.console.core.model.IntentAck
import dev.companion.console.core.model.LoginGrant
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MoodDay
import dev.companion.console.core.model.MoodToday
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.RadioKind
import dev.companion.console.core.model.RadioSnapshot
import dev.companion.console.core.model.Role
import dev.companion.console.core.model.StatusSnapshot
import dev.companion.console.core.model.TextPoll

/**
 * Transport-neutral console boundary, aligned to the verified S3 LAN HTTP
 * contract. Implementations never fabricate device facts: every result is a
 * server-owned value, a stable reason token, or a transport failure.
 *
 * The identity/people/mood/alarm operations describe the designed product
 * surface of ui-spec sections 2/4/5; where the real server has no route yet,
 * [LanHttpGateway] answers with the stable token AWAITING_API and only the
 * mock provides local demo behavior.
 */
sealed interface GatewayResult<out T> {
    data class Ok<T>(val value: T) : GatewayResult<T>
    data class Rejected(val reason: String) : GatewayResult<Nothing>
    data class Offline(val detail: String? = null) : GatewayResult<Nothing>
    data object Malformed : GatewayResult<Nothing>
}

interface DeviceGateway {

    /**
     * Where console replies come from on this transport: the S3 online AI for
     * the LAN runtime, or an explicitly synthetic demo tag for the mock.
     */
    val replySourceTag: String

    // -- identity ------------------------------------------------------------

    /** Issues a session on the explicitly configured device using its account PIN. */
    suspend fun loginPassword(config: ConnectionConfig, password: String): GatewayResult<LoginGrant>

    /** Starts the serial-only pairing window used by first-owner setup. */
    suspend fun requestOwnerPairing(config: ConnectionConfig): GatewayResult<String>

    /** Returns PENDING until the U5 profile and S3 activation record are durable. */
    suspend fun provisionOwner(
        config: ConnectionConfig,
        name: String,
        password: String,
        proof: String,
    ): GatewayResult<String>

    /** Device-side face or voiceprint sign-in. Local fingerprint unlock stays in the app. */
    suspend fun loginBiometric(kind: BioKind): GatewayResult<LoginGrant>

    // -- people management (admin only) ---------------------------------------

    suspend fun fetchMembers(config: ConnectionConfig, session: DeviceSession): GatewayResult<List<Person>>

    suspend fun addMember(
        config: ConnectionConfig,
        session: DeviceSession,
        draft: MemberDraft,
    ): GatewayResult<Person>

    suspend fun updateMember(
        config: ConnectionConfig,
        session: DeviceSession,
        member: Person,
    ): GatewayResult<Person>

    suspend fun resetMemberPassword(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<String>

    suspend fun removeMember(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<Unit>

    // -- device-side controls --------------------------------------------------

    /** Observed Wi-Fi / Bluetooth radio status from the device. */
    suspend fun fetchRadios(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<RadioSnapshot>

    /** Wi-Fi / Bluetooth toggle request; returns the refreshed radio snapshot. */
    suspend fun setRadio(
        config: ConnectionConfig,
        session: DeviceSession,
        radio: RadioKind,
        enabled: Boolean,
    ): GatewayResult<RadioSnapshot>

    /** Device-side biometric enrollment for the signed-in person. */
    suspend fun enrollBiometric(kind: BioKind): GatewayResult<String>

    // -- U5-owned mood projections --------------------------------------------

    suspend fun fetchMoodToday(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<MoodToday>

    suspend fun fetchMoodWeek(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<List<MoodDay>>

    // -- device-owned daily alarms --------------------------------------------

    suspend fun fetchAlarms(config: ConnectionConfig, session: DeviceSession): GatewayResult<AlarmSnapshot>

    suspend fun syncAlarmClock(
        config: ConnectionConfig, session: DeviceSession, unixSeconds: Long, utcOffsetMinutes: Int,
    ): GatewayResult<Unit>

    suspend fun upsertAlarm(
        config: ConnectionConfig, session: DeviceSession, alarm: AlarmItem,
    ): GatewayResult<AlarmItem>

    suspend fun removeAlarm(
        config: ConnectionConfig, session: DeviceSession, alarmId: String,
    ): GatewayResult<Unit>

    // -- verified S3 LAN HTTP runtime ------------------------------------------

    /** The designed session bootstrap route: POST /api/v1/session with a declared role. */
    suspend fun startSession(config: ConnectionConfig, role: Role): GatewayResult<DeviceSession>

    suspend fun fetchStatus(config: ConnectionConfig, session: DeviceSession): GatewayResult<StatusSnapshot>

    suspend fun fetchEnvironment(config: ConnectionConfig, session: DeviceSession): GatewayResult<EnvironmentSnapshot>

    suspend fun submitText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        text: String,
    ): GatewayResult<Long>

    suspend fun pollText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<TextPoll>

    /** One bounded current photo (raw JPEG bytes) or a stable rejection reason. */
    suspend fun requestPhoto(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<ByteArray>

    /**
     * Delivers MJPEG frames at fps<=5. Positive frame counts request a bounded
     * clip. frames=0 requests an administrator live session until cancellation
     * or server-side privacy, authorization, resource, or link termination.
     */
    suspend fun streamVideo(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        fps: Int,
        frames: Int,
        onFrame: (ByteArray) -> Unit,
    ): GatewayResult<Int>

    suspend fun sendIntent(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        intent: String,
    ): GatewayResult<IntentAck>
}
