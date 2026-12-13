package dev.companion.console.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PermissionTest {

    private val admin = Person(
        id = "p0",
        name = "爸爸",
        role = MemberRole.ADMIN,
        password = "8888",
    )

    private val member = Person(
        id = "p1",
        name = "妈妈",
        role = MemberRole.AUTHORIZED,
        password = "1234",
        permissions = setOf(PermissionKey.CHAT, PermissionKey.VOICE, PermissionKey.SCAN, PermissionKey.ALARM),
    )

    @Test
    fun `admin implicitly holds every permission key`() {
        PermissionKey.entries.forEach { key ->
            assertTrue("admin should hold $key", admin.can(key))
        }
    }

    @Test
    fun `authorized member can exactly the granted keys`() {
        assertTrue(member.can(PermissionKey.CHAT))
        assertTrue(member.can(PermissionKey.VOICE))
        assertTrue(member.can(PermissionKey.SCAN))
        assertTrue(member.can(PermissionKey.ALARM))

        assertFalse(member.can(PermissionKey.PHOTO))
        assertFalse(member.can(PermissionKey.MOTION))
        assertFalse(member.can(PermissionKey.NETWORK))
        assertFalse(member.can(PermissionKey.POLICY))
    }

    @Test
    fun `permission keys are exactly the eight contract keys`() {
        assertEquals(
            setOf("chat", "photo", "voice", "motion", "network", "scan", "policy", "alarm"),
            PermissionKey.entries.map { it.wire }.toSet(),
        )
        assertEquals(8, PermissionKey.entries.size)
    }

    @Test
    fun `stop is not a permission key so it stays ungated by design`() {
        // STOP is never checked against can(); the emergency stop stays
        // available to every identity (ui-spec section 2). The guard here
        // keeps the permission enum from ever growing a STOP entry.
        PermissionKey.entries.forEach { key ->
            assertTrue(key.wire != "stop")
        }
        assertEquals(IntentTokens.STOP, "STOP")
    }
}
