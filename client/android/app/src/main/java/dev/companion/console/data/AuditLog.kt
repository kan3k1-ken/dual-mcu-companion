package dev.companion.console.data

import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/** Tone of an audit row, mirroring the prototype chips (ok / info / warn / bad). */
enum class AuditTone { OK, INFO, WARN, BAD }

data class AuditEntry(
    val id: Long,
    val timeMillis: Long,
    /** Event key, e.g. LOGIN, STOP, MEMBER_ENROLL. */
    val what: String,
    /** Reason token or short resolved copy shown on the right. */
    val reason: String,
    val tone: AuditTone,
)

/**
 * Live in-memory audit stream shown on the 设置·审计 tab. Server-side audit
 * persistence is a firmware task; entries here are console-local only and
 * never presented as server records.
 */
class AuditLog {

    private val counter = AtomicLong(0L)

    private val _entries = MutableStateFlow<List<AuditEntry>>(emptyList())
    val entries: StateFlow<List<AuditEntry>> = _entries.asStateFlow()

    fun add(what: String, reason: String, tone: AuditTone) {
        _entries.update { current ->
            listOf(
                AuditEntry(
                    id = counter.incrementAndGet(),
                    timeMillis = System.currentTimeMillis(),
                    what = what,
                    reason = reason,
                    tone = tone,
                ),
            ) + current
        }
    }
}
