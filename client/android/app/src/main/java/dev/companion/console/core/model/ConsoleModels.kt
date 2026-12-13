package dev.companion.console.core.model

/**
 * Domain vocabulary shared by both gateways. Wire token values mirror the
 * server-owned stable reason tokens documented in the S3 LAN HTTP runtime;
 * they are displayed verbatim in the console and never translated or
 * substituted with invented values.
 */

/** Roles the designed session bootstrap route can issue. */
enum class Role(val wireValue: String) {
    TEMPORARY_VISITOR("temporary_visitor"),
    AUTHORIZED_MEMBER("authorized_member"),
    ADMINISTRATOR("administrator");

    companion object {
        fun fromWire(value: String?): Role? = entries.firstOrNull { it.wireValue == value }
    }
}

/**
 * Declared high-level intents from the shared companion contract. The console
 * only ever admits STOP, which every session role may send. Motion intents
 * stay server/U5-owned and would be rejected with MOBILITY_NOT_INSTALLED.
 */
object IntentTokens {
    const val STOP = "STOP"
}

/** Stable reason tokens plus the few app-local tokens documented in the README. */
object ProtocolTokens {
    const val OFFLINE = "OFFLINE"
    const val MALFORMED_RESPONSE = "MALFORMED_RESPONSE"
    const val MALFORMED_REQUEST = "MALFORMED_REQUEST"
    const val DEVICE_CHANGED = "DEVICE_CHANGED"
    const val AUTH_REQUIRED = "AUTH_REQUIRED"
    const val PENDING = "PENDING"
    const val QUEUED = "QUEUED"
    const val COMPLETED = "COMPLETED"
    const val REJECTED = "REJECTED"
    const val PHOTO_NOT_REQUESTED = "PHOTO_NOT_REQUESTED"
    const val PHOTO_READY = "PHOTO_READY"
    const val LIVE_NOT_REQUESTED = "LIVE_NOT_REQUESTED"
    const val LIVE_RUNNING = "LIVE_RUNNING"
    const val AWAITING_API = "AWAITING_API"
    const val PERMISSION_DENIED = "PERMISSION_DENIED"
}

data class ConnectionConfig(val baseUrl: String)

data class DeviceSession(
    val id: Long,
    val role: Role,
    val startedMs: Long = 0L,
    val temporaryPhotoGranted: Boolean = false,
)

data class LoginGrant(
    val person: Person,
    val session: DeviceSession,
)

/**
 * What GET /api/v1/status projects today, plus the identity-free affect
 * facts the S3 receives from U5 (the sanitized affect-context and telemetry
 * frames) as optional fields. Missing or stale device facts remain unknown.
 */
data class StatusSnapshot(
    val s3Network: String?,
    val u5Link: String?,
    val esp12fNetwork: String?,
    val camera: String?,
    val microphone: String?,
    val mobility: String?,
    val batteryPerMille: Int? = null,
    val externalPowerPresent: Boolean? = null,
    val tofDistanceMm: Int? = null,
    val imuState: String? = null,
    val pitchDeg100: Int? = null,
    val rollDeg100: Int? = null,
    val safetyState: Int? = null,
    val relationshipBand: String? = null,
    val emotionValence: Int? = null,
    val emotionArousal: Int? = null,
    val emotionConfidence: Int? = null,
) {
    val hasAffect: Boolean
        get() = relationshipBand != null || emotionValence != null || emotionArousal != null
}

data class EnvironmentSnapshot(
    val state: String?,
    val reason: String?,
    val temperatureMilliC: Long?,
    val humidityMilliPercent: Long?,
) {
    val temperatureC: Double? get() = temperatureMilliC?.let { it / 1000.0 }
    val humidityPercent: Double? get() = humidityMilliPercent?.let { it / 1000.0 }
}

data class TextPoll(
    val state: String,
    val text: String?,
    val reason: String?,
)

data class IntentAck(
    val decision: String?,
    val reason: String?,
    val intentQueued: Boolean?,
    val u5DecisionPending: Boolean?,
)

// ---------------------------------------------------------------------------
// People, passwords and permissions (ui-spec section 2)
// ---------------------------------------------------------------------------

/**
 * The eight permission keys a password carries. STOP is intentionally absent:
 * the emergency stop is never permission-gated for any identity.
 */
enum class PermissionKey(val wire: String) {
    CHAT("chat"),
    PHOTO("photo"),
    VOICE("voice"),
    MOTION("motion"),
    NETWORK("network"),
    SCAN("scan"),
    POLICY("policy"),
    ALARM("alarm");

    companion object {
        fun fromWire(value: String?): PermissionKey? = entries.firstOrNull { it.wire == value }
    }
}

/** Admin is the owner only and can never be added; everyone else is authorized. */
enum class MemberRole { ADMIN, AUTHORIZED }

/** Validity is either forever or a fixed expiry (auto-invalidated on expiry). */
data class MemberValidity(
    val forever: Boolean,
    val epochMilli: Long? = null,
    /** Pre-formatted display label produced by the caller locale, e.g. 2026-10-01 18:00. */
    val label: String = "",
) {
    companion object {
        val FOREVER = MemberValidity(forever = true)
    }
}

data class BioFactors(
    val face: Boolean = false,
    val voice: Boolean = false,
    val fingerprint: Boolean = false,
)

data class Person(
    val id: String,
    val name: String,
    val role: MemberRole,
    /** 4-digit password; signs in both the App and the U5 UI. */
    val password: String,
    val validity: MemberValidity = MemberValidity.FOREVER,
    val permissions: Set<PermissionKey> = emptySet(),
    val bio: BioFactors = BioFactors(),
)

fun Person.can(key: PermissionKey): Boolean =
    role == MemberRole.ADMIN || key in permissions

/** The fields the add-member wizard collects; the gateway issues the password. */
data class MemberDraft(
    val name: String,
    val validity: MemberValidity,
    val permissions: Set<PermissionKey>,
)

/** Biometric factors that can be enrolled device-side by the person themself. */
enum class BioKind { FACE, VOICE, FINGERPRINT }

/** Radios the console can observe and toggle through /api/v1/radios. */
enum class RadioKind(val wire: String) {
    WIFI("wifi"),
    BLUETOOTH("bluetooth"),
}

data class RadioChannelState(
    val enabled: Boolean,
    val status: String,
    val reason: String? = null,
)

data class RadioSnapshot(
    val wifi: RadioChannelState,
    val bluetooth: RadioChannelState,
)

// ---------------------------------------------------------------------------
// Mood / affect projections (ui-spec section 4; fresh U5 state-machine output)
// ---------------------------------------------------------------------------

data class MoodToday(
    val valence: Int,
    val arousal: Int,
    val confidence: Int,
    val relationshipBand: String? = null,
)

data class MoodDay(
    /** Localized weekday label for the UTC calendar day returned by S3. */
    val dayLabel: String,
    val valence: Int?,
    val arousal: Int?,
    val sampleCount: Int = 0,
)

data class AlarmItem(
    val id: String,
    /** HH:mm */
    val time: String,
    val label: String,
    val enabled: Boolean = true,
)

data class AlarmSnapshot(
    val items: List<AlarmItem>,
    val clockReady: Boolean,
)
