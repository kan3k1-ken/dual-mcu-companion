package dev.companion.console.core.gateway

import dev.companion.console.core.model.AlarmItem
import dev.companion.console.core.model.AlarmSnapshot
import dev.companion.console.core.model.BioFactors
import dev.companion.console.core.model.BioKind
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.EnvironmentSnapshot
import dev.companion.console.core.model.IntentAck
import dev.companion.console.core.model.IntentTokens
import dev.companion.console.core.model.LoginGrant
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.MemberValidity
import dev.companion.console.core.model.MoodDay
import dev.companion.console.core.model.MoodToday
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.ProtocolTokens
import dev.companion.console.core.model.RadioChannelState
import dev.companion.console.core.model.RadioKind
import dev.companion.console.core.model.RadioSnapshot
import dev.companion.console.core.model.Role
import dev.companion.console.core.model.StatusSnapshot
import dev.companion.console.core.model.TextPoll
import kotlin.random.Random
import kotlinx.coroutines.delay

/**
 * Deterministic, bounded in-process gateway used while the Android lane is
 * developed in isolation. Every value it returns is clearly synthetic and is
 * NOT device evidence: it never proves server behavior, privacy state,
 * capture, UART delivery or U5 arbitration. Media requests fail closed with
 * server-shaped reason tokens because the lane must never fabricate media.
 *
 * Demo identities per ui-spec section 6: 8888 = administrator (爸爸),
 * 1234 = authorized member (妈妈). Mood / week / alarm data is synthetic demo
 * content and must keep being presented as 模拟演示, never as device evidence.
 */
class MockGateway : DeviceGateway {

    override val replySourceTag: String = "MOCK-DEMO"

    private val replies = LinkedHashMap<Long, String>()
    private val pollCounts = HashMap<Long, Int>()

    private val people = LinkedHashMap<String, Person>()
    private val alarms = LinkedHashMap<String, AlarmItem>()
    private var personCounter = 0
    private var wifiEnabled = true
    private var bluetoothEnabled = false

    init {
        upsert(
            Person(
                id = nextPersonId(),
                name = "爸爸",
                role = MemberRole.ADMIN,
                password = ADMIN_PASSWORD,
                validity = MemberValidity.FOREVER,
                permissions = PermissionKey.entries.toSet(),
                bio = BioFactors(face = true, voice = false, fingerprint = false),
            ),
        )
        upsert(
            Person(
                id = nextPersonId(),
                name = "妈妈",
                role = MemberRole.AUTHORIZED,
                password = MEMBER_PASSWORD,
                validity = MemberValidity.FOREVER,
                permissions = setOf(
                    PermissionKey.CHAT,
                    PermissionKey.VOICE,
                    PermissionKey.SCAN,
                    PermissionKey.ALARM,
                ),
                bio = BioFactors(face = true, voice = false, fingerprint = false),
            ),
        )
        upsertAlarm(AlarmItem(id = nextAlarmId(), time = "07:00", label = "工作日 · 叫我起床"))
    }

    // -- identity ------------------------------------------------------------

    override suspend fun loginPassword(config: ConnectionConfig, password: String): GatewayResult<LoginGrant> {
        delay(LOGIN_DELAY_MS)
        val trimmed = password.trim()
        return people.values.firstOrNull { it.password == trimmed }
            ?.let { GatewayResult.Ok(demoLoginGrant(it)) }
            ?: GatewayResult.Rejected(ProtocolTokens.AUTH_REQUIRED)
    }

    override suspend fun requestOwnerPairing(config: ConnectionConfig): GatewayResult<String> =
        GatewayResult.Rejected("ADMINISTRATOR_EXISTS")

    override suspend fun provisionOwner(
        config: ConnectionConfig,
        name: String,
        password: String,
        proof: String,
    ): GatewayResult<String> = GatewayResult.Rejected("ADMINISTRATOR_EXISTS")

    override suspend fun loginBiometric(kind: BioKind): GatewayResult<LoginGrant> {
        delay(BIO_DELAY_MS)
        // Demo semantics from the interactive prototype: face / voiceprint
        // recognize the authorized member, the local fingerprint stub unlocks
        // the administrator. Nothing here proves device-side recognition.
        val target = if (kind == BioKind.FINGERPRINT) MemberRole.ADMIN else MemberRole.AUTHORIZED
        return people.values.firstOrNull { it.role == target }
            ?.let { GatewayResult.Ok(demoLoginGrant(it)) }
            ?: GatewayResult.Rejected(ProtocolTokens.AUTH_REQUIRED)
    }

