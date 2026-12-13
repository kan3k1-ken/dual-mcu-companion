package dev.companion.console.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.R
import dev.companion.console.ui.theme.LocalClayColors
import java.util.Locale
import kotlinx.coroutines.delay

/** Grab handle + title row shared by every ModalBottomSheet. */
@Composable
fun SheetHeader(title: String, chip: (@Composable () -> Unit)? = null) {
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Box(
            Modifier
                .padding(top = 6.dp, bottom = 10.dp)
                .size(width = 44.dp, height = 5.dp),
        ) {
            Box(
                Modifier
                    .fillMaxWidth()
                    .height(5.dp)
                    .clip(RoundedCornerShape(99.dp))
                    .background(LocalClayColors.current.track),
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = title,
                fontSize = 15.sp,
                fontWeight = FontWeight.ExtraBold,
                color = MaterialTheme.colorScheme.onSurface,
            )
            chip?.invoke()
        }
    }
}

/** "CURRENT · Ns" freshness chip mirroring the prototype header token. */
@Composable
fun CurrentChip() {
    var seconds by remember { mutableIntStateOf(0) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(1000)
            seconds++
        }
    }
    StateTokenChip(token = stringResource(R.string.current_token_fmt, 12 + seconds % 6))
}

@Composable
internal fun SheetColumn(content: @Composable androidx.compose.foundation.layout.ColumnScope.() -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .padding(bottom = 24.dp)
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(8.dp),
        content = content,
    )
}

@Composable
internal fun TrendCard(title: String, values: List<Float>, min: String, now: String, max: String) {
    ClayCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(12.dp)) {
            SectionLabel(title)
            Spacer(Modifier.height(4.dp))
            Sparkline(
                values = values,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(42.dp),
            )
            Spacer(Modifier.height(6.dp))
            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                DimText(stringResource(R.string.trend_min_fmt, min))
                DimText(stringResource(R.string.trend_now_fmt, now))
                DimText(stringResource(R.string.trend_max_fmt, max))
            }
        }
    }
}

@Composable
internal fun KeyValueRow(label: String, value: String) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        SectionLabel(label)
        MonoValue(value)
    }
}

internal fun f1(value: Double): String = String.format(Locale.US, "%.1f", value)

internal fun signed(value: Float): String =
    (if (value >= 0) "+" else "") + String.format(Locale.US, "%.1f", value)

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun TempDetailSheet(
    temperatureC: Double,
    onDismiss: () -> Unit,
    onSimulateHeat: (() -> Unit)?,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_temp)) { CurrentChip() }
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                GaugeArc(
                    fraction = ((temperatureC + 10.0) / 50.0).toFloat(),
                    color = LocalClayColors.current.gaugeOrange,
                    modifier = Modifier.size(width = 180.dp, height = 100.dp),
                    stroke = 10.dp,
                )
            }
            Row(
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.align(Alignment.CenterHorizontally),
            ) {
                LilaChip("MEASURED")
                StateTokenChip(token = f1(temperatureC) + "°C")
            }
            onSimulateHeat?.let { simulate ->
                Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                    ClayMiniButton(label = stringResource(R.string.simulate_heat), onClick = simulate)
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HumidityDetailSheet(
    humidityPercent: Double,
    onDismiss: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_hum)) { CurrentChip() }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                GaugeArc(
                    fraction = (humidityPercent / 100.0).toFloat(),
                    color = LocalClayColors.current.gaugeGreen,
                    modifier = Modifier.size(width = 120.dp, height = 70.dp),
                    stroke = 10.dp,
                )
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Text(
                        text = "${humidityPercent.toInt()}%",
                        fontSize = 24.sp,
                        fontWeight = FontWeight.ExtraBold,
                    )
                    LilaChip("MEASURED")
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun BatteryDetailSheet(
    percent: Int,
    externalPowerPresent: Boolean?,
    onDismiss: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_bat)) { StateTokenChip(token = "MEASURED") }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                BatteryGlyph(percent = percent, modifier = Modifier.size(width = 120.dp, height = 64.dp))
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    Text(
                        text = "$percent%",
                        fontSize = 26.sp,
                        fontWeight = FontWeight.ExtraBold,
                    )
                    StateTokenChip(
                        token = when (externalPowerPresent) {
                            true -> "EXTERNAL_POWER"
                            false -> "BATTERY"
                            null -> "UNKNOWN"
                        },
                    )
                }
            }
        }
    }
}

