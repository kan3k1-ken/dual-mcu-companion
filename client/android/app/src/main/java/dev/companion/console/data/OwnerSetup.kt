package dev.companion.console.data

import dev.companion.console.core.gateway.DeviceGateway
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.LoginGrant
import dev.companion.console.core.model.ProtocolTokens
import kotlinx.coroutines.delay

private const val MAX_PIN_ATTEMPTS = 20
private const val RETRY_INTERVAL_MS = 500L

/** Acknowledged setup may be pending on U5; retry login, never owner creation. */
internal suspend fun provisionAndLoginOwner(
    gateway: DeviceGateway,
    config: ConnectionConfig,
    name: String,
    password: String,
    proof: String,
    stillSelected: () -> Boolean,
): GatewayResult<LoginGrant> {
    if (!stillSelected()) return GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED)
    when (val result = gateway.provisionOwner(config, name, password, proof)) {
        is GatewayResult.Ok -> if (result.value != "U5_PENDING") return GatewayResult.Malformed
        is GatewayResult.Rejected -> return result
        is GatewayResult.Offline -> return result
        GatewayResult.Malformed -> return GatewayResult.Malformed
    }
    var remaining = MAX_PIN_ATTEMPTS
    while (true) {
        if (!stillSelected()) return GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED)
        val result = gateway.loginPassword(config, password)
        if (!stillSelected()) return GatewayResult.Rejected(ProtocolTokens.DEVICE_CHANGED)
        remaining--
        if (remaining == 0 || result !is GatewayResult.Rejected) return result
        when (result.reason) {
            "U5_PENDING", "U5_UNAVAILABLE", "RESOURCE_BUSY" -> delay(RETRY_INTERVAL_MS)
            else -> return result
        }
    }
}
