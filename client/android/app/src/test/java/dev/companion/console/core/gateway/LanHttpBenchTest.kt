package dev.companion.console.core.gateway

import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MemberValidity
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.RadioKind
import dev.companion.console.core.model.Role
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test

class LanHttpBenchTest {
    @Test
    fun `production gateway reads the live USB pair without enabling camera`() = runBlocking {
        val baseUrl = System.getenv("COMPANION_BENCH_URL")
        assumeTrue("Opt-in USB bench test", !baseUrl.isNullOrBlank())
        val pin = requireNotNull(System.getenv("COMPANION_BENCH_PIN")) { "Bench PIN is not configured" }
        val config = ConnectionConfig(checkNotNull(baseUrl))
        val gateway = LanHttpGateway()
        val noSession = DeviceSession(0L, Role.ADMINISTRATOR)

        assertTrue("Status was not guarded", gateway.fetchStatus(config, noSession).isDenied())
        assertTrue(
            "Photo was not guarded",
            gateway.requestPhoto(config, noSession, gateway.nextRequestId()).isDenied(),
        )

        val grant = gateway.loginPassword(config, pin).accepted("PIN login")
        assertEquals(Role.ADMINISTRATOR, grant.session.role)
        assertTrue("Grant must not retain PIN", grant.person.password.isEmpty())
        val status = gateway.fetchStatus(config, grant.session).accepted("Status")
        assertEquals("ONLINE", status.s3Network)
        assertEquals("AVAILABLE", status.u5Link)
        assertTrue("Fresh U5 ToF missing", (status.tofDistanceMm ?: 0) > 0)
        assertEquals("MOBILITY_NOT_INSTALLED", status.mobility)
        val environment = gateway.fetchEnvironment(config, grant.session).accepted("Environment")
        assertEquals("AVAILABLE", environment.state)
        assertTrue("Live temperature/humidity missing", environment.temperatureC != null && environment.humidityPercent != null)
        println(
            "Live production gateway: owner login accepted; U5 link ${status.u5Link}; " +
                "ToF ${status.tofDistanceMm} mm; temperature ${environment.temperatureC} C; " +
                "humidity ${environment.humidityPercent}%; unauthenticated status and photo refused",
        )
    }

    @Test
    fun `production gateway exercises live member management and radio controls`() = runBlocking {
        val baseUrl = System.getenv("COMPANION_BENCH_URL")
        assumeTrue("Opt-in USB bench test", !baseUrl.isNullOrBlank())
        val pin = requireNotNull(System.getenv("COMPANION_BENCH_PIN")) { "Bench PIN is not configured" }
        val config = ConnectionConfig(checkNotNull(baseUrl))
        val gateway = LanHttpGateway()

        val ownerGrant = gateway.loginPassword(config, pin).accepted("Owner login")
        assertEquals(Role.ADMINISTRATOR, ownerGrant.session.role)

        val radios = gateway.fetchRadios(config, ownerGrant.session).accepted("Fetch radios")
        assertTrue(radios.wifi.enabled)
        assertEquals("ONLINE", radios.wifi.status)
        assertFalse(radios.bluetooth.enabled)

        val wifiOff = gateway.setRadio(config, ownerGrant.session, RadioKind.WIFI, false)
        assertTrue(wifiOff is GatewayResult.Rejected && wifiOff.reason == "WIFI_ACTIVE_CONTROL_LINK")

        val bleOn = gateway.setRadio(config, ownerGrant.session, RadioKind.BLUETOOTH, true)
        assertTrue(bleOn is GatewayResult.Rejected && bleOn.reason == "BLE_POP_PROVIDER_UNAVAILABLE")

        val bleOff = gateway.setRadio(config, ownerGrant.session, RadioKind.BLUETOOTH, false).accepted("BLE disable")
        assertFalse(bleOff.bluetooth.enabled)

        val initialCount = gateway.fetchMembers(config, ownerGrant.session).accepted("Initial members").size
        var createdId: String? = null
        try {
            val created = gateway.addMember(
                config = config,
                session = ownerGrant.session,
                draft = MemberDraft(
                    name = "BenchKotlin",
                    validity = MemberValidity.FOREVER,
                    permissions = setOf(PermissionKey.CHAT, PermissionKey.ALARM),
                ),
            ).accepted("Add member")
            createdId = created.id
            assertEquals(4, created.password.length)
            assertNotEquals(pin, created.password)

            val memberGrant = gateway.loginPassword(config, created.password).accepted("Member login")
            assertEquals(Role.AUTHORIZED_MEMBER, memberGrant.session.role)
            assertEquals(created.id, memberGrant.person.id)
            assertTrue(PermissionKey.ALARM in memberGrant.person.permissions)
            assertFalse(PermissionKey.NETWORK in memberGrant.person.permissions)

            val deniedRadio = gateway.setRadio(config, memberGrant.session, RadioKind.BLUETOOTH, false)
            assertTrue(deniedRadio is GatewayResult.Rejected && deniedRadio.reason == "PERMISSION_DENIED")

            val owner2 = gateway.loginPassword(config, pin).accepted("Owner relogin 2")
            val updated = gateway.updateMember(
                config = config,
                session = owner2.session,
                member = created.copy(
                    permissions = setOf(PermissionKey.CHAT, PermissionKey.ALARM, PermissionKey.NETWORK),
                ),
            ).accepted("Update member")
            assertTrue(PermissionKey.NETWORK in updated.permissions)

            val resetPin = gateway.resetMemberPassword(config, owner2.session, created.id).accepted("Reset PIN")
            assertEquals(4, resetPin.length)
            assertNotEquals(created.password, resetPin)
            assertTrue(gateway.loginPassword(config, created.password) is GatewayResult.Rejected)

            val memberGrant2 = gateway.loginPassword(config, resetPin).accepted("Member relogin")
            gateway.setRadio(config, memberGrant2.session, RadioKind.BLUETOOTH, false).accepted("Member radio disable")

            val owner3 = gateway.loginPassword(config, pin).accepted("Owner relogin 3")
            gateway.removeMember(config, owner3.session, created.id).accepted("Remove member")
            createdId = null

            val afterCount = gateway.fetchMembers(config, owner3.session).accepted("Members after delete").size
            assertEquals(initialCount, afterCount)
            println("Live production gateway: member CRUD/reset/revocation/cleanup and guarded radio toggles passed")
        } finally {
            if (createdId != null) {
                val ownerCleanup = gateway.loginPassword(config, pin)
                if (ownerCleanup is GatewayResult.Ok) {
                    gateway.removeMember(config, ownerCleanup.value.session, createdId)
                }
            }
        }
    }

    private fun GatewayResult<*>.isDenied(): Boolean =
        this is GatewayResult.Rejected && reason in setOf("AUTH_REQUIRED", "HTTP_401")

    private fun <T> GatewayResult<T>.accepted(step: String): T =
        (this as? GatewayResult.Ok)?.value ?: error("$step did not succeed")
}
