package dev.companion.console.core

import android.content.Context
import android.content.SharedPreferences
import dev.companion.console.core.model.Role

/**
 * Bounded non-secret session persistence: device address, session id and role.
 * The optional PIN vault stores only Keystore-protected ciphertext separately.
 */
class SessionPreferences internal constructor(private val prefs: SharedPreferences) {
    constructor(context: Context) : this(context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE))

    init {
        prefs.edit().remove(LEGACY_KEY_SAVED_PASSWORD).apply()
    }

    var baseUrl: String
        get() = prefs.getString(KEY_BASE_URL, null)?.trimEnd('/') ?: ""
        set(value) {
            prefs.edit().putString(KEY_BASE_URL, value.trim().trimEnd('/')).apply()
        }

    var sessionId: Long
        get() = prefs.getLong(KEY_SESSION_ID, 0L)
        set(value) {
            prefs.edit().putLong(KEY_SESSION_ID, value).apply()
        }

    var roleWire: String
        get() = prefs.getString(KEY_ROLE, null) ?: ""
        set(value) {
            prefs.edit().putString(KEY_ROLE, value).apply()
        }

    /** "system" | "light" | "dark" —— 应用内主题三态,默认跟随系统。 */
    var themeMode: String
        get() = prefs.getString(KEY_THEME, "system") ?: "system"
        set(value) {
            prefs.edit().putString(KEY_THEME, value).apply()
        }

    /** "" = 跟随系统;否则为 BCP-47 标签(如 zh-CN / en-US)。 */
    var languageTag: String
        get() = prefs.getString(KEY_LANG, "") ?: ""
        set(value) {
            prefs.edit().putString(KEY_LANG, value).apply()
        }

    fun clearSession() {
        prefs.edit()
            .remove(KEY_SESSION_ID)
            .remove(KEY_ROLE)
            .remove(LEGACY_KEY_SAVED_PASSWORD)
            .apply()
    }

    private companion object {
        const val PREFS_NAME = "companion_console_session"
        const val KEY_BASE_URL = "baseUrl"
        const val LEGACY_KEY_SAVED_PASSWORD = "savedPassword"
        const val KEY_SESSION_ID = "sessionId"
        const val KEY_ROLE = "role"
        const val KEY_THEME = "themeMode"
        const val KEY_LANG = "languageTag"
    }
}
