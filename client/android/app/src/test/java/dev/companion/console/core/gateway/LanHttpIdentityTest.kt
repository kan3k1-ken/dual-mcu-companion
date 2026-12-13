package dev.companion.console.core.gateway

import dev.companion.console.core.model.AlarmItem
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.MemberValidity
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.RadioKind
import dev.companion.console.core.model.Role
import java.net.InetAddress
import java.net.ServerSocket
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LanHttpIdentityTest {
    private val gateway = LanHttpGateway()

    @Test
    fun `PIN login uses configured device and server identity without retaining PIN`() = runTest {
        LoopbackResponse(201, acceptedLogin).use { server ->
            val result = gateway.loginPassword(server.config, "5729")
            assertTrue(result is GatewayResult.Ok)
            val grant = (result as GatewayResult.Ok).value
            assertEquals("Owner", grant.person.name)
            assertEquals("", grant.person.password)
            assertEquals(Role.ADMINISTRATOR, grant.session.role)
            assertEquals(4294967295L, grant.session.id)
            val request = server.request()
            assertEquals("POST /api/v1/session/pin HTTP/1.1", request.startLine)
            assertEquals("""{"pin":"5729"}""", request.body)
            assertFalse(request.headers.containsKey("x-companion-session-id"))
        }
    }

    @Test
    fun `first owner carries exact serial pairing header and UTF8 name`() = runTest {
        LoopbackResponse(202, """{"state":"PENDING","reason":"U5_PENDING"}""").use { server ->
            assertEquals(
                GatewayResult.Ok("U5_PENDING"),
                gateway.provisionOwner(server.config, "主人", "5729", "24681357"),
            )
            val request = server.request()
            assertEquals("POST /api/v1/owner HTTP/1.1", request.startLine)
            assertEquals("24681357", request.headers["x-companion-administrator-pairing-code"])
            assertEquals("""{"name":"主人","pin":"5729"}""", request.body)
        }
    }

    @Test
    fun `owner setup requires HTTP 202 rather than an arbitrary success response`() = runTest {
        LoopbackResponse(200, """{"state":"PENDING","reason":"U5_PENDING"}""").use { server ->
            assertEquals(
                GatewayResult.Malformed,
                gateway.provisionOwner(server.config, "Owner", "5729", "24681357"),
            )
            server.request()
        }
    }

    @Test
    fun `pairing starts serial window without returning secret to app`() = runTest {
        LoopbackResponse(
            202, """{"state":"PENDING","reason":"SERIAL_PAIRING_CODE_ISSUED"}""",
        ).use { server ->
            assertEquals(GatewayResult.Ok("SERIAL_PAIRING_CODE_ISSUED"), gateway.requestOwnerPairing(server.config))
            val request = server.request()
            assertEquals("POST /api/v1/session/pairing HTTP/1.1", request.startLine)
            assertEquals("", request.body)
        }
    }

    @Test
    fun `login preserves pending throttling and storage error reasons`() = runTest {
        for ((code, reason) in listOf(409 to "U5_PENDING", 429 to "LOGIN_LOCKED", 409 to "PERSISTENCE_FAILED")) {
            LoopbackResponse(code, """{"state":"REJECTED","reason":"$reason"}""").use { server ->
                assertEquals(GatewayResult.Rejected(reason), gateway.loginPassword(server.config, "5729"))
                server.request()
            }
        }
    }

    @Test
    fun `login rejects malformed grants and invalid local credentials`() = runTest {
        for (body in listOf(
            acceptedLogin.replace("4294967295", "0"),
            acceptedLogin.replace("4294967295", "4294967296"),
            acceptedLogin.replace("administrator", "temporary_visitor"),
            acceptedLogin.replace("Owner", ""),
            """{"state":"ACCEPTED"}""",
        )) {
            LoopbackResponse(201, body).use { server ->
                assertEquals(GatewayResult.Malformed, gateway.loginPassword(server.config, "5729"))
                server.request()
            }
        }
        val unreachable = ConnectionConfig("http://127.0.0.1:1")
        assertTrue(gateway.loginPassword(unreachable, "１２３４") is GatewayResult.Rejected)
        assertTrue(gateway.provisionOwner(unreachable, "主".repeat(11), "5729", "24681357") is GatewayResult.Rejected)
        assertTrue(gateway.provisionOwner(unreachable, "Owner", "5729", "bad") is GatewayResult.Rejected)
    }

    @Test
    fun `mood reads U5 projection from configured authenticated status route`() = runTest {
        LoopbackResponse(200, freshMood).use { server ->
            val result = gateway.fetchMoodToday(server.config, DeviceSession(73L, Role.ADMINISTRATOR))
            assertTrue(result is GatewayResult.Ok)
            val mood = (result as GatewayResult.Ok).value
            assertEquals(-320, mood.valence)
            assertEquals(420, mood.arousal)
            assertEquals(800, mood.confidence)
            assertEquals("KNOWN", mood.relationshipBand)
            val request = server.request()
            assertEquals("GET /api/v1/status HTTP/1.1", request.startLine)
            assertEquals("73", request.headers["x-companion-session-id"])
        }
    }

    @Test
    fun `mood leaves missing stale and partial projections unavailable`() = runTest {
        for (body in listOf(
            "{}",
            """{"relationshipBand":"UNKNOWN","emotionValence":null,"emotionArousal":null,"emotionConfidence":null}""",
            freshMood.replace("800", "null"),
            freshMood.replace("-320", "null"),
            freshMood.replace("420", "null"),
        )) {
            LoopbackResponse(200, body).use { server ->
                assertEquals(
                    GatewayResult.Rejected("NOT_AVAILABLE"),
                    gateway.fetchMoodToday(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
                )
                server.request()
            }
        }
    }

    @Test
    fun `mood rejects out of contract values and malformed JSON`() = runTest {
        for (body in listOf(
            freshMood.replace("-320", "-1001"),
            freshMood.replace("-320", "1001"),
            freshMood.replace("420", "-1"),
            freshMood.replace("420", "1001"),
            freshMood.replace("800", "-1"),
            freshMood.replace("800", "1001"),
            "{",
        )) {
            LoopbackResponse(200, body).use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.fetchMoodToday(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
                )
                server.request()
            }
        }
    }

    @Test
    fun `mood preserves authorization errors and recovers without retaining old values`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        LoopbackResponse(401, """{"state":"REJECTED","reason":"AUTH_REQUIRED"}""").use { server ->
            assertEquals(
                GatewayResult.Rejected("AUTH_REQUIRED"),
                gateway.fetchMoodToday(server.config, session),
            )
            server.request()
        }
        LoopbackResponse(200, freshMood.replace("KNOWN", "UNKNOWN")).use { server ->
            val result = gateway.fetchMoodToday(server.config, session) as GatewayResult.Ok
            assertEquals(-320, result.value.valence)
            assertEquals(null, result.value.relationshipBand)
            server.request()
        }
        LoopbackResponse(200, "{}").use { server ->
            assertEquals(
                GatewayResult.Rejected("NOT_AVAILABLE"),
                gateway.fetchMoodToday(server.config, session),
            )
            server.request()
        }
    }

    @Test
    fun `mood week uses authenticated route and keeps missing days empty`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        val entries = (23000L..23006L).joinToString(",") { day ->
            if (day == 23006L) {
                """{"epochDay":$day,"valence":-420,"arousal":610,"sampleCount":3}"""
            } else {
                """{"epochDay":$day,"valence":null,"arousal":null,"sampleCount":0}"""
            }
        }
        LoopbackResponse(200, """{"schemaVersion":1,"decision":"accepted","days":[$entries]}""")
            .use { server ->
                val result = gateway.fetchMoodWeek(server.config, session)
                assertTrue(result is GatewayResult.Ok)
                val week = (result as GatewayResult.Ok).value
                assertEquals(7, week.size)
                assertEquals(null, week.first().valence)
                assertEquals(null, week.first().arousal)
                assertEquals(0, week.first().sampleCount)
                assertEquals(-420, week.last().valence)
                assertEquals(610, week.last().arousal)
                assertEquals(3, week.last().sampleCount)
                val request = server.request()
                assertEquals("GET /api/v1/mood/week HTTP/1.1", request.startLine)
                assertEquals("73", request.headers["x-companion-session-id"])
            }
    }

    @Test
    fun `mood week rejects gaps partial samples invalid ranges and wrong day count`() = runTest {
        val emptyEntries = (23000L..23006L).joinToString(",") { day ->
            """{"epochDay":$day,"valence":null,"arousal":null,"sampleCount":0}"""
        }
        val valid = """{"days":[$emptyEntries]}"""
        val malformedBodies = listOf(
            """{"days":[$emptyEntries,{"epochDay":23007,"valence":null,"arousal":null,"sampleCount":0}]}""",
            valid.replace("23003", "23002"),
            valid.replace("\"valence\":null", "\"valence\":10"),
            valid.replace("\"sampleCount\":0", "\"sampleCount\":1"),
            valid.replace("\"epochDay\":23000", "\"epochDay\":999999999999"),
        )
        for (body in malformedBodies) {
            LoopbackResponse(200, body).use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.fetchMoodWeek(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
                )
                server.request()
            }
        }
        LoopbackResponse(401, """{"reason":"AUTH_REQUIRED"}""").use { server ->
            assertEquals(
                GatewayResult.Rejected("AUTH_REQUIRED"),
                gateway.fetchMoodWeek(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
            )
            server.request()
        }
    }

    @Test
    fun `environment uses authenticated route and accepts valid measurement limits`() = runTest {
        for ((temperature, humidity) in listOf(-40000L to 0L, -1250L to 50000L, 85000L to 100000L)) {
            val body = """{"state":"AVAILABLE","temperatureMilliC":$temperature,"humidityMilliPercent":$humidity}"""
            LoopbackResponse(200, body).use { server ->
                val result = gateway.fetchEnvironment(server.config, DeviceSession(73L, Role.ADMINISTRATOR))
                assertTrue(result is GatewayResult.Ok)
                val environment = (result as GatewayResult.Ok).value
                assertEquals(temperature, environment.temperatureMilliC)
                assertEquals(humidity, environment.humidityMilliPercent)
                val request = server.request()
                assertEquals("GET /api/v1/environment HTTP/1.1", request.startLine)
                assertEquals("73", request.headers["x-companion-session-id"])
            }
        }
    }

    @Test
    fun `unavailable and stale environment clear numeric data and preserve state`() = runTest {
        for (state in listOf("NOT_AVAILABLE", "STALE", "UNKNOWN")) {
            val body = """{"state":"$state","temperatureMilliC":23000,"humidityMilliPercent":50000}"""
            LoopbackResponse(200, body).use { server ->
                val result = gateway.fetchEnvironment(server.config, DeviceSession(73L, Role.ADMINISTRATOR))
                assertTrue(result is GatewayResult.Ok)
                val environment = (result as GatewayResult.Ok).value
                assertEquals(state, environment.state)
                assertEquals(null, environment.temperatureC)
                assertEquals(null, environment.humidityPercent)
                server.request()
            }
        }
    }

    @Test
    fun `available environment rejects missing and out of range values`() = runTest {
        for (values in listOf(
            """"temperatureMilliC":null,"humidityMilliPercent":50000""",
            """"temperatureMilliC":23000,"humidityMilliPercent":null""",
            """"temperatureMilliC":-40001,"humidityMilliPercent":50000""",
            """"temperatureMilliC":85001,"humidityMilliPercent":50000""",
            """"temperatureMilliC":23000,"humidityMilliPercent":-1""",
            """"temperatureMilliC":23000,"humidityMilliPercent":100001""",
        )) {
            LoopbackResponse(200, """{"state":"AVAILABLE",$values}""").use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.fetchEnvironment(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
                )
                server.request()
            }
        }
    }

    @Test
    fun `alarm list preserves device clock state and authenticates to configured device`() = runTest {
        for (ready in listOf(true, false)) {
            val body = """{"clockReady":$ready,"items":[{"id":4294967295,"minuteOfDay":1439,"label":"提醒","enabled":false}]}"""
            LoopbackResponse(200, body).use { server ->
                val result = gateway.fetchAlarms(server.config, DeviceSession(73L, Role.ADMINISTRATOR))
                assertTrue(result is GatewayResult.Ok)
                val snapshot = (result as GatewayResult.Ok).value
                assertEquals(ready, snapshot.clockReady)
                assertEquals(listOf(AlarmItem("4294967295", "23:59", "提醒", false)), snapshot.items)
                val request = server.request()
                assertEquals("GET /api/v1/alarms HTTP/1.1", request.startLine)
                assertEquals("73", request.headers["x-companion-session-id"])
            }
        }
    }

    @Test
    fun `alarm create retry and disable preserve identifier and exact schedule`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        for (enabled in listOf(true, true, false)) {
            val alarm = AlarmItem("42", "06:30", "喝水", enabled)
            LoopbackResponse(200, """{"state":"ACCEPTED","reason":"OK"}""").use { server ->
                assertEquals(GatewayResult.Ok(alarm), gateway.upsertAlarm(server.config, session, alarm))
                val request = server.request()
                assertEquals("POST /api/v1/alarms/upsert HTTP/1.1", request.startLine)
                assertEquals("73", request.headers["x-companion-session-id"])
                assertEquals("""{"id":42,"minuteOfDay":390,"label":"喝水","enabled":$enabled}""", request.body)
            }
        }
    }

    @Test
    fun `alarm clock and deletion use authenticated mutation routes`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        LoopbackResponse(200, """{"state":"ACCEPTED","reason":"OK"}""").use { server ->
            assertEquals(GatewayResult.Ok(Unit), gateway.syncAlarmClock(server.config, session, 1796850000L, 480))
            val request = server.request()
            assertEquals("POST /api/v1/alarms/clock HTTP/1.1", request.startLine)
            assertEquals("""{"unixSeconds":1796850000,"utcOffsetMinutes":480}""", request.body)
            assertEquals("73", request.headers["x-companion-session-id"])
        }
        LoopbackResponse(200, """{"state":"ACCEPTED","reason":"OK"}""").use { server ->
            assertEquals(GatewayResult.Ok(Unit), gateway.removeAlarm(server.config, session, "4294967295"))
            val request = server.request()
            assertEquals("POST /api/v1/alarms/delete HTTP/1.1", request.startLine)
            assertEquals("""{"id":4294967295}""", request.body)
            assertEquals("73", request.headers["x-companion-session-id"])
        }
    }

    @Test
    fun `alarm mutations retain server errors and reject malformed success`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        for ((code, reason) in listOf(
            401 to "AUTH_REQUIRED", 403 to "PERMISSION_DENIED", 503 to "PERSISTENCE_FAILED",
            503 to "RESOURCE_BUSY", 409 to "CAPACITY_REACHED",
        )) {
            LoopbackResponse(code, """{"state":"REJECTED","reason":"$reason"}""").use { server ->
                assertEquals(GatewayResult.Rejected(reason), gateway.removeAlarm(server.config, session, "42"))
                server.request()
            }
        }
        for (body in listOf("{}", """{"state":"ACCEPTED"}""", """{"state":"REJECTED","reason":"OK"}""")) {
            LoopbackResponse(200, body).use { server ->
                assertEquals(GatewayResult.Malformed, gateway.removeAlarm(server.config, session, "42"))
                server.request()
            }
        }
    }

    @Test
    fun `alarm list rejects malformed duplicate oversized and invalid items`() = runTest {
        val item = """{"id":42,"minuteOfDay":390,"label":"提醒","enabled":true}"""
        for (body in listOf(
            "{}",
            """{"clockReady":true,"items":[$item,$item]}""",
            """{"clockReady":true,"items":[${(1..17).joinToString { item.replace("42", "$it") }}]}""",
            """{"clockReady":true,"items":[${item.replace("42", "0")}]}""",
            """{"clockReady":true,"items":[${item.replace("390", "1440")}]}""",
            """{"clockReady":true,"items":[${item.replace("提醒", "主".repeat(33))}]}""",
            """{"clockReady":true,"items":[${item.replace("提醒", """a\u0000b""")}]}""",
        )) {
            LoopbackResponse(200, body).use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.fetchAlarms(server.config, DeviceSession(73L, Role.ADMINISTRATOR)),
                )
                server.request()
            }
        }
    }

    @Test
    fun `invalid alarm input fails locally before network access`() = runTest {
        val config = ConnectionConfig("http://127.0.0.1:1")
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        val valid = AlarmItem("42", "06:30", "提醒")
        for (alarm in listOf(
            valid.copy(id = "0"), valid.copy(id = "4294967296"), valid.copy(id = "bad"),
            valid.copy(time = "6:30"), valid.copy(time = "24:00"), valid.copy(time = "06:60"),
            valid.copy(label = ""), valid.copy(label = "主".repeat(33)), valid.copy(label = "a\nb"),
        )) {
            assertEquals(GatewayResult.Rejected("INVALID_REQUEST"), gateway.upsertAlarm(config, session, alarm))
        }
        assertEquals(GatewayResult.Rejected("INVALID_REQUEST"), gateway.removeAlarm(config, session, "0"))
        assertEquals(GatewayResult.Rejected("INVALID_REQUEST"), gateway.syncAlarmClock(config, session, 0L, 480))
        assertEquals(GatewayResult.Rejected("INVALID_REQUEST"), gateway.syncAlarmClock(config, session, 1796850000L, 841))
    }

    @Test
    fun `member PIN login resolves authorized member permissions and timed expiry`() = runTest {
        val body = """{"state":"ACCEPTED","reason":"OK","role":"authorized_member","sessionId":91,"startedMs":55,"temporaryPhotoGranted":false,"id":"m3","name":"妈妈","forever":false,"expiresAtEpochMs":1800000000000,"permissions":["chat","alarm","network"]}"""
        LoopbackResponse(201, body).use { server ->
            val result = gateway.loginPassword(server.config, "4827")
            assertTrue(result is GatewayResult.Ok)
            val grant = (result as GatewayResult.Ok).value
            assertEquals("m3", grant.person.id)
            assertEquals("妈妈", grant.person.name)
            assertEquals(MemberRole.AUTHORIZED, grant.person.role)
            assertEquals("", grant.person.password)
            assertFalse(grant.person.validity.forever)
            assertEquals(1800000000000L, grant.person.validity.epochMilli)
            assertEquals(setOf(PermissionKey.CHAT, PermissionKey.ALARM, PermissionKey.NETWORK), grant.person.permissions)
            assertEquals(Role.AUTHORIZED_MEMBER, grant.session.role)
            assertEquals(91L, grant.session.id)
            server.request()
        }
        for ((code, reason) in listOf(403 to "CREDENTIAL_EXPIRED", 503 to "TIME_NOT_READY")) {
            LoopbackResponse(code, """{"state":"REJECTED","reason":"$reason"}""").use { server ->
                assertEquals(GatewayResult.Rejected(reason), gateway.loginPassword(server.config, "4827"))
                server.request()
            }
        }
    }

    @Test
    fun `member CRUD and PIN reset use authenticated admin routes without retaining server PINs`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        val listBody = """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","members":[{"id":"m1","name":"妈妈","role":"authorized_member","forever":true,"expiresAtEpochMs":null,"credentialEpoch":2,"permissions":["chat","alarm"]}]}"""
        LoopbackResponse(200, listBody).use { server ->
            val result = gateway.fetchMembers(server.config, session)
            assertTrue(result is GatewayResult.Ok)
            val members = (result as GatewayResult.Ok).value
            assertEquals(1, members.size)
            assertEquals("m1", members[0].id)
            assertEquals("妈妈", members[0].name)
            assertEquals("", members[0].password)
            assertEquals(setOf(PermissionKey.CHAT, PermissionKey.ALARM), members[0].permissions)
            val req = server.request()
            assertEquals("GET /api/v1/members HTTP/1.1", req.startLine)
            assertEquals("73", req.headers["x-companion-session-id"])
        }

        val createBody = """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","pin":"6392","member":{"id":"m2","name":"访客","role":"authorized_member","forever":false,"expiresAtEpochMs":1800000000000,"credentialEpoch":1,"permissions":["chat"]}}"""
        LoopbackResponse(201, createBody).use { server ->
            val draft = MemberDraft(
                name = "访客",
                validity = MemberValidity(forever = false, epochMilli = 1800000000000L, label = "2027-01-15 08:00"),
                permissions = setOf(PermissionKey.CHAT),
            )
            val result = gateway.addMember(server.config, session, draft)
            assertTrue(result is GatewayResult.Ok)
            val created = (result as GatewayResult.Ok).value
            assertEquals("m2", created.id)
            assertEquals("6392", created.password)
            assertEquals(setOf(PermissionKey.CHAT), created.permissions)
            val req = server.request()
            assertEquals("POST /api/v1/members HTTP/1.1", req.startLine)
            assertEquals("73", req.headers["x-companion-session-id"])
        }

        val updateBody = """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","member":{"id":"m2","name":"访客2","role":"authorized_member","forever":true,"expiresAtEpochMs":null,"credentialEpoch":2,"permissions":["chat","network"]}}"""
        LoopbackResponse(200, updateBody).use { server ->
            val member = Person(
                id = "m2", name = "访客2", role = MemberRole.AUTHORIZED, password = "",
                validity = MemberValidity.FOREVER, permissions = setOf(PermissionKey.CHAT, PermissionKey.NETWORK),
            )
            val result = gateway.updateMember(server.config, session, member)
            assertTrue(result is GatewayResult.Ok)
            assertEquals(setOf(PermissionKey.CHAT, PermissionKey.NETWORK), (result as GatewayResult.Ok).value.permissions)
            val req = server.request()
            assertEquals("POST /api/v1/members/update HTTP/1.1", req.startLine)
        }

        LoopbackResponse(200, """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","id":"m2","pin":"9041","credentialEpoch":3}""").use { server ->
            assertEquals(GatewayResult.Ok("9041"), gateway.resetMemberPassword(server.config, session, "m2"))
            val req = server.request()
            assertEquals("POST /api/v1/members/reset-password HTTP/1.1", req.startLine)
            assertEquals("""{"id":"m2"}""", req.body)
        }

        LoopbackResponse(200, """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","id":"m2"}""").use { server ->
            assertEquals(GatewayResult.Ok(Unit), gateway.removeMember(server.config, session, "m2"))
            val req = server.request()
            assertEquals("POST /api/v1/members/delete HTTP/1.1", req.startLine)
            assertEquals("""{"id":"m2"}""", req.body)
        }

        val unreachable = ConnectionConfig("http://127.0.0.1:1")
        assertEquals(GatewayResult.Rejected("INVALID_REQUEST"), gateway.removeMember(unreachable, session, "administrator"))
        assertEquals(
            GatewayResult.Rejected("INVALID_REQUEST"),
            gateway.addMember(unreachable, session, MemberDraft("   ", MemberValidity.FOREVER, emptySet())),
        )
    }

    @Test
    fun `radios observe status and preserve anti-stranding and BLE PoP rejections`() = runTest {
        val session = DeviceSession(73L, Role.ADMINISTRATOR)
        val radioBody = """{"schemaVersion":1,"state":"ACCEPTED","reason":"OK","wifi":{"enabled":true,"status":"ONLINE"},"bluetooth":{"enabled":false,"status":"UNAVAILABLE","reason":"BLE_POP_PROVIDER_UNAVAILABLE"}}"""
        LoopbackResponse(200, radioBody).use { server ->
            val result = gateway.fetchRadios(server.config, session)
            assertTrue(result is GatewayResult.Ok)
            val snapshot = (result as GatewayResult.Ok).value
            assertTrue(snapshot.wifi.enabled)
            assertEquals("ONLINE", snapshot.wifi.status)
            assertFalse(snapshot.bluetooth.enabled)
            assertEquals("UNAVAILABLE", snapshot.bluetooth.status)
            assertEquals("BLE_POP_PROVIDER_UNAVAILABLE", snapshot.bluetooth.reason)
            val req = server.request()
            assertEquals("GET /api/v1/radios HTTP/1.1", req.startLine)
            assertEquals("73", req.headers["x-companion-session-id"])
        }

        LoopbackResponse(409, """{"schemaVersion":1,"state":"REJECTED","reason":"WIFI_ACTIVE_CONTROL_LINK"}""").use { server ->
            assertEquals(
                GatewayResult.Rejected("WIFI_ACTIVE_CONTROL_LINK"),
                gateway.setRadio(server.config, session, RadioKind.WIFI, false),
            )
            val req = server.request()
            assertEquals("POST /api/v1/radios HTTP/1.1", req.startLine)
            assertEquals("""{"radio":"wifi","enabled":false}""", req.body)
        }

        LoopbackResponse(409, """{"schemaVersion":1,"state":"REJECTED","reason":"BLE_POP_PROVIDER_UNAVAILABLE"}""").use { server ->
            assertEquals(
                GatewayResult.Rejected("BLE_POP_PROVIDER_UNAVAILABLE"),
                gateway.setRadio(server.config, session, RadioKind.BLUETOOTH, true),
            )
            val req = server.request()
            assertEquals("""{"radio":"bluetooth","enabled":true}""", req.body)
        }

        LoopbackResponse(403, """{"schemaVersion":1,"state":"REJECTED","reason":"PERMISSION_DENIED"}""").use { server ->
            assertEquals(
                GatewayResult.Rejected("PERMISSION_DENIED"),
                gateway.setRadio(server.config, DeviceSession(74L, Role.AUTHORIZED_MEMBER), RadioKind.BLUETOOTH, false),
            )
            server.request()
        }
    }

    private data class RecordedRequest(
        val startLine: String,
        val headers: Map<String, String>,
        val body: String,
    )

    private class LoopbackResponse(code: Int, body: String) : AutoCloseable {
        private val server = ServerSocket(0, 1, InetAddress.getByName("127.0.0.1"))
        private val executor = Executors.newSingleThreadExecutor()
        val config = ConnectionConfig("http://127.0.0.1:${server.localPort}")
        private val received = executor.submit<RecordedRequest> {
            server.soTimeout = 5000
            server.accept().use { socket ->
                socket.soTimeout = 5000
                val input = socket.getInputStream().bufferedReader(Charsets.UTF_8)
                val startLine = requireNotNull(input.readLine())
                val headers = linkedMapOf<String, String>()
                while (true) {
                    val line = requireNotNull(input.readLine())
                    if (line.isEmpty()) break
                    val split = line.indexOf(':')
                    headers[line.substring(0, split).lowercase()] = line.substring(split + 1).trim()
                }
                // Content-Length counts UTF-8 bytes, so consume complete code points.
                val payload = StringBuilder()
                val length = headers["content-length"]?.toInt() ?: 0
                while (payload.toString().toByteArray(Charsets.UTF_8).size < length) {
                    val next = input.read()
                    check(next >= 0)
                    payload.append(next.toChar())
                }
                val encoded = body.toByteArray(Charsets.UTF_8)
                val response = "HTTP/1.1 $code Result\r\nContent-Type: application/json\r\n" +
                    "Content-Length: ${encoded.size}\r\nConnection: close\r\n\r\n"
                socket.getOutputStream().apply {
                    write(response.toByteArray(Charsets.US_ASCII))
                    write(encoded)
                    flush()
                }
                RecordedRequest(startLine, headers, payload.toString())
            }
        }

        fun request(): RecordedRequest = received.get(5, TimeUnit.SECONDS)

        override fun close() {
            server.close()
            executor.shutdownNow()
        }
    }

    private companion object {
        const val acceptedLogin = """{"state":"ACCEPTED","reason":"OK","role":"administrator","sessionId":4294967295,"startedMs":123,"temporaryPhotoGranted":false,"name":"Owner"}"""
        const val freshMood = """{"relationshipBand":"KNOWN","emotionValence":-320,"emotionArousal":420,"emotionConfidence":800}"""
    }
}
