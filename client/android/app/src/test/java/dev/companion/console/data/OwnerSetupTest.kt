package dev.companion.console.data

import android.content.SharedPreferences
import dev.companion.console.core.SessionPreferences
import dev.companion.console.core.gateway.DeviceGateway
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.gateway.MockGateway
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.LoginGrant
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.ProtocolTokens
import dev.companion.console.core.model.Role
import java.lang.reflect.Proxy
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.async
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Test

class OwnerSetupTest {
    private val device = ConnectionConfig("http://192.0.2.10")
    private val grant = LoginGrant(
        Person(id = "administrator", name = "Owner", role = MemberRole.ADMIN, password = ""),
        DeviceSession(id = 73L, role = Role.ADMINISTRATOR),
    )

    @Test
    fun `one create and transient login retries on the same device`() = runTest {
        val responses = ArrayDeque(listOf(
            GatewayResult.Rejected("U5_PENDING"),
            GatewayResult.Rejected("U5_UNAVAILABLE"),
            GatewayResult.Rejected("RESOURCE_BUSY"),
            GatewayResult.Ok(grant),
        ))
        val gateway = SetupGateway { responses.removeFirst() }
        assertEquals(GatewayResult.Ok(grant), setup(gateway))
        assertEquals(listOf("create" to device) + List(4) { "login" to device }, gateway.calls)
    }

    @Test
    fun `PIN denial or lockout does not cause repeated guesses`() = runTest {
        for (reason in listOf("AUTH_REQUIRED", "LOGIN_LOCKED", "PERSISTENCE_FAILED")) {
            val denial = GatewayResult.Rejected(reason)
            val gateway = SetupGateway { denial }
            assertEquals(denial, setup(gateway))
            assertEquals(listOf("create" to device, "login" to device), gateway.calls)
        }
    }

    @Test
    fun `retry exhaustion preserves the actual final reason`() = runTest {
        val busy = GatewayResult.Rejected("RESOURCE_BUSY")
        val gateway = SetupGateway { busy }
        assertEquals(busy, setup(gateway))
        assertEquals(listOf("create" to device) + List(20) { "login" to device }, gateway.calls)
    }

    @Test
    fun `no PIN login without the expected pending acknowledgement`() = runTest {
        for ((ack, expected) in listOf(
            GatewayResult.Offline() to GatewayResult.Offline(),
            GatewayResult.Rejected("ADMINISTRATOR_EXISTS") to GatewayResult.Rejected("ADMINISTRATOR_EXISTS"),
            GatewayResult.Ok("UNEXPECTED") to GatewayResult.Malformed,
        )) {
            val gateway = SetupGateway(ack) { GatewayResult.Ok(grant) }
            assertEquals(expected, setup(gateway))
            assertEquals(listOf("create" to device), gateway.calls)
        }
    }

    @Test
    fun `device change during a pending request prevents reusing its PIN`() = runTest {
        var selected = true
        val gateway = SetupGateway {
            selected = false
            GatewayResult.Rejected("U5_PENDING")
        }
        assertEquals(GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED), setup(gateway) { selected })
        assertEquals(listOf("create" to device, "login" to device), gateway.calls)
    }

    @Test
    fun `a late successful response must not become a session on a different device`() = runTest {
        var selected = true
        val gateway = SetupGateway {
            selected = false
            GatewayResult.Ok(grant)
        }
        assertEquals(GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED), setup(gateway) { selected })
        assertEquals(listOf("create" to device, "login" to device), gateway.calls)
    }

    @Test
    fun `selecting away and back invalidates an in-flight owner login`() = runTest {
        assertInFlightInvalidated {
            configureDevice("http://192.0.2.20")
            configureDevice(device.baseUrl)
        }
    }

    @Test
    fun `disconnect invalidates an in-flight owner login`() = runTest {
        assertInFlightInvalidated { disconnect() }
    }

    private suspend fun assertInFlightInvalidated(invalidate: ConsoleRepository.() -> Unit) =
        kotlinx.coroutines.coroutineScope {
            val started = CompletableDeferred<Unit>()
            val response = CompletableDeferred<GatewayResult<LoginGrant>>()
            val gateway = SetupGateway {
                started.complete(Unit)
                response.await()
            }
            val preferences = memoryPreferences()
            val repo = ConsoleRepository(gateway, preferences)
            repo.configureDevice(device.baseUrl)
            val login = async { repo.provisionOwner("Owner", "5729", "24681357") }
            started.await()
            repo.invalidate()
            response.complete(GatewayResult.Ok(grant))
            assertEquals(GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED), login.await())
            assertEquals(ConnectionState.Disconnected, repo.sessionState.value)
            assertEquals(0L, preferences.sessionId)
        }

    private fun memoryPreferences(): SessionPreferences {
        val values = mutableMapOf<String, Any?>()
        val editorType = SharedPreferences.Editor::class.java
        val editor = Proxy.newProxyInstance(editorType.classLoader, arrayOf(editorType)) { proxy, method, args ->
            when (method.name) {
                "putString", "putLong" -> proxy.also { values[args[0] as String] = args[1] }
                "remove" -> proxy.also { values.remove(args[0] as String) }
                "apply" -> null
                else -> error("Unexpected editor call: ${method.name}")
            }
        }
        val prefsType = SharedPreferences::class.java
        val prefs = Proxy.newProxyInstance(prefsType.classLoader, arrayOf(prefsType)) { _, method, args ->
            when (method.name) {
                "edit" -> editor
                "getString", "getLong" -> values.getOrDefault(args[0] as String, args[1])
                else -> error("Unexpected preferences call: ${method.name}")
            }
        } as SharedPreferences
        return SessionPreferences(prefs)
    }

    private suspend fun setup(gateway: DeviceGateway, stillSelected: () -> Boolean = { true }) =
        provisionAndLoginOwner(gateway, device, "Owner", "5729", "24681357", stillSelected)

    private class SetupGateway(
        private val ack: GatewayResult<String> = GatewayResult.Ok("U5_PENDING"),
        private val login: suspend () -> GatewayResult<LoginGrant>,
    ) : DeviceGateway by MockGateway() {
        val calls = mutableListOf<Pair<String, ConnectionConfig>>()

        override suspend fun provisionOwner(
            config: ConnectionConfig,
            name: String,
            password: String,
            proof: String,
        ): GatewayResult<String> {
            calls += "create" to config
            return ack
        }

        override suspend fun loginPassword(
            config: ConnectionConfig,
            password: String,
        ): GatewayResult<LoginGrant> {
            calls += "login" to config
            return login()
        }
    }
}