/** Battery body + cap + fill drawn with Canvas (v13 `sheet-bat`). */
@Composable
private fun BatteryGlyph(percent: Int, modifier: Modifier = Modifier) {
    val clay = LocalClayColors.current
    val glyphSurface = MaterialTheme.colorScheme.surfaceVariant
    val glyphOutline = MaterialTheme.colorScheme.outlineVariant
    Canvas(modifier = modifier) {
        val bodyTopLeft = Offset(4.dp.toPx(), 10.dp.toPx())
        val bodySize = Size(104.dp.toPx(), 44.dp.toPx())
        drawRoundRect(
            color = glyphSurface,
            topLeft = bodyTopLeft,
            size = bodySize,
            cornerRadius = CornerRadius(14.dp.toPx()),
        )
        drawRoundRect(
            color = glyphOutline,
            topLeft = bodyTopLeft,
            size = bodySize,
            cornerRadius = CornerRadius(14.dp.toPx()),
            style = Stroke(3.dp.toPx()),
        )
        drawRoundRect(
            color = glyphOutline,
            topLeft = Offset(110.dp.toPx(), 24.dp.toPx()),
            size = Size(7.dp.toPx(), 16.dp.toPx()),
            cornerRadius = CornerRadius(3.dp.toPx()),
        )
        val fillWidth = (percent.coerceIn(0, 100) / 100f) * 94.dp.toPx()
        if (fillWidth > 1f) {
            drawRoundRect(
                brush = Brush.horizontalGradient(listOf(clay.batteryGreenSoft, clay.batteryGreen)),
                topLeft = Offset(10.dp.toPx(), 16.dp.toPx()),
                size = Size(fillWidth, 32.dp.toPx()),
                cornerRadius = CornerRadius(9.dp.toPx()),
            )
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun TofDetailSheet(
    millimeters: Int,
    onDismiss: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_tof)) { StateTokenChip(token = "MEASURED") }
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                modifier = Modifier.fillMaxWidth(),
                verticalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Row(verticalAlignment = Alignment.Bottom) {
                    Text(
                        text = "$millimeters",
                        fontSize = 34.sp,
                        fontWeight = FontWeight.ExtraBold,
                    )
                    Text(
                        text = " mm",
                        fontSize = 14.sp,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.padding(bottom = 6.dp),
                    )
                }
            }
            TofBar(millimeters = millimeters, modifier = Modifier.fillMaxWidth())
            Row(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                DimText(stringResource(R.string.tof_near))
                DimText(stringResource(R.string.tof_mid))
                DimText(stringResource(R.string.tof_far))
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun MpuDetailSheet(
    tiltX: Float,
    tiltY: Float,
    yaw: Float?,
    state: String?,
    onDismiss: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_mpu)) { StateTokenChip(token = state ?: "UNKNOWN") }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                BubbleLevel(tiltX = tiltX, tiltY = tiltY, sizeDp = 76.dp)
                Column(Modifier.weight(1f)) {
                    KeyValueRow(stringResource(R.string.axis_x), signed(tiltX) + "°")
                    KeyValueRow(stringResource(R.string.axis_y), signed(tiltY) + "°")
                    KeyValueRow(stringResource(R.string.axis_z), yaw?.let { f1(it.toDouble()) + "°" } ?: "UNKNOWN")
                }
            }
            yaw?.let { heading ->
                ClayCard(Modifier.fillMaxWidth()) {
                    Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        SectionLabel(stringResource(R.string.compass_title))
                        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                            Box(contentAlignment = Alignment.Center) {
                                CompassDial(yawDegrees = heading)
                                CompassLabels()
                            }
                        }
                    }
                }
            }
        }
    }
}

// Deterministic demo trend series mirroring the prototype sparklines.
internal val TEMP_TREND = listOf(0.45f, 0.4f, 0.5f, 0.35f, 0.55f, 0.45f, 0.65f, 0.55f, 0.75f, 0.68f, 0.8f)
internal val HUM_TREND = listOf(0.5f, 0.55f, 0.45f, 0.6f, 0.5f, 0.68f, 0.58f, 0.72f, 0.65f, 0.78f, 0.72f)
internal val TOF_TREND = listOf(0.75f, 0.7f, 0.62f, 0.66f, 0.5f, 0.55f, 0.4f, 0.45f, 0.32f, 0.28f)
