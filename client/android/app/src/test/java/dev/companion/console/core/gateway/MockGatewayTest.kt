package dev.companion.console.core.gateway

import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.IntentTokens
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.ProtocolTokens
import dev.companion.console.core.model.Role
import dev.companion.console.core.model.can
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class MockGatewayTest {

    private val gateway = MockGateway()
    private val config = ConnectionConfig("http://mock")
    private val session = DeviceSession(id = 1L, role = Role.ADMINISTRATOR)

    @Test
    fun `password login resolves the demo identities`() = runTest {
        val admin = gateway.loginPassword(config, "8888")
        assertTrue(admin is GatewayResult.Ok)
        admin as GatewayResult.Ok
        assertEquals(MemberRole.ADMIN, admin.value.person.role)
        assertEquals("爸爸", admin.value.person.name)
        assertEquals(Role.ADMINISTRATOR, admin.value.session.role)
        assertEquals(1L, admin.value.session.id)

        val member = gateway.loginPassword(config, "1234")
        assertTrue(member is GatewayResult.Ok)
        member as GatewayResult.Ok
        assertEquals(MemberRole.AUTHORIZED, member.value.person.role)
        assertEquals("妈妈", member.value.person.name)
        assertEquals(Role.AUTHORIZED_MEMBER, member.value.session.role)
    }

    @Test
    fun `password login rejects unknown passwords with AUTH_REQUIRED`() = runTest {
        val result = gateway.loginPassword(config, "0000")
        assertTrue(result is GatewayResult.Rejected)
        assertEquals(ProtocolTokens.AUTH_REQUIRED, (result as GatewayResult.Rejected).reason)
    }

    @Test
    fun `member permission set matches the demo capability split`() = runTest {
        val grant = (gateway.loginPassword(config, "1234") as GatewayResult.Ok).value
        assertTrue(grant.person.can(PermissionKey.CHAT))
        assertTrue(grant.person.can(PermissionKey.SCAN))
        assertTrue(!grant.person.can(PermissionKey.PHOTO))
        assertTrue(!grant.person.can(PermissionKey.NETWORK))
    }

    @Test
    fun `status stays fail-closed on privacy`() = runTest {
        val result = gateway.fetchStatus(config, session)
        result as GatewayResult.Ok
        assertEquals("PRIVACY_DISABLED", result.value.camera)
        assertEquals("PRIVACY_DISABLED", result.value.microphone)
        assertEquals("MOBILITY_NOT_INSTALLED", result.value.mobility)
    }

    @Test
    fun `photo request fails closed without a bound provider`() = runTest {
        val result = gateway.requestPhoto(config, session, requestId = 1L)
        assertTrue(result is GatewayResult.Rejected)
        assertEquals("PRIVACY_DISABLED", (result as GatewayResult.Rejected).reason)
    }

    @Test
    fun `stop intent queues with pending u5 decision`() = runTest {
        val result = gateway.sendIntent(config, session, requestId = 2L, intent = IntentTokens.STOP)
        val ack = (result as GatewayResult.Ok).value
        assertEquals("ACCEPTED", ack.decision)
        assertEquals(true, ack.intentQueued)
        assertEquals(true, ack.u5DecisionPending)
    }

    @Test
    fun `text request completes after bounded polling`() = runTest {
        gateway.submitText(config, session, requestId = 3L, text = "hello")
        val first = (gateway.pollText(config, session, 3L) as GatewayResult.Ok).value
        val second = (gateway.pollText(config, session, 3L) as GatewayResult.Ok).value
        val third = (gateway.pollText(config, session, 3L) as GatewayResult.Ok).value
        assertEquals("PENDING", first.state)
        assertEquals("PENDING", second.state)
        assertEquals("COMPLETED", third.state)
        assertTrue(third.text!!.startsWith("MOCK_ECHO"))
    }

    @Test
    fun `member lifecycle add update reset remove stays local`() = runTest {
        val before = (gateway.fetchMembers(config, session) as GatewayResult.Ok).value.size
        val draft = dev.companion.console.core.model.MemberDraft(
            name = "测试",
            validity = dev.companion.console.core.model.MemberValidity.FOREVER,
            permissions = setOf(PermissionKey.CHAT),
        )
        val added = gateway.addMember(config, session, draft)
        assertTrue(added is GatewayResult.Ok)
        added as GatewayResult.Ok
        assertEquals(4, added.value.password.length)
        assertEquals(before + 1, (gateway.fetchMembers(config, session) as GatewayResult.Ok).value.size)

        val reset = gateway.resetMemberPassword(config, session, added.value.id)
        assertTrue(reset is GatewayResult.Ok)

        val removed = gateway.removeMember(config, session, added.value.id)
        assertTrue(removed is GatewayResult.Ok)
        assertEquals(before, (gateway.fetchMembers(config, session) as GatewayResult.Ok).value.size)
    }
}
