package dev.companion.console

import android.app.Application
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import dev.companion.console.core.SessionPreferences
import dev.companion.console.core.gateway.DeviceGateway
import dev.companion.console.core.gateway.LanHttpGateway
import dev.companion.console.core.gateway.MockGateway
import dev.companion.console.data.AuditLog
import dev.companion.console.data.ConsoleRepository
import dev.companion.console.data.StopController

/**
 * Bounded manual dependency container. The real LAN gateway is the default;
 * deterministic demo data requires the explicit companionDemoMode Gradle flag.
 */
class CompanionApplication : Application() {

    val container: AppContainer by lazy { AppContainer(this) }
}

class AppContainer(application: Application) {

    private val preferences = SessionPreferences(application)

    // 应用内主题/语言为 Compose 状态:切换即时重组,零重建、零闪屏。
    // 偏好仅用于跨进程启动恢复。
    var themeMode by mutableStateOf(preferences.themeMode)
        private set

    var languageTag by mutableStateOf(preferences.languageTag)
        private set

    fun updateThemeMode(mode: String) {
        themeMode = mode
        preferences.themeMode = mode
    }

    fun updateLanguageTag(tag: String) {
        languageTag = tag
        preferences.languageTag = tag
    }

    val gateway: DeviceGateway =
        if (USE_MOCK_GATEWAY) MockGateway() else LanHttpGateway()

    /** True while the mock gateway backs the UI: media/mood stay demo states. */
    val demoMode: Boolean = USE_MOCK_GATEWAY

    val repository: ConsoleRepository = ConsoleRepository(gateway, preferences)

    val stopController: StopController = StopController(repository)

    val auditLog: AuditLog = AuditLog()

    companion object {
        const val USE_MOCK_GATEWAY = BuildConfig.USE_MOCK_GATEWAY
    }
}
