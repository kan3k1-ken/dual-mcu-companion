package dev.companion.console.ui.components

import org.junit.Assert.assertEquals
import org.junit.Test

class TokenSeverityTest {

    @Test
    fun `privacy disabled fails closed as bad`() {
        assertEquals(TokenSeverity.BAD, tokenSeverity("PRIVACY_DISABLED"))
    }

    @Test
    fun `safety idle and acceptance read as ok`() {
        assertEquals(TokenSeverity.OK, tokenSeverity("SAFE_IDLE"))
        assertEquals(TokenSeverity.OK, tokenSeverity("ACCEPTED"))
        assertEquals(TokenSeverity.OK, tokenSeverity("PHOTO_READY"))
    }

    @Test
    fun `not installed and not configured read as warn`() {
        assertEquals(TokenSeverity.WARN, tokenSeverity("HOME_NOT_CONFIGURED"))
        assertEquals(TokenSeverity.WARN, tokenSeverity("MOBILITY_NOT_INSTALLED"))
        assertEquals(TokenSeverity.WARN, tokenSeverity("PENDING"))
    }

    @Test
    fun `unknown or missing tokens stay neutral`() {
        assertEquals(TokenSeverity.NEUTRAL, tokenSeverity(null))
        assertEquals(TokenSeverity.NEUTRAL, tokenSeverity(""))
        assertEquals(TokenSeverity.NEUTRAL, tokenSeverity("SOMETHING_NEW_FROM_SERVER"))
    }

    @Test
    fun `matching is case insensitive`() {
        assertEquals(TokenSeverity.OK, tokenSeverity("accepted"))
        assertEquals(TokenSeverity.BAD, tokenSeverity("offline"))
    }

    @Test
    fun `network and nominal tokens read as ok`() {
        assertEquals(TokenSeverity.OK, tokenSeverity("ONLINE"))
        assertEquals(TokenSeverity.OK, tokenSeverity("NOMINAL"))
    }

    @Test
    fun `degraded and awaiting api read as warn`() {
        assertEquals(TokenSeverity.WARN, tokenSeverity("DEGRADED"))
        assertEquals(TokenSeverity.WARN, tokenSeverity("AWAITING_API"))
        assertEquals(TokenSeverity.WARN, tokenSeverity("NOT_AVAILABLE"))
    }

    @Test
    fun `permission denied reads as bad`() {
        assertEquals(TokenSeverity.BAD, tokenSeverity("PERMISSION_DENIED"))
    }
}
