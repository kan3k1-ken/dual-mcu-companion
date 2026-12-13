package dev.companion.console.core.gateway

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Handler
import android.os.Looper
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow

data class DiscoveredDevice(val name: String, val baseUrl: String)

data class DeviceDiscoveryState(
    val searching: Boolean = false,
    val devices: List<DiscoveredDevice> = emptyList(),
    val failed: Boolean = false,
    val completed: Boolean = false,
)

internal fun companionDevice(
    name: String,
    type: String,
    host: String?,
    port: Int,
    attributes: Map<String, ByteArray>,
): DiscoveredDevice? {
    if (!name.startsWith("Companion-") || type.trimEnd('.') != "_http._tcp" ||
        host.isNullOrBlank() || port !in 1..65535 ||
        attributes["product"]?.toString(Charsets.UTF_8) != "companion-core" ||
        attributes["api"]?.toString(Charsets.UTF_8) != "v1"
    ) return null
    val address = if (host.contains(':')) "[${host.replace("%", "%25")}]" else host
    return DiscoveredDevice(name, "http://$address:$port")
}

/** One bounded scan, with serialized resolves for older Android NSD implementations. */
@Suppress("DEPRECATION")
class LanDeviceDiscovery(context: Context) {
    private val manager = context.getSystemService(Context.NSD_SERVICE) as NsdManager
    private val handler = Handler(Looper.getMainLooper())
    private val mutableState = MutableStateFlow(DeviceDiscoveryState())
    val state = mutableState.asStateFlow()
    private var generation = 0L
    private var listener: NsdManager.DiscoveryListener? = null
    private var timeout: Runnable? = null
    private val present = mutableSetOf<String>()
    private val pending = ArrayDeque<NsdServiceInfo>()
    private var resolving = false

    fun start() {
        if (listener != null) return
        val scan = ++generation
        mutableState.value = DeviceDiscoveryState(searching = true)
        present.clear()
        pending.clear()
        resolving = false
        val discovery = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(type: String) = Unit
            override fun onDiscoveryStopped(type: String) {
                dispatch(scan) { finish(stop = false, completed = true) }
            }
            override fun onStartDiscoveryFailed(type: String, error: Int) {
                dispatch(scan) { finish(failed = true) }
            }
            override fun onStopDiscoveryFailed(type: String, error: Int) {
                dispatch(scan) { finish(failed = true, stop = false) }
            }
            override fun onServiceFound(service: NsdServiceInfo) {
                dispatch(scan) {
                    if (service.serviceType.trimEnd('.') == "_http._tcp" &&
                        service.serviceName.startsWith("Companion-") &&
                        present.size < 16 && present.add(service.serviceName)
                    ) {
                        pending.addLast(service)
                        resolveNext(scan)
                    }
                }
            }
            override fun onServiceLost(service: NsdServiceInfo) {
                dispatch(scan) {
                    present.remove(service.serviceName)
                    pending.removeAll { it.serviceName == service.serviceName }
                    mutableState.value = mutableState.value.copy(
                        devices = mutableState.value.devices.filter { it.name != service.serviceName },
                    )
                }
            }
        }
        listener = discovery
        timeout = Runnable { if (generation == scan) finish(completed = true) }.also {
            handler.postDelayed(it, 10_000L)
        }
        try {
            manager.discoverServices("_http._tcp.", NsdManager.PROTOCOL_DNS_SD, discovery)
        } catch (_: RuntimeException) {
            finish(failed = true)
        }
    }

    fun stop() = finish()

    private fun dispatch(scan: Long, action: () -> Unit) {
        handler.post { if (generation == scan && listener != null) action() }
    }

    private fun resolveNext(scan: Long) {
        if (resolving || pending.isEmpty()) return
        val service = pending.removeFirst()
        resolving = true
        val resolver = object : NsdManager.ResolveListener {
            override fun onResolveFailed(info: NsdServiceInfo, error: Int) {
                dispatch(scan) {
                    resolving = false
                    present.remove(service.serviceName)
                    resolveNext(scan)
                }
            }
            override fun onServiceResolved(info: NsdServiceInfo) {
                dispatch(scan) {
                    resolving = false
                    if (service.serviceName in present) {
                        val device = companionDevice(
                            info.serviceName, info.serviceType, info.host?.hostAddress,
                            info.port, info.attributes,
                        )
                        if (device != null) {
                            mutableState.value = mutableState.value.copy(
                                devices = (mutableState.value.devices.filter { it.name != device.name } + device)
                                    .sortedBy { it.name },
                            )
                        }
                    }
                    resolveNext(scan)
                }
            }
        }
        try {
            manager.resolveService(service, resolver)
        } catch (_: RuntimeException) {
            resolving = false
            present.remove(service.serviceName)
            resolveNext(scan)
        }
    }

    private fun finish(failed: Boolean = false, stop: Boolean = true, completed: Boolean = false) {
        val active = listener
        listener = null
        ++generation
        timeout?.let(handler::removeCallbacks)
        timeout = null
        pending.clear()
        present.clear()
        resolving = false
        if (stop && active != null) {
            try {
                manager.stopServiceDiscovery(active)
            } catch (_: RuntimeException) {
                // Android may already have released a failed registration.
            }
        }
        mutableState.value = mutableState.value.copy(
            searching = false, failed = failed, completed = completed,
        )
    }
}
