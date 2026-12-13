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
import java.io.BufferedInputStream
import java.io.IOException
import java.io.InputStream
import java.time.Duration
import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.time.format.TextStyle
import java.util.Locale
import java.util.concurrent.atomic.AtomicInteger
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.decodeFromString
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrlOrNull
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response

// ---------------------------------------------------------------------------
// Wire DTOs. Field names mirror the S3 LAN HTTP target adapter exactly; the
// channel stays "lan-pwa" because that is the schema the running target
// admits. Unknown response fields are ignored so older targets keep working.
// ---------------------------------------------------------------------------

@Serializable
private data class SessionRequestDto(val role: String)

@Serializable
private data class SessionResponseDto(
    val state: String? = null,
    val reason: String? = null,
    val role: String? = null,
    @SerialName("sessionId") val sessionId: Long? = null,
    @SerialName("startedMs") val startedMs: Long? = null,
    @SerialName("temporaryPhotoGranted") val temporaryPhotoGranted: Boolean? = null,
    val id: String? = null,
    val name: String? = null,
    val permissions: List<String>? = null,
    val forever: Boolean? = null,
    @SerialName("expiresAtEpochMs") val expiresAtEpochMs: Long? = null,
)

@Serializable
private data class MemberDto(
    val id: String? = null,
    val name: String? = null,
    val role: String? = null,
    val forever: Boolean? = null,
    @SerialName("expiresAtEpochMs") val expiresAtEpochMs: Long? = null,
    @SerialName("credentialEpoch") val credentialEpoch: Long? = null,
    val permissions: List<String>? = null,
)

@Serializable
private data class MemberListResponseDto(
    val state: String? = null,
    val reason: String? = null,
    val members: List<MemberDto>? = null,
)

@Serializable
private data class MemberCreateRequestDto(
    val name: String,
    val forever: Boolean,
    @SerialName("expiresAtEpochMs") val expiresAtEpochMs: Long? = null,
    val permissions: List<String>,
)

@Serializable
private data class MemberUpdateRequestDto(
    val id: String,
    val name: String,
    val forever: Boolean,
    @SerialName("expiresAtEpochMs") val expiresAtEpochMs: Long? = null,
    val permissions: List<String>,
)

@Serializable
private data class MemberIdRequestDto(val id: String)

@Serializable
private data class MemberMutationResponseDto(
    val state: String? = null,
    val reason: String? = null,
    val member: MemberDto? = null,
    val pin: String? = null,
)

@Serializable
private data class MemberResetResponseDto(
    val state: String? = null,
    val reason: String? = null,
    val id: String? = null,
    val pin: String? = null,
    @SerialName("credentialEpoch") val credentialEpoch: Long? = null,
)

@Serializable
private data class RadioChannelDto(
    val enabled: Boolean? = null,
    val status: String? = null,
    val reason: String? = null,
)

@Serializable
private data class RadioStateResponseDto(
    val state: String? = null,
    val reason: String? = null,
    val wifi: RadioChannelDto? = null,
    val bluetooth: RadioChannelDto? = null,
)

@Serializable
private data class RadioToggleRequestDto(
    val radio: String,
    val enabled: Boolean,
)

@Serializable
private data class PinLoginDto(val pin: String)

@Serializable
private data class OwnerSetupDto(val name: String, val pin: String)

@Serializable
private data class AckDto(
    val state: String? = null,
    val reason: String? = null,
)

@Serializable
private data class AlarmDto(
    val id: Long,
    val minuteOfDay: Int,
    val label: String,
    val enabled: Boolean,
)

@Serializable
private data class AlarmListDto(val items: List<AlarmDto>, val clockReady: Boolean)

@Serializable
private data class MoodWeekDayDto(
    val epochDay: Long? = null,
    val valence: Int? = null,
    val arousal: Int? = null,
    val sampleCount: Int? = null,
)

@Serializable
private data class MoodWeekDto(val days: List<MoodWeekDayDto>? = null)

@Serializable
private data class AlarmDeleteDto(val id: Long)

@Serializable
private data class AlarmClockDto(val unixSeconds: Long, val utcOffsetMinutes: Int)

@Serializable
private data class StatusDto(
    @SerialName("s3Network") val s3Network: String? = null,
    @SerialName("u5Link") val u5Link: String? = null,
    @SerialName("esp12fNetwork") val esp12fNetwork: String? = null,
    val camera: String? = null,
    val microphone: String? = null,
    val mobility: String? = null,
    @SerialName("batteryPerMille") val batteryPerMille: Int? = null,
    @SerialName("externalPowerPresent") val externalPowerPresent: Boolean? = null,
    @SerialName("tofDistanceMm") val tofDistanceMm: Int? = null,
    @SerialName("imuState") val imuState: String? = null,
    @SerialName("pitchDeg100") val pitchDeg100: Int? = null,
    @SerialName("rollDeg100") val rollDeg100: Int? = null,
    @SerialName("safetyState") val safetyState: Int? = null,
    // Forward-compatible affect projection (proposed /status extension; the
    // S3 already receives these facts from U5 via the affect-context frame).
    @SerialName("relationshipBand") val relationshipBand: String? = null,
    @SerialName("emotionValence") val emotionValence: Int? = null,
    @SerialName("emotionArousal") val emotionArousal: Int? = null,
    @SerialName("emotionConfidence") val emotionConfidence: Int? = null,
)

@Serializable
private data class EnvironmentDto(
    val state: String? = null,
    val reason: String? = null,
    @SerialName("temperatureMilliC") val temperatureMilliC: Long? = null,
    @SerialName("humidityMilliPercent") val humidityMilliPercent: Long? = null,
)

