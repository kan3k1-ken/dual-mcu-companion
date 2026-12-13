package dev.companion.console

import android.content.Context
import android.content.res.Configuration
import android.os.Bundle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import dev.companion.console.ui.CompanionApp
import dev.companion.console.ui.login.LocalNetworkAccess
import dev.companion.console.ui.theme.CompanionConsoleTheme
import java.util.Locale

class MainActivity : AppCompatActivity() {

    override fun attachBaseContext(newBase: Context) {
        // 进程启动即应用上次选择的应用内语言(空 = 跟随系统)。
        val sp = newBase.getSharedPreferences("companion_console_session", Context.MODE_PRIVATE)
        val tag = sp.getString("languageTag", "").orEmpty()
        super.attachBaseContext(localized(newBase, tag))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (android.os.Build.VERSION.SDK_INT >= 34) {
            // 界面重建(系统级语言变化等)时去掉系统过渡动画
            overrideActivityTransition(
                android.app.Activity.OVERRIDE_TRANSITION_OPEN, 0, 0,
            )
            overrideActivityTransition(
                android.app.Activity.OVERRIDE_TRANSITION_CLOSE, 0, 0,
            )
        }
        enableEdgeToEdge()
        setContent {
            val container = (application as CompanionApplication).container
            val dark = when (container.themeMode) {
                "light" -> false
                "dark" -> true
                else -> isSystemInDarkTheme()
            }
            // 语言:本地状态派生本地化 Context —— 切换零重建、零闪屏
            val tag = container.languageTag
            val context = LocalContext.current
            val localized = remember(tag) { localized(context, tag) }
            // Keep the permission gate under the Activity context. Activity Result
            // launchers resolve their registry owner from that context.
            LocalNetworkAccess(demoMode = container.demoMode) {
                CompositionLocalProvider(
                    LocalContext provides localized,
                    LocalConfiguration provides localized.resources.configuration,
                ) {
                    CompanionConsoleTheme(darkTheme = dark) {
                        CompanionApp(container = container)
                    }
                }
            }
        }
    }
}

private fun localized(base: Context, tag: String): Context =
    if (tag.isEmpty()) base else {
        val config = Configuration(base.resources.configuration).apply {
            setLocale(Locale.forLanguageTag(tag))
        }
        base.createConfigurationContext(config)
    }
