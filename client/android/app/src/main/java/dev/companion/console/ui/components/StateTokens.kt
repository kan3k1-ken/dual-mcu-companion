package dev.companion.console.ui.components

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import dev.companion.console.R
import dev.companion.console.ui.theme.LocalClayColors
import java.util.Locale

enum class TokenSeverity { OK, WARN, BAD, NEUTRAL }

/**
 * Severity mapping for server-owned reason tokens. Unknown tokens stay
 * neutral instead of being guessed into a passing or failing bucket.
 */
fun tokenSeverity(token: String?): TokenSeverity {
    val value = token?.trim()?.uppercase(Locale.ROOT) ?: return TokenSeverity.NEUTRAL
    return when (value) {
        "AVAILABLE", "ACCEPTED", "COMPLETED", "PHOTO_READY", "SAFE_IDLE", "ACTIVE",
        "ONLINE", "NOMINAL",
        -> TokenSeverity.OK
        "QUEUED", "PENDING", "STALE", "RESOURCE_BUSY", "HOME_NOT_CONFIGURED",
        "MOBILITY_NOT_INSTALLED", "LIMITED", "NOT_CONFIGURED", "DEGRADED",
        "NOT_AVAILABLE", "AWAITING_API",
        -> TokenSeverity.WARN
        "PRIVACY_DISABLED", "PRIVACY_UNKNOWN", "AUTH_REQUIRED", "REJECTED", "OFFLINE",
        "EMERGENCY_STOP", "CAPTURE_FAILED", "CAMERA_PROVIDER_UNAVAILABLE",
        "PHOTO_REQUEST_REJECTED", "PHOTO_NOT_AVAILABLE", "MALFORMED_RESPONSE",
        "MALFORMED_REQUEST", "PERMISSION_DENIED",
        -> TokenSeverity.BAD
        else -> TokenSeverity.NEUTRAL
    }
}

@Composable
fun StateTokenChip(token: String?, modifier: Modifier = Modifier) {
    val clay = LocalClayColors.current
    val colors = when (tokenSeverity(token)) {
        TokenSeverity.OK -> clay.chipOkBg to clay.chipOkFg
        TokenSeverity.WARN -> clay.chipWarnBg to clay.chipWarnFg
        TokenSeverity.BAD -> clay.chipBadBg to clay.chipBadFg
        TokenSeverity.NEUTRAL -> clay.chipNeutralBg to clay.chipNeutralFg
    }
    Surface(
        color = colors.first,
        contentColor = colors.second,
        shape = MaterialTheme.shapes.small,
        modifier = modifier,
    ) {
        Text(
            text = token ?: stringResource(R.string.token_none),
            style = MaterialTheme.typography.labelSmall,
            fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.SemiBold,
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
        )
    }
}

@Composable
fun PanelCard(
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit,
) {
    ClayCard(modifier = modifier) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
            content = content,
        )
    }
}

@Composable
fun StatusRow(label: String, token: String?, modifier: Modifier = Modifier) {
    Row(
        modifier = modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.weight(1f),
        )
        StateTokenChip(token = token)
    }
}