@Serializable
private data class ChatTextPayloadDto(val text: String)

@Serializable
private data class ChatSubmitDto(
    @SerialName("schemaVersion") val schemaVersion: Int = 1,
    val channel: String = "lan-pwa",
    val action: String,
    @SerialName("requestId") val requestId: Long,
    val role: String,
    val payload: ChatTextPayloadDto,
)

@Serializable
private data class ChatStateDto(
    val state: String? = null,
    val text: String? = null,
    val reason: String? = null,
)

@Serializable
private data class IntentPayloadDto(val intent: String)

@Serializable
private data class IntentSubmitDto(
    @SerialName("schemaVersion") val schemaVersion: Int = 1,
    val channel: String = "lan-pwa",
    val action: String = "intent",
    @SerialName("requestId") val requestId: Long,
    val role: String,
    val payload: IntentPayloadDto,
)

@Serializable
private data class IntentResultDto(
    val decision: String? = null,
    val reason: String? = null,
    @SerialName("eventTimestampMs") val eventTimestampMs: Long? = null,
    @SerialName("intentQueued") val intentQueued: Boolean? = null,
    @SerialName("u5DecisionPending") val u5DecisionPending: Boolean? = null,
)

// ---------------------------------------------------------------------------
// Gateway
// ---------------------------------------------------------------------------