    private fun demoLoginGrant(person: Person): LoginGrant {
        val role = if (person.role == MemberRole.ADMIN) Role.ADMINISTRATOR else Role.AUTHORIZED_MEMBER
        return LoginGrant(
            person = person,
            session = DeviceSession(
                id = MOCK_SESSION_ID,
                role = role,
                startedMs = MOCK_STARTED_MS,
                temporaryPhotoGranted = false,
            ),
        )
    }

    // -- people management -----------------------------------------------------

    override suspend fun fetchMembers(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<List<Person>> =
        GatewayResult.Ok(people.values.filter { it.role == MemberRole.AUTHORIZED })

    override suspend fun addMember(
        config: ConnectionConfig,
        session: DeviceSession,
        draft: MemberDraft,
    ): GatewayResult<Person> {
        val password = generatePassword()
        val person = Person(
            id = nextPersonId(),
            name = draft.name.ifBlank { DEFAULT_MEMBER_NAME },
            role = MemberRole.AUTHORIZED,
            password = password,
            validity = draft.validity,
            permissions = draft.permissions,
        )
        upsert(person)
        return GatewayResult.Ok(person)
    }

    override suspend fun updateMember(
        config: ConnectionConfig,
        session: DeviceSession,
        member: Person,
    ): GatewayResult<Person> {
        if (!people.containsKey(member.id)) return GatewayResult.Rejected(ProtocolTokens.REJECTED)
        upsert(member)
        return GatewayResult.Ok(member)
    }

    override suspend fun resetMemberPassword(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<String> {
        val current = people[memberId] ?: return GatewayResult.Rejected(ProtocolTokens.REJECTED)
        val password = generatePassword(exclude = setOf(current.password))
        upsert(current.copy(password = password))
        return GatewayResult.Ok(password)
    }

    override suspend fun removeMember(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<Unit> {
        people.remove(memberId) ?: return GatewayResult.Rejected(ProtocolTokens.REJECTED)
        return GatewayResult.Ok(Unit)
    }

    // -- device-side controls ---------------------------------------------------

    override suspend fun fetchRadios(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<RadioSnapshot> = GatewayResult.Ok(currentRadios())

    override suspend fun setRadio(
        config: ConnectionConfig,
        session: DeviceSession,
        radio: RadioKind,
        enabled: Boolean,
    ): GatewayResult<RadioSnapshot> {
        delay(RADIO_DELAY_MS)
        when (radio) {
            RadioKind.WIFI -> wifiEnabled = enabled
            RadioKind.BLUETOOTH -> bluetoothEnabled = enabled
        }
        return GatewayResult.Ok(currentRadios())
    }

    private fun currentRadios(): RadioSnapshot = RadioSnapshot(
        wifi = RadioChannelState(
            enabled = wifiEnabled,
            status = if (wifiEnabled) "ONLINE" else "OFF",
        ),
        bluetooth = RadioChannelState(
            enabled = bluetoothEnabled,
            status = if (bluetoothEnabled) "ADVERTISING" else "OFF",
            reason = "OK",
        ),
    )

    override suspend fun enrollBiometric(kind: BioKind): GatewayResult<String> {
        delay(ENROLL_DELAY_MS)
        return GatewayResult.Ok("OK")
    }

    // -- mood projections (synthetic) --------------------------------------------

    override suspend fun fetchMoodToday(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<MoodToday> = GatewayResult.Ok(
        MoodToday(valence = 320, arousal = 420, confidence = 800, relationshipBand = "KNOWN"),
    )

    override suspend fun fetchMoodWeek(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<List<MoodDay>> = GatewayResult.Ok(DEMO_WEEK)

    // -- alarms -------------------------------------------------------------------

    override suspend fun fetchAlarms(
        config: ConnectionConfig, session: DeviceSession,
    ): GatewayResult<AlarmSnapshot> = GatewayResult.Ok(AlarmSnapshot(alarms.values.toList(), true))

    override suspend fun syncAlarmClock(
        config: ConnectionConfig, session: DeviceSession, unixSeconds: Long, utcOffsetMinutes: Int,
    ): GatewayResult<Unit> = GatewayResult.Ok(Unit)

    override suspend fun upsertAlarm(
        config: ConnectionConfig, session: DeviceSession, alarm: AlarmItem,
    ): GatewayResult<AlarmItem> {
        upsertAlarm(alarm)
        return GatewayResult.Ok(alarm)
    }

    override suspend fun removeAlarm(
        config: ConnectionConfig, session: DeviceSession, alarmId: String,
    ): GatewayResult<Unit> {
        alarms.remove(alarmId)
        return GatewayResult.Ok(Unit)
    }

    // -- verified S3 LAN HTTP runtime ---------------------------------------------

    override suspend fun startSession(config: ConnectionConfig, role: Role): GatewayResult<DeviceSession> =
        GatewayResult.Ok(
            DeviceSession(
                id = MOCK_SESSION_ID,
                role = role,
                startedMs = MOCK_STARTED_MS,
                temporaryPhotoGranted = role == Role.TEMPORARY_VISITOR,
            ),
        )

    override suspend fun fetchStatus(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<StatusSnapshot> = GatewayResult.Ok(
        StatusSnapshot(
            s3Network = "ONLINE",
            u5Link = "AVAILABLE",
            esp12fNetwork = "OFFLINE",
            camera = "PRIVACY_DISABLED",
            microphone = "PRIVACY_DISABLED",
            mobility = "MOBILITY_NOT_INSTALLED",
        ),
    )

    override suspend fun fetchEnvironment(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<EnvironmentSnapshot> = GatewayResult.Ok(
        EnvironmentSnapshot(
            state = "NOT_AVAILABLE",
            reason = null,
            temperatureMilliC = null,
            humidityMilliPercent = null,
        ),
    )

    override suspend fun submitText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        text: String,
    ): GatewayResult<Long> {
        rememberReply(requestId, "MOCK_ECHO: $text")
        return GatewayResult.Ok(requestId)
    }

    override suspend fun pollText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<TextPoll> {
        val polls = (pollCounts[requestId] ?: 0) + 1
        pollCounts[requestId] = polls
        return if (polls <= MOCK_PENDING_POLLS) {
            GatewayResult.Ok(TextPoll(state = "PENDING", text = null, reason = null))
        } else {
            GatewayResult.Ok(TextPoll(state = "COMPLETED", text = replies[requestId] ?: "MOCK_ECHO", reason = null))
        }
    }

    override suspend fun requestPhoto(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<ByteArray> = GatewayResult.Rejected("PRIVACY_DISABLED")

    override suspend fun streamVideo(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        fps: Int,
        frames: Int,
        onFrame: (ByteArray) -> Unit,
    ): GatewayResult<Int> = GatewayResult.Rejected("CAMERA_PROVIDER_UNAVAILABLE")

    override suspend fun sendIntent(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        intent: String,
    ): GatewayResult<IntentAck> = if (intent == IntentTokens.STOP) {
        GatewayResult.Ok(
            IntentAck(
                decision = "ACCEPTED",
                reason = "QUEUED",
                intentQueued = true,
                u5DecisionPending = true,
            ),
        )
    } else {
        GatewayResult.Ok(
            IntentAck(
                decision = "REJECTED",
                reason = "MOBILITY_NOT_INSTALLED",
                intentQueued = false,
                u5DecisionPending = false,
            ),
        )
    }

    // -- helpers ---------------------------------------------------------------

    private fun upsert(person: Person) {
        people[person.id] = person
    }

    private fun upsertAlarm(item: AlarmItem) {
        alarms[item.id] = item
    }

    private fun nextPersonId(): String = "p${++personCounter}"

    private fun nextAlarmId(): String = (++personCounter).toString()

    /** 4-digit demo password that does not collide with existing ones. */
    private fun generatePassword(exclude: Set<String> = people.values.map { it.password }.toSet()): String {
        repeat(PASSWORD_ATTEMPTS) {
            val candidate = (MIN_PASSWORD + Random.nextInt(PASSWORD_SPAN)).toString()
            if (candidate !in exclude) return candidate
        }
        return FALLBACK_PASSWORD
    }

    private fun rememberReply(requestId: Long, reply: String) {
        if (replies.size >= MAX_PENDING) {
            val oldest = replies.keys.firstOrNull()
            if (oldest != null) {
                replies.remove(oldest)
                pollCounts.remove(oldest)
            }
        }
        replies[requestId] = reply
    }

    private companion object {
        const val ADMIN_PASSWORD = "8888"
        const val MEMBER_PASSWORD = "1234"
        const val MOCK_SESSION_ID = 1L
        const val MOCK_STARTED_MS = 0L
        const val MOCK_PENDING_POLLS = 2
        const val MAX_PENDING = 8
        const val LOGIN_DELAY_MS = 250L
        const val BIO_DELAY_MS = 400L
        const val RADIO_DELAY_MS = 150L
        const val ENROLL_DELAY_MS = 300L
        const val MIN_PASSWORD = 1000
        const val PASSWORD_SPAN = 9000
        const val PASSWORD_ATTEMPTS = 32
        const val FALLBACK_PASSWORD = "4827"
        const val DEFAULT_MEMBER_NAME = "新人员"

        val DEMO_WEEK = listOf(
            MoodDay("一", 120, 300),
            MoodDay("二", 340, 520),
            MoodDay("三", -80, 180),
            MoodDay("四", 60, 260),
            MoodDay("五", 420, 560),
            MoodDay("六", 500, 700),
            MoodDay("日", 320, 420),
        )
    }
}
