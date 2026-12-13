package dev.companion.console.data

import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.IntentAck
import dev.companion.console.core.model.ProtocolTokens
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class StopState(
    val running: Boolean = false,
    val lastToken: String? = null,
    /** Full acknowledgement for the STOP overlay (decision / queued / u5 pending). */
    val lastAck: IntentAck? = null,
)

/**
 * App-lifetime STOP controller so the emergency stop stays reachable from
 * every screen. STOP maps one-to-one to POST /api/v1/intent and is the only
 * intent the console admits; it is never permission-gated.
 */
class StopController(private val repository: ConsoleRepository) {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    private val _state = MutableStateFlow(StopState())
    val state: StateFlow<StopState> = _state.asStateFlow()

    fun stop() {
        if (_state.value.running) return
        _state.update { it.copy(running = true) }
        scope.launch {
            when (val result = repository.sendStop()) {
                is GatewayResult.Ok -> _state.update {
                    StopState(running = false, lastToken = result.value.reason, lastAck = result.value)
                }
                is GatewayResult.Rejected -> _state.update {
                    StopState(running = false, lastToken = result.reason)
                }
                is GatewayResult.Offline -> _state.update {
                    StopState(running = false, lastToken = ProtocolTokens.OFFLINE)
                }
                is GatewayResult.Malformed -> _state.update {
                    StopState(running = false, lastToken = ProtocolTokens.MALFORMED_RESPONSE)
                }
            }
        }
    }
}