class LanHttpGateway(
    private val json: Json = DEFAULT_JSON,
) : DeviceGateway {

    override val replySourceTag: String = "ONLINE-AI"

    private val client: OkHttpClient = OkHttpClient.Builder()
        .connectTimeout(Duration.ofSeconds(5))
        .readTimeout(Duration.ofSeconds(15))
        .callTimeout(Duration.ofSeconds(20))
        .build()

    private val videoClient = client.newBuilder()
        .callTimeout(Duration.ZERO)
        .build()

    private val requestCounter = AtomicInteger(
        ((System.currentTimeMillis() and POSITIVE_INT_MASK).toInt()).coerceAtLeast(1),
    )

    fun nextRequestId(): Long = requestCounter.updateAndGet { current ->
        if (current >= Int.MAX_VALUE - 1) 1 else current + 1
    }.toLong()

    // -- designed product surface without a server route yet -------------------
    //
    // Member management, mood history, radio control and biometric enrollment
    // retain AWAITING_API until their live service bindings are available.

    override suspend fun loginPassword(
        config: ConnectionConfig,
        password: String,
    ): GatewayResult<LoginGrant> {
        if (password.length != 4 || password.any { it !in '0'..'9' }) {
            return GatewayResult.Rejected(ProtocolTokens.MALFORMED_REQUEST)
        }
        val result = exchange(
            config, null, METHOD_POST, "/api/v1/session/pin",
            bodyJson = json.encodeToString(PinLoginDto(password)),
        )
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val ack = decode<SessionResponseDto>(body) ?: return GatewayResult.Malformed
        if (ack.state != "ACCEPTED") {
            return GatewayResult.Rejected(ack.reason ?: ProtocolTokens.REJECTED)
        }
        val sessionId = ack.sessionId ?: return GatewayResult.Malformed
        val role = Role.fromWire(ack.role) ?: return GatewayResult.Malformed
        val name = ack.name?.takeIf { it.isNotBlank() } ?: return GatewayResult.Malformed
        if (sessionId !in 1L..0xffff_ffffL ||
            (role != Role.ADMINISTRATOR && role != Role.AUTHORIZED_MEMBER)) {
            return GatewayResult.Malformed
        }
        val memberRole = if (role == Role.ADMINISTRATOR) MemberRole.ADMIN else MemberRole.AUTHORIZED
        val personId = when (role) {
            Role.ADMINISTRATOR -> ack.id?.takeIf { it.isNotBlank() } ?: "administrator"
            Role.AUTHORIZED_MEMBER -> ack.id?.takeIf { validMemberId(it) } ?: return GatewayResult.Malformed
            Role.TEMPORARY_VISITOR -> return GatewayResult.Malformed
        }
        val permissions = when {
            role == Role.ADMINISTRATOR -> PermissionKey.entries.toSet()
            ack.permissions != null -> parsePermissions(ack.permissions) ?: return GatewayResult.Malformed
            else -> return GatewayResult.Malformed
        }
        val validity = if (role == Role.ADMINISTRATOR || ack.forever != false) {
            MemberValidity.FOREVER
        } else {
            val epochMs = ack.expiresAtEpochMs?.takeIf { validMemberExpiry(it) }
                ?: return GatewayResult.Malformed
            MemberValidity(forever = false, epochMilli = epochMs, label = formatExpiry(epochMs))
        }
        return GatewayResult.Ok(
            LoginGrant(
                person = Person(
                    id = personId,
                    name = name,
                    role = memberRole,
                    password = "",
                    validity = validity,
                    permissions = permissions,
                ),
                session = DeviceSession(
                    id = sessionId, role = role, startedMs = ack.startedMs ?: 0L,
                    temporaryPhotoGranted = ack.temporaryPhotoGranted ?: false,
                ),
            ),
        )
    }

    override suspend fun requestOwnerPairing(config: ConnectionConfig): GatewayResult<String> =
        ownerAcknowledgement(exchange(config, null, METHOD_POST, "/api/v1/session/pairing"))

    override suspend fun provisionOwner(
        config: ConnectionConfig,
        name: String,
        password: String,
        proof: String,
    ): GatewayResult<String> {
        if (password.length != 4 || password.any { it !in '0'..'9' } ||
            proof.length != 8 || proof.any { it !in '0'..'9' } ||
            name.isBlank() || name.toByteArray(Charsets.UTF_8).size > 32) {
            return GatewayResult.Rejected(ProtocolTokens.MALFORMED_REQUEST)
        }
        return ownerAcknowledgement(
            exchange(
                config, null, METHOD_POST, "/api/v1/owner",
                bodyJson = json.encodeToString(OwnerSetupDto(name, password)),
                pairingProof = proof,
            ),
        )
    }

    private fun ownerAcknowledgement(
        result: GatewayResult<Pair<Int, String?>>,
    ): GatewayResult<String> {
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        if (code != 202) return GatewayResult.Malformed
        val ack = decode<AckDto>(body) ?: return GatewayResult.Malformed
        return if (ack.state == "PENDING" && ack.reason != null) {
            GatewayResult.Ok(ack.reason)
        } else {
            GatewayResult.Malformed
        }
    }

    override suspend fun loginBiometric(kind: BioKind): GatewayResult<LoginGrant> =
        GatewayResult.Rejected(ProtocolTokens.AWAITING_API)

    override suspend fun fetchMembers(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<List<Person>> {
        val result = exchange(config, session, METHOD_GET, "/$PATH_MEMBERS")
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<MemberListResponseDto>(body) ?: return GatewayResult.Malformed
        val entries = dto.members ?: return GatewayResult.Malformed
        if (dto.state != "ACCEPTED" || entries.size > MAX_MEMBERS) return GatewayResult.Malformed
        val parsed = ArrayList<Person>(entries.size)
        val seenIds = HashSet<String>(entries.size)
        for (entry in entries) {
            val person = decodeMember(entry, oneTimePin = "") ?: return GatewayResult.Malformed
            if (!seenIds.add(person.id)) return GatewayResult.Malformed
            parsed += person
        }
        return GatewayResult.Ok(parsed)
    }

    override suspend fun addMember(
        config: ConnectionConfig,
        session: DeviceSession,
        draft: MemberDraft,
    ): GatewayResult<Person> {
        val trimmedName = draft.name.trim()
        val expiresMs = if (draft.validity.forever) null else draft.validity.epochMilli
        if (!validMemberName(trimmedName) || (!draft.validity.forever && (expiresMs == null || !validMemberExpiry(expiresMs)))) {
            return GatewayResult.Rejected("INVALID_REQUEST")
        }
        val payload = MemberCreateRequestDto(
            name = trimmedName,
            forever = draft.validity.forever,
            expiresAtEpochMs = expiresMs,
            permissions = draft.permissions.map { it.wire },
        )
        val result = exchange(config, session, METHOD_POST, "/$PATH_MEMBERS", bodyJson = json.encodeToString(payload))
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<MemberMutationResponseDto>(body) ?: return GatewayResult.Malformed
        val pin = dto.pin?.takeIf { validPin(it) } ?: return GatewayResult.Malformed
        val member = dto.member?.let { decodeMember(it, oneTimePin = pin) } ?: return GatewayResult.Malformed
        if (dto.state != "ACCEPTED") return GatewayResult.Malformed
        return GatewayResult.Ok(member)
    }

    override suspend fun updateMember(
        config: ConnectionConfig,
        session: DeviceSession,
        member: Person,
    ): GatewayResult<Person> {
        val trimmedName = member.name.trim()
        val expiresMs = if (member.validity.forever) null else member.validity.epochMilli
        if (!validMemberId(member.id) || !validMemberName(trimmedName) ||
            (!member.validity.forever && (expiresMs == null || !validMemberExpiry(expiresMs)))) {
            return GatewayResult.Rejected("INVALID_REQUEST")
        }
        val payload = MemberUpdateRequestDto(
            id = member.id,
            name = trimmedName,
            forever = member.validity.forever,
            expiresAtEpochMs = expiresMs,
            permissions = member.permissions.map { it.wire },
        )
        val result = exchange(
            config, session, METHOD_POST, "/$PATH_MEMBERS_UPDATE",
            bodyJson = json.encodeToString(payload),
        )
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<MemberMutationResponseDto>(body) ?: return GatewayResult.Malformed
        if (dto.state != "ACCEPTED") return GatewayResult.Malformed
        val updated = dto.member?.let { decodeMember(it, oneTimePin = member.password) }
            ?: return GatewayResult.Malformed
        return GatewayResult.Ok(updated)
    }

    override suspend fun resetMemberPassword(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<String> {
        if (!validMemberId(memberId)) return GatewayResult.Rejected("INVALID_REQUEST")
        val result = exchange(
            config, session, METHOD_POST, "/$PATH_MEMBERS_RESET",
            bodyJson = json.encodeToString(MemberIdRequestDto(memberId)),
        )
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<MemberResetResponseDto>(body) ?: return GatewayResult.Malformed
        val pin = dto.pin?.takeIf { validPin(it) } ?: return GatewayResult.Malformed
        if (dto.state != "ACCEPTED" || dto.id != memberId) return GatewayResult.Malformed
        return GatewayResult.Ok(pin)
    }

    override suspend fun removeMember(
        config: ConnectionConfig,
        session: DeviceSession,
        memberId: String,
    ): GatewayResult<Unit> {
        if (!validMemberId(memberId)) return GatewayResult.Rejected("INVALID_REQUEST")
        val result = exchange(
            config, session, METHOD_POST, "/$PATH_MEMBERS_DELETE",
            bodyJson = json.encodeToString(MemberIdRequestDto(memberId)),
        )
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val ack = decode<AckDto>(body) ?: return GatewayResult.Malformed
        return if (ack.state == "ACCEPTED" && ack.reason == "OK") {
            GatewayResult.Ok(Unit)
        } else {
            GatewayResult.Malformed
        }
    }

    override suspend fun fetchRadios(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<RadioSnapshot> = decodeRadioSnapshot(
        exchange(config, session, METHOD_GET, "/$PATH_RADIOS"),
    )

    override suspend fun setRadio(
        config: ConnectionConfig,
        session: DeviceSession,
        radio: RadioKind,
        enabled: Boolean,
    ): GatewayResult<RadioSnapshot> = decodeRadioSnapshot(
        exchange(
            config, session, METHOD_POST, "/$PATH_RADIOS",
            bodyJson = json.encodeToString(RadioToggleRequestDto(radio.wire, enabled)),
        ),
    )

    override suspend fun enrollBiometric(kind: BioKind): GatewayResult<String> =
        GatewayResult.Rejected(ProtocolTokens.AWAITING_API)

    private fun decodeRadioSnapshot(
        result: GatewayResult<Pair<Int, String?>>,
    ): GatewayResult<RadioSnapshot> {
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<RadioStateResponseDto>(body) ?: return GatewayResult.Malformed
        if (dto.state != "ACCEPTED") {
            return GatewayResult.Rejected(dto.reason ?: ProtocolTokens.REJECTED)
        }
        val wifi = dto.wifi ?: return GatewayResult.Malformed
        val bt = dto.bluetooth ?: return GatewayResult.Malformed
        val wifiEnabled = wifi.enabled ?: return GatewayResult.Malformed
        val wifiStatus = wifi.status?.takeIf { it.isNotBlank() } ?: return GatewayResult.Malformed
        val btEnabled = bt.enabled ?: return GatewayResult.Malformed
        val btStatus = bt.status?.takeIf { it.isNotBlank() } ?: return GatewayResult.Malformed
        return GatewayResult.Ok(
            RadioSnapshot(
                wifi = RadioChannelState(enabled = wifiEnabled, status = wifiStatus, reason = wifi.reason),
                bluetooth = RadioChannelState(enabled = btEnabled, status = btStatus, reason = bt.reason),
            ),
        )
    }

    private fun decodeMember(dto: MemberDto, oneTimePin: String): Person? {
        val id = dto.id?.takeIf { validMemberId(it) } ?: return null
        val name = dto.name?.takeIf { validMemberName(it) } ?: return null
        val forever = dto.forever ?: return null
        val perms = dto.permissions?.let(::parsePermissions) ?: return null
        val validity = if (forever) {
            MemberValidity.FOREVER
        } else {
            val epochMs = dto.expiresAtEpochMs?.takeIf { validMemberExpiry(it) } ?: return null
            MemberValidity(forever = false, epochMilli = epochMs, label = formatExpiry(epochMs))
        }
        return Person(
            id = id,
            name = name,
            role = MemberRole.AUTHORIZED,
            password = oneTimePin,
            validity = validity,
            permissions = perms,
        )
    }

    private fun parsePermissions(raw: List<String>): Set<PermissionKey>? {
        if (raw.size > PermissionKey.entries.size) return null
        val parsed = LinkedHashSet<PermissionKey>(raw.size)
        for (wire in raw) {
            val key = PermissionKey.fromWire(wire) ?: return null
            if (!parsed.add(key)) return null
        }
        return parsed
    }

    private fun validPin(pin: String): Boolean = pin.length == 4 && pin.all { it in '0'..'9' }

    private fun validMemberId(id: String): Boolean {
        if (!id.startsWith("m") || id.length < 2) return false
        val numPart = id.substring(1)
        if (numPart.startsWith('0') || numPart.any { it !in '0'..'9' }) return false
        val numeric = numPart.toLongOrNull() ?: return false
        return numeric in 1L..0xffff_ffffL
    }

    private fun validMemberName(name: String): Boolean =
        name.isNotBlank() && name.toByteArray(Charsets.UTF_8).size <= 32 && name.none { it.code < 32 || it.code == 127 }

    private fun validMemberExpiry(epochMs: Long): Boolean =
        epochMs in MEMBER_MIN_EXPIRY_MS until MEMBER_MAX_EXPIRY_MS

    private fun formatExpiry(epochMs: Long): String =
        LocalDateTime.ofInstant(Instant.ofEpochMilli(epochMs), ZoneId.systemDefault())
            .format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm", Locale.ROOT))

    override suspend fun fetchMoodToday(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<MoodToday> = when (val result = fetchStatus(config, session)) {
        is GatewayResult.Ok -> {
            val status = result.value
            val valence = status.emotionValence
            val arousal = status.emotionArousal
            val confidence = status.emotionConfidence
            when {
                valence == null || arousal == null || confidence == null ->
                    GatewayResult.Rejected("NOT_AVAILABLE")
                valence !in -1000..1000 || arousal !in 0..1000 || confidence !in 0..1000 ->
                    GatewayResult.Malformed
                else -> GatewayResult.Ok(
                    MoodToday(
                        valence = valence,
                        arousal = arousal,
                        confidence = confidence,
                        relationshipBand = status.relationshipBand?.takeIf {
                            it in setOf("NEW", "KNOWN", "TRUSTED")
                        },
                    ),
                )
            }
        }
        is GatewayResult.Rejected -> result
        is GatewayResult.Offline -> result
        is GatewayResult.Malformed -> result
    }

    override suspend fun fetchMoodWeek(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<List<MoodDay>> {
        val result = exchange(config, session, METHOD_GET, "/$PATH_MOOD_WEEK")
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return GatewayResult.Malformed
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<MoodWeekDto>(body) ?: return GatewayResult.Malformed
        val entries = dto.days ?: return GatewayResult.Malformed
        if (entries.size != MOOD_HISTORY_DAYS) return GatewayResult.Malformed

        val days = ArrayList<MoodDay>(MOOD_HISTORY_DAYS)
        var previousEpochDay: Long? = null
        for (entry in entries) {
            val epochDay = entry.epochDay ?: return GatewayResult.Malformed
            val sampleCount = entry.sampleCount ?: return GatewayResult.Malformed
            if (epochDay !in MOOD_HISTORY_MIN_EPOCH_DAY..MOOD_HISTORY_MAX_EPOCH_DAY ||
                sampleCount !in 0..MOOD_SAMPLES_PER_DAY ||
                (previousEpochDay != null && epochDay != previousEpochDay + 1L)) {
                return GatewayResult.Malformed
            }
            val available = sampleCount > 0
            if (available != (entry.valence != null && entry.arousal != null) ||
                ((entry.valence == null) != (entry.arousal == null)) ||
                (entry.valence != null && entry.valence !in -1000..1000) ||
                (entry.arousal != null && entry.arousal !in 0..1000)) {
                return GatewayResult.Malformed
            }
            val label = runCatching {
                LocalDate.ofEpochDay(epochDay).dayOfWeek.getDisplayName(
                    TextStyle.NARROW,
                    Locale.getDefault(),
                )
            }.getOrNull() ?: return GatewayResult.Malformed
            days += MoodDay(label, entry.valence, entry.arousal, sampleCount)
            previousEpochDay = epochDay
        }
        return GatewayResult.Ok(days)
    }

    override suspend fun fetchAlarms(
        config: ConnectionConfig, session: DeviceSession,
    ): GatewayResult<AlarmSnapshot> {
        val result = exchange(config, session, METHOD_GET, "/api/v1/alarms")
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val snapshot = decode<AlarmListDto>(body) ?: return GatewayResult.Malformed
        if (snapshot.items.size > 16 || snapshot.items.map { it.id }.distinct().size != snapshot.items.size) {
            return GatewayResult.Malformed
        }
        val items = snapshot.items.map { item ->
            if (item.id !in 1L..0xffff_ffffL || item.minuteOfDay !in 0..1439 ||
                !validAlarmLabel(item.label)) return GatewayResult.Malformed
            AlarmItem(
                id = item.id.toString(),
                time = "%02d:%02d".format(java.util.Locale.ROOT, item.minuteOfDay / 60, item.minuteOfDay % 60),
                label = item.label,
                enabled = item.enabled,
            )
        }
        return GatewayResult.Ok(AlarmSnapshot(items, snapshot.clockReady))
    }

    override suspend fun syncAlarmClock(
        config: ConnectionConfig, session: DeviceSession, unixSeconds: Long, utcOffsetMinutes: Int,
    ): GatewayResult<Unit> {
        if (unixSeconds !in 1704067200L until 4102444800L || utcOffsetMinutes !in -720..840) {
            return GatewayResult.Rejected("INVALID_REQUEST")
        }
        return alarmAcknowledgement(
            exchange(config, session, METHOD_POST, "/api/v1/alarms/clock",
                bodyJson = json.encodeToString(AlarmClockDto(unixSeconds, utcOffsetMinutes))),
        )
    }

    override suspend fun upsertAlarm(
        config: ConnectionConfig, session: DeviceSession, alarm: AlarmItem,
    ): GatewayResult<AlarmItem> {
        val id = alarm.id.toLongOrNull()
        if (id == null || id !in 1L..0xffff_ffffL ||
            !Regex("([01][0-9]|2[0-3]):[0-5][0-9]").matches(alarm.time) ||
            !validAlarmLabel(alarm.label)) return GatewayResult.Rejected("INVALID_REQUEST")
        val minute = alarm.time.substring(0, 2).toInt() * 60 + alarm.time.substring(3).toInt()
        return when (val result = alarmAcknowledgement(
            exchange(config, session, METHOD_POST, "/api/v1/alarms/upsert",
                bodyJson = json.encodeToString(AlarmDto(id, minute, alarm.label, alarm.enabled))),
        )) {
            is GatewayResult.Ok -> GatewayResult.Ok(alarm)
            is GatewayResult.Rejected -> result
            is GatewayResult.Offline -> result
            is GatewayResult.Malformed -> result
        }
    }

    override suspend fun removeAlarm(
        config: ConnectionConfig, session: DeviceSession, alarmId: String,
    ): GatewayResult<Unit> {
        val id = alarmId.toLongOrNull()
        if (id == null || id !in 1L..0xffff_ffffL) return GatewayResult.Rejected("INVALID_REQUEST")
        return alarmAcknowledgement(
            exchange(config, session, METHOD_POST, "/api/v1/alarms/delete",
                bodyJson = json.encodeToString(AlarmDeleteDto(id))),
        )
    }

    private fun validAlarmLabel(label: String): Boolean =
        label.isNotEmpty() && label.toByteArray(Charsets.UTF_8).size <= 96 && label.none { it.code < 32 }

    private fun alarmAcknowledgement(result: GatewayResult<Pair<Int, String?>>): GatewayResult<Unit> {
        val (code, body) = when (result) {
            is GatewayResult.Ok -> result.value
            is GatewayResult.Rejected -> return result
            is GatewayResult.Offline -> return result
            is GatewayResult.Malformed -> return result
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val ack = decode<AckDto>(body) ?: return GatewayResult.Malformed
        return if (ack.state == "ACCEPTED" && ack.reason == "OK") GatewayResult.Ok(Unit)
        else GatewayResult.Malformed
    }

    // -- verified S3 LAN HTTP runtime ------------------------------------------

    override suspend fun startSession(config: ConnectionConfig, role: Role): GatewayResult<DeviceSession> {
        val exchange = exchange(
            config,
            session = null,
            method = METHOD_POST,
            path = PATH_SESSION,
            bodyJson = json.encodeToString(SessionRequestDto(role.wireValue)),
        )
        val (code, body) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val ack = decode<SessionResponseDto>(body) ?: return GatewayResult.Malformed
        val sessionId = ack.sessionId ?: 0L
        return if (ack.state == "ACCEPTED" && sessionId != 0L) {
            GatewayResult.Ok(
                DeviceSession(
                    id = sessionId,
                    role = Role.fromWire(ack.role) ?: role,
                    startedMs = ack.startedMs ?: 0L,
                    temporaryPhotoGranted = ack.temporaryPhotoGranted ?: false,
                ),
            )
        } else {
            GatewayResult.Rejected(ack.reason ?: ack.state ?: ProtocolTokens.REJECTED)
        }
    }

    override suspend fun fetchStatus(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<StatusSnapshot> {
        val exchange = exchange(config, session, METHOD_GET, PATH_STATUS)
        val (code, body) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<StatusDto>(body) ?: return GatewayResult.Malformed
        return GatewayResult.Ok(
            StatusSnapshot(
                s3Network = dto.s3Network,
                u5Link = dto.u5Link,
                esp12fNetwork = dto.esp12fNetwork,
                camera = dto.camera,
                microphone = dto.microphone,
                mobility = dto.mobility,
                batteryPerMille = dto.batteryPerMille,
                externalPowerPresent = dto.externalPowerPresent,
                tofDistanceMm = dto.tofDistanceMm,
                imuState = dto.imuState,
                pitchDeg100 = dto.pitchDeg100,
                rollDeg100 = dto.rollDeg100,
                safetyState = dto.safetyState,
                relationshipBand = dto.relationshipBand,
                emotionValence = dto.emotionValence,
                emotionArousal = dto.emotionArousal,
                emotionConfidence = dto.emotionConfidence,
            ),
        )
    }

    override suspend fun fetchEnvironment(
        config: ConnectionConfig,
        session: DeviceSession,
    ): GatewayResult<EnvironmentSnapshot> {
        val exchange = exchange(config, session, METHOD_GET, PATH_ENVIRONMENT)
        val (code, body) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<EnvironmentDto>(body) ?: return GatewayResult.Malformed
        val available = dto.state == "AVAILABLE"
        if (available && (dto.temperatureMilliC == null || dto.temperatureMilliC !in -40000L..85000L ||
                dto.humidityMilliPercent == null || dto.humidityMilliPercent !in 0L..100000L)) {
            return GatewayResult.Malformed
        }
        return GatewayResult.Ok(
            EnvironmentSnapshot(
                state = dto.state ?: dto.reason ?: "NOT_AVAILABLE",
                reason = dto.reason,
                temperatureMilliC = if (available) dto.temperatureMilliC else null,
                humidityMilliPercent = if (available) dto.humidityMilliPercent else null,
            ),
        )
    }

    override suspend fun submitText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        text: String,
    ): GatewayResult<Long> {
        val body = json.encodeToString(
            ChatSubmitDto(
                action = "text_request",
                requestId = requestId,
                role = session.role.wireValue,
                payload = ChatTextPayloadDto(text),
            ),
        )
        val exchange = exchange(config, session, METHOD_POST, PATH_CHAT, bodyJson = body)
        val (code, responseBody) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, responseBody)
        val ack = decode<AckDto>(responseBody) ?: return GatewayResult.Malformed
        return if (ack.state == "QUEUED") {
            GatewayResult.Ok(requestId)
        } else {
            GatewayResult.Rejected(ack.reason ?: ack.state ?: ProtocolTokens.REJECTED)
        }
    }

    override suspend fun pollText(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<TextPoll> {
        val exchange = exchange(config, session, METHOD_GET, PATH_CHAT, queryRequestId = requestId)
        val (code, body) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, body)
        val dto = decode<ChatStateDto>(body) ?: return GatewayResult.Malformed
        return GatewayResult.Ok(
            TextPoll(
                state = dto.state ?: ProtocolTokens.PENDING,
                text = dto.text,
                reason = dto.reason,
            ),
        )
    }

    override suspend fun requestPhoto(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
    ): GatewayResult<ByteArray> {
        val base = config.baseUrl.toHttpUrlOrNull()
            ?: return GatewayResult.Rejected(ProtocolTokens.MALFORMED_REQUEST)
        val url = base.newBuilder()
            .addPathSegments("api/v1/photo")
            .addQueryParameter("requestId", requestId.toString())
            .build()
        val request = Request.Builder()
            .url(url)
            .header("Accept", "image/jpeg")
            .header(SESSION_HEADER, session.id.toString())
            .get()
            .build()
        return try {
            client.newCall(request).await { response ->
                val body = response.body
                if (response.code !in HTTP_SUCCESS_RANGE) {
                    val text = if (body.contentLength() <= MAX_PHOTO_ERROR_BYTES) {
                        body.byteStream().readAtMost(MAX_PHOTO_ERROR_BYTES)?.toString(Charsets.UTF_8)
                    } else null
                    val reason = text?.let { decode<AckDto>(it)?.reason }
                    return@await GatewayResult.Rejected(reason ?: "HTTP_${response.code}")
                }
                val contentType = body.contentType()
                if (contentType?.type != "image" || contentType.subtype != "jpeg" ||
                    body.contentLength() > MAX_PHOTO_BYTES
                ) return@await GatewayResult.Malformed

                val bytes = body.byteStream().readAtMost(MAX_PHOTO_BYTES)
                if (bytes == null || bytes.isEmpty()) GatewayResult.Malformed else GatewayResult.Ok(bytes)
            }
        } catch (_: IOException) {
            GatewayResult.Offline()
        }
    }

    override suspend fun streamVideo(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        fps: Int,
        frames: Int,
        onFrame: (ByteArray) -> Unit,
    ): GatewayResult<Int> = withContext(Dispatchers.IO) {
        val streamContext = currentCoroutineContext()
        if (frames == 0 && session.role != Role.ADMINISTRATOR) {
            return@withContext GatewayResult.Rejected("ROLE_REJECTED")
        }
        val requestedFrames = if (frames == 0) 0 else frames.coerceIn(MIN_FRAMES, MAX_FRAMES)
        val base = config.baseUrl.toHttpUrlOrNull()
            ?: return@withContext GatewayResult.Rejected(ProtocolTokens.MALFORMED_REQUEST)
        val url: HttpUrl = base.newBuilder()
            .addPathSegments("api/v1/video")
            .addQueryParameter("requestId", requestId.toString())
            .addQueryParameter("fps", fps.coerceIn(MIN_FPS, MAX_FPS).toString())
            .addQueryParameter("frames", requestedFrames.toString())
            .build()
        val request = Request.Builder()
            .url(url)
            .header("Accept", "multipart/x-mixed-replace")
            .header(SESSION_HEADER, session.id.toString())
            .get()
            .build()
        try {
            videoClient.newCall(request).await { response ->
                val contentType = response.header("Content-Type")?.lowercase() ?: ""
                if (response.code !in HTTP_SUCCESS_RANGE ||
                    !contentType.contains("multipart/x-mixed-replace")
                ) {
                    val text = response.body.string()
                    val reason = decode<AckDto>(text)?.reason
                    GatewayResult.Rejected(reason ?: "HTTP_${response.code}")
                } else {
                    val input = BufferedInputStream(response.body.byteStream(), BUFFER_SIZE)
                    var delivered = 0
                    while (requestedFrames == 0 || delivered < requestedFrames) {
                        streamContext.ensureActive()
                        val frame = readMjpegFrame(input) ?: break
                        streamContext.ensureActive()
                        onFrame(frame)
                        delivered++
                    }
                    if (delivered == 0) GatewayResult.Malformed else GatewayResult.Ok(delivered)
                }
            }
        } catch (_: InvalidMjpegException) {
            GatewayResult.Malformed
        } catch (_: IOException) {
            GatewayResult.Offline()
        }
    }

    override suspend fun sendIntent(
        config: ConnectionConfig,
        session: DeviceSession,
        requestId: Long,
        intent: String,
    ): GatewayResult<IntentAck> {
        val body = json.encodeToString(
            IntentSubmitDto(
                requestId = requestId,
                role = session.role.wireValue,
                payload = IntentPayloadDto(intent),
            ),
        )
        val exchange = exchange(config, session, METHOD_POST, PATH_INTENT, bodyJson = body)
        val (code, responseBody) = when (exchange) {
            is GatewayResult.Ok -> exchange.value
            is GatewayResult.Rejected -> return exchange
            is GatewayResult.Offline -> return exchange
            is GatewayResult.Malformed -> return exchange
        }
        if (code !in HTTP_SUCCESS_RANGE) return rejectedOrHttp(code, responseBody)
        val dto = decode<IntentResultDto>(responseBody) ?: return GatewayResult.Malformed
        return GatewayResult.Ok(
            IntentAck(
                decision = dto.decision,
                reason = dto.reason,
                intentQueued = dto.intentQueued,
                u5DecisionPending = dto.u5DecisionPending,
            ),
        )
    }

    // -- helpers -------------------------------------------------------------

    private suspend fun exchange(
        config: ConnectionConfig,
        session: DeviceSession?,
        method: String,
        path: String,
        queryRequestId: Long? = null,
        bodyJson: String? = null,
        pairingProof: String? = null,
    ): GatewayResult<Pair<Int, String?>> = withContext(Dispatchers.IO) {
        val base = config.baseUrl.toHttpUrlOrNull()
            ?: return@withContext GatewayResult.Rejected(ProtocolTokens.MALFORMED_REQUEST)
        val url: HttpUrl = base.newBuilder().apply {
            addPathSegments(path.trimStart('/'))
            queryRequestId?.let { addQueryParameter("requestId", it.toString()) }
        }.build()

        val builder = Request.Builder()
            .url(url)
            .header("Accept", "application/json")
        session?.let { builder.header(SESSION_HEADER, it.id.toString()) }
        pairingProof?.let { builder.header("X-Companion-Administrator-Pairing-Code", it) }
        when (method) {
            METHOD_POST -> builder.post((bodyJson ?: "").toRequestBody(JSON_MEDIA_TYPE))
            else -> builder.get()
        }

        try {
            client.newCall(builder.build()).await { response ->
                GatewayResult.Ok(response.code to response.body.string())
            }
        } catch (_: IOException) {
            GatewayResult.Offline()
        }
    }

    private fun rejectedOrHttp(code: Int, body: String?): GatewayResult.Rejected {
        val reason = decode<AckDto>(body)?.reason
        return GatewayResult.Rejected(reason ?: "HTTP_$code")
    }

    private inline fun <reified T> decode(body: String?): T? =
        body?.let { text -> runCatching { json.decodeFromString<T>(text) }.getOrNull() }

    /**
     * Reads one `multipart/x-mixed-replace` part: scans to the boundary
     * marker, parses the part headers for Content-Length and returns exactly
     * that many JPEG bytes, or null at end of stream.
     */
    private fun readMjpegFrame(input: InputStream): ByteArray? {
        if (!skipToBoundary(input)) return null
        val contentLength = readPartHeaders(input)
        if (contentLength <= 0 || contentLength > MAX_FRAME_BYTES) throw InvalidMjpegException()
        val jpeg = ByteArray(contentLength)
        var offset = 0
        while (offset < contentLength) {
            val read = input.read(jpeg, offset, contentLength - offset)
            if (read < 0) throw InvalidMjpegException()
            offset += read
        }
        return jpeg
    }

    private fun skipToBoundary(input: InputStream): Boolean {
        repeat(MAX_PREAMBLE_LINES) {
            when (readAsciiLine(input)) {
                null, "$BOUNDARY_TEXT--" -> return false
                BOUNDARY_TEXT -> return true
            }
        }
        throw InvalidMjpegException()
    }

    private fun readPartHeaders(input: InputStream): Int {
        var contentLength: Int? = null
        repeat(MAX_PART_HEADERS) {
            val line = readAsciiLine(input) ?: throw InvalidMjpegException()
            if (line.isEmpty()) return contentLength ?: throw InvalidMjpegException()
            if (line.startsWith("Content-Length:", ignoreCase = true)) {
                if (contentLength != null) throw InvalidMjpegException()
                contentLength = line.substringAfter(':').trim().toIntOrNull()
                    ?: throw InvalidMjpegException()
            }
        }
        throw InvalidMjpegException()
    }

    private fun readAsciiLine(input: InputStream): String? {
        val builder = StringBuilder()
        while (true) {
            val byte = input.read()
            if (byte < 0) return if (builder.isEmpty()) null else builder.toString()
            if (byte == '\n'.code) {
                var text = builder.toString()
                if (text.endsWith('\r')) text = text.dropLast(1)
                return text
            }
            builder.append(byte.toChar())
            if (builder.length > MAX_HEADER_LINE) throw InvalidMjpegException()
        }
    }

    private companion object {
        val DEFAULT_JSON: Json = Json {
            ignoreUnknownKeys = true
            coerceInputValues = true
            encodeDefaults = true
        }
        val JSON_MEDIA_TYPE = "application/json; charset=utf-8".toMediaType()

        const val SESSION_HEADER = "X-Companion-Session-Id"
        const val METHOD_GET = "GET"
        const val METHOD_POST = "POST"

        /**
         * Stand-in device address used by the pre-session login probe. The
         * designed login screen carries no address field; the real runtime
         * answers AUTH_REQUIRED until the issuance source is bound anyway.
         */
        const val DEFAULT_BASE_URL = "http://192.168.4.1"
        const val PATH_SESSION = "api/v1/session"
        const val PATH_STATUS = "api/v1/status"
        const val PATH_ENVIRONMENT = "api/v1/environment"
        const val PATH_MOOD_WEEK = "api/v1/mood/week"
        const val PATH_CHAT = "api/v1/chat"
        const val PATH_INTENT = "api/v1/intent"
        const val PATH_MEMBERS = "api/v1/members"
        const val PATH_MEMBERS_UPDATE = "api/v1/members/update"
        const val PATH_MEMBERS_RESET = "api/v1/members/reset-password"
        const val PATH_MEMBERS_DELETE = "api/v1/members/delete"
        const val PATH_RADIOS = "api/v1/radios"
        const val MAX_MEMBERS = 7
        const val MEMBER_MIN_EXPIRY_MS = 1704067200000L
        const val MEMBER_MAX_EXPIRY_MS = 4102444800000L
        val HTTP_SUCCESS_RANGE = 200..299
        const val POSITIVE_INT_MASK = 0x7FFFFFFFL

        const val BOUNDARY_TEXT = "--companion-frame"
        const val BUFFER_SIZE = 8192
        const val MAX_HEADER_LINE = 256
        const val MAX_PART_HEADERS = 24
        const val MAX_PREAMBLE_LINES = 8
        const val MAX_FRAME_BYTES = 1024 * 1024
        // Match COMPANION_S3_PWA_PHOTO_FRAME_CAPACITY, not the MJPEG limit.
        const val MAX_PHOTO_BYTES = 64 * 1024
        const val MAX_PHOTO_ERROR_BYTES = 4096
        const val MIN_FPS = 1
        const val MAX_FPS = 5
        const val MIN_FRAMES = 1
        const val MAX_FRAMES = 30
        const val MOOD_HISTORY_DAYS = 7
        const val MOOD_SAMPLES_PER_DAY = 24
        const val MOOD_HISTORY_MIN_EPOCH_DAY = 18262L
        const val MOOD_HISTORY_MAX_EPOCH_DAY = 3652058L
    }
}

private class InvalidMjpegException : IOException()

private fun InputStream.readAtMost(limit: Int): ByteArray? {
    val buffer = ByteArray(limit + 1)
    var used = 0
    while (used < buffer.size) {
        val read = read(buffer, used, buffer.size - used)
        if (read < 0) return buffer.copyOf(used)
        used += read
    }
    return null
}

// Keep cancellation attached until the entire response body has been consumed.
private suspend fun <T> Call.await(readResponse: (Response) -> T): T = suspendCancellableCoroutine { continuation ->
    continuation.invokeOnCancellation { cancel() }
    enqueue(
        object : Callback {
            override fun onResponse(call: Call, response: Response) {
                try {
                    response.use {
                        if (continuation.isActive) continuation.resume(readResponse(it))
                    }
                } catch (error: Exception) {
                    if (continuation.isActive) continuation.resumeWithException(error)
                }
            }

            override fun onFailure(call: Call, e: IOException) {
                if (continuation.isActive) continuation.resumeWithException(e)
            }
        },
    )
}
