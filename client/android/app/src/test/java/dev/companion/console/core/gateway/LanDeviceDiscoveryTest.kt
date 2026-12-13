package dev.companion.console.core.gateway

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class LanDeviceDiscoveryTest {
    private val attributes = mapOf(
        "product" to "companion-core".toByteArray(),
        "api" to "v1".toByteArray(),
    )

    @Test
    fun acceptsDeviceWithMatchingProductAndApi() {
        assertEquals(
            DiscoveredDevice("Companion-123456", "http://192.168.1.5:80"),
            companionDevice("Companion-123456", "_http._tcp.", "192.168.1.5", 80, attributes),
        )
    }

    @Test
    fun formatsIpv6ScopeForHttp() {
        assertEquals(
            "http://[fe80::1%25wlan0]:8080",
            companionDevice("Companion-123456", "_http._tcp", "fe80::1%wlan0", 8080, attributes)?.baseUrl,
        )
    }

    @Test
    fun rejectsUnrelatedServicesAndUnresolvedEndpoints() {
        assertNull(companionDevice("Printer", "_http._tcp", "192.168.1.5", 80, attributes))
        assertNull(companionDevice("Companion-1", "_ssh._tcp", "192.168.1.5", 80, attributes))
        assertNull(companionDevice("Companion-1", "_http._tcp", null, 80, attributes))
        assertNull(companionDevice("Companion-1", "_http._tcp", "192.168.1.5", 0, attributes))
        assertNull(companionDevice("Companion-1", "_http._tcp", "192.168.1.5", 65536, attributes))
    }

    @Test
    fun rejectsMissingAndIncompatibleTxtMetadata() {
        assertNull(companionDevice("Companion-1", "_http._tcp", "192.168.1.5", 80, emptyMap()))
        assertNull(
            companionDevice(
                "Companion-1", "_http._tcp", "192.168.1.5", 80,
                attributes + ("api" to "v2".toByteArray()),
            ),
        )
        assertNull(
            companionDevice(
                "Companion-1", "_http._tcp", "192.168.1.5", 80,
                attributes + ("product" to "other-product".toByteArray()),
            ),
        )
    }
}
