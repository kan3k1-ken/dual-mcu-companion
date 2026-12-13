package dev.companion.console.ui.components

import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.R
import dev.companion.console.data.StopState
import dev.companion.console.ui.theme.LocalClayColors
import kotlinx.coroutines.delay

/**
 * Full-screen scan simulation for 扫一扫登录 U5: with the scan permission it
 * walks 搜索中… → 已捕获令牌 (one-time token pairing, AWAITING API on the
 * boards); without it the overlay only reports PERMISSION_DENIED verbatim.
 */
@Composable
fun ScanOverlay(
    hasScanPermission: Boolean,
    personName: String?,
    onClose: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    var captured by remember { mutableStateOf(false) }
    LaunchedEffect(hasScanPermission) {
        captured = false
        if (hasScanPermission) {
            delay(2100)
            captured = true
        }
    }
    Box(
        modifier = modifier
            .fillMaxSize()
            .background(Color(0xF00A0A10))
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, onClick = onClose),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(14.dp),
            modifier = Modifier.padding(horizontal = 32.dp),
        ) {
            Text(
                text = stringResource(R.string.scan_overlay_title),
                color = Color(0xFFCFE4FF),
                style = MaterialTheme.typography.labelLarge,
            )
            Box(
                modifier = Modifier
                    .size(180.dp)
                    .border(
                        androidx.compose.foundation.BorderStroke(
                            2.5.dp,
                            if (hasScanPermission) clay.scanBlue else clay.chipBadFg,
                        ),
                        RoundedCornerShape(22.dp),
                    ),
                contentAlignment = Alignment.Center,
            ) {
                if (hasScanPermission) {
                    ScanLine()
                    Text(
                        text = if (captured) {
                            stringResource(R.string.scan_captured)
                        } else {
                            stringResource(R.string.scan_searching)
                        },
                        color = Color(0xFF9FD4FF),
                        fontSize = 10.sp,
                        fontFamily = FontFamily.Monospace,
                        modifier = Modifier
                            .background(Color(0x66000000), RoundedCornerShape(99.dp))
                            .padding(horizontal = 10.dp, vertical = 4.dp),
                    )
                } else {
                    StateTokenChip(token = "—")
                }
            }
            Text(
                text = when {
                    !hasScanPermission -> stringResource(R.string.scan_denied)
                    captured -> stringResource(R.string.scan_paired_fmt, personName ?: "—")
                    else -> stringResource(R.string.scan_info)
                },
                color = if (!hasScanPermission) Color(0xFFFFB9B9) else Color(0xFFD9E6FF),
                fontSize = 12.sp,
                lineHeight = 18.sp,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth(),
            )
            Text(
                text = stringResource(R.string.action_cancel),
                color = Color(0xFF4A4458),
                fontWeight = FontWeight.Bold,
                fontSize = 12.sp,
                modifier = Modifier
                    .background(Color.White, RoundedCornerShape(12.dp))
                    .padding(horizontal = 16.dp, vertical = 10.dp),
            )
        }
    }
}

@Composable
private fun ScanLine() {
    val transition = rememberInfiniteTransition(label = "scanline")
    val progress by transition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = tween(1600),
            repeatMode = RepeatMode.Reverse,
        ),
        label = "scanProgress",
    )
    Box(
        Modifier
            .fillMaxWidth()
            .padding(horizontal = 22.dp),
    ) {
        Box(
            Modifier
                .fillMaxWidth()
                .height(3.dp)
                .offset(y = (150.dp * progress))
                .background(
                    LocalClayColors.current.scanBlue,
                    RoundedCornerShape(99.dp),
                ),
        )
    }
}

/**
 * Full-screen STOP acknowledgement overlay mirroring the prototype stop
 * overlay: giant STOP, the server token, and the raw decision fields.
 */
@Composable
fun StopOverlay(
    state: StopState,
    onClose: () -> Unit,
    modifier: Modifier = Modifier,
) {
    Box(
        modifier = modifier
            .fillMaxSize()
            .background(
                Brush.radialGradient(
                    colors = listOf(Color(0x52F0574F), Color(0xE01E141E)),
                    radius = 620f,
                ),
            )
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, onClick = onClose),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(14.dp),
            modifier = Modifier.padding(horizontal = 32.dp),
        ) {
            Text(
                text = stringResource(R.string.stop_title),
                color = Color.White,
                fontSize = 36.sp,
                fontWeight = FontWeight.ExtraBold,
                letterSpacing = 4.sp,
            )
            if (state.running) {
                Text(
                    text = stringResource(R.string.stop_sending),
                    color = Color(0xFFFFD9D9),
                    fontSize = 12.sp,
                )
            } else {
                StateTokenChip(token = state.lastToken)
                val ack = state.lastAck
                if (ack != null) {
                    Text(
                        text = stringResource(
                            R.string.stop_detail_fmt,
                            ack.decision ?: "—",
                            ack.intentQueued?.toString() ?: "—",
                            ack.u5DecisionPending?.toString() ?: "—",
                        ),
                        color = Color(0xFFFFD9D9),
                        fontSize = 12.sp,
                        lineHeight = 18.sp,
                        textAlign = TextAlign.Center,
                    )
                }
            }
            Text(
                text = stringResource(R.string.action_close),
                color = Color(0xFFC03434),
                fontWeight = FontWeight.Bold,
                fontSize = 12.sp,
                modifier = Modifier
                    .background(Color.White, RoundedCornerShape(12.dp))
                    .padding(horizontal = 16.dp, vertical = 10.dp),
            )
        }
    }
}
