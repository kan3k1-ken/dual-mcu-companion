package dev.companion.console.ui.mood

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.R
import dev.companion.console.core.model.EmotionCatalog
import dev.companion.console.core.model.MoodDay
import dev.companion.console.core.model.MoodToday
import dev.companion.console.ui.components.ClayButton
import dev.companion.console.ui.components.ClayCard
import dev.companion.console.ui.components.ClayMiniButton
import dev.companion.console.ui.components.ChipTone
import dev.companion.console.ui.components.DimText
import dev.companion.console.ui.components.KeyValueRow
import dev.companion.console.ui.components.SectionLabel
import dev.companion.console.ui.components.SheetColumn
import dev.companion.console.ui.components.SheetHeader
import dev.companion.console.ui.components.Sparkline
import dev.companion.console.ui.components.StateTokenChip
import dev.companion.console.ui.components.TonedChip
import dev.companion.console.ui.theme.LocalClayColors
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring

/**
 * U5 state-machine V/A/C projection. Historical curves and interaction
 * statistics are available only in the explicitly selected demo mode.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun MoodSheet(
    mood: MoodToday?,
    moodToken: String?,
    demoMode: Boolean,
    onDismiss: () -> Unit,
    onOpenWeek: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_mood)) {
                if (mood != null) {
                    TonedChip(
                        text = stringResource(if (demoMode) R.string.mood_demo else R.string.mood_source),
                        tone = ChipTone.OK,
                    )
                } else {
                    StateTokenChip(token = moodToken)
                }
            }
            if (mood == null) {
                DimText(stringResource(R.string.mood_awaiting))
            } else {
                val moodWord = EmotionCatalog.moodWord(mood.valence, mood.arousal)
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                ) {
                    EmotionPlane(
                        valence = mood.valence,
                        arousal = mood.arousal,
                        modifier = Modifier.size(140.dp),
                    )
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(
                            text = moodWord,
                            fontSize = 22.sp,
                            fontWeight = FontWeight.ExtraBold,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                            LilaVAC("V", signedInt(mood.valence))
                            LilaVAC("A", mood.arousal.toString())
                            LilaVAC("C", mood.confidence.toString())
                        }
                        DimText(stringResource(R.string.mood_axis_hint))
                        mood.relationshipBand?.let { StateTokenChip(token = it) }
                    }
                }
                if (demoMode) {
                    ClayCard(Modifier.fillMaxWidth()) {
                        Column(Modifier.padding(12.dp)) {
                            SectionLabel(stringResource(R.string.mood_curve_title))
                            Sparkline(
                                values = MOOD_CURVE,
                                color = LocalClayColors.current.sparkBlue,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(42.dp),
                            )
                            Row(
                                Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                            ) {
                                DimText(stringResource(R.string.mood_time_09))
                                DimText(stringResource(R.string.mood_time_14))
                                DimText(stringResource(R.string.mood_time_now))
                            }
                        }
                    }
                    ClayCard(Modifier.fillMaxWidth()) {
                        Column(Modifier.padding(horizontal = 12.dp, vertical = 8.dp)) {
                            KeyValueRow(
                                stringResource(R.string.mood_stat_talk),
                                stringResource(R.string.mood_stat_talk_val, DEMO_TALK),
                            )
                            KeyValueRow(
                                stringResource(R.string.mood_stat_recognized),
                                stringResource(R.string.mood_stat_recognized_val, DEMO_RECOGNIZED),
                            )
                            KeyValueRow(
                                stringResource(R.string.mood_stat_presence),
                                stringResource(R.string.mood_stat_presence_val, DEMO_PRESENCE),
                            )
                        }
                    }
                }
            }
            ClayButton(
                label = stringResource(R.string.mood_open_week),
                onClick = onOpenWeek,
                modifier = Modifier.fillMaxWidth(),
            )
        }
    }
}

@Composable
private fun LilaVAC(label: String, value: String) {
    TonedChip(text = "$label $value", tone = ChipTone.LILA)
}

internal fun signedInt(value: Int): String = (if (value >= 0) "+" else "") + value

/**
 * The emotion four-quadrant plane (140dp): X = valence, Y = arousal, with the
 * quadrant labels 兴奋/紧张/低落/平静 and the animated current-state dot.
 */
@Composable
fun EmotionPlane(
    valence: Int,
    arousal: Int,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    val animatedV by animateFloatAsState(
        targetValue = valence.coerceIn(-1000, 1000) / 1000f,
        animationSpec = spring(dampingRatio = 0.65f, stiffness = 120f),
        label = "planeV",
    )
    val animatedA by animateFloatAsState(
        targetValue = arousal.coerceIn(0, 1000) / 1000f,
        animationSpec = spring(dampingRatio = 0.65f, stiffness = 120f),
        label = "planeA",
    )
    Box(modifier.clip(RoundedCornerShape(14.dp))) {
        Canvas(Modifier.size(140.dp)) {
            val cell = Size(58.dp.toPx(), 58.dp.toPx())
            val pad = 8.dp.toPx()
            // Top-left tense, top-right excited, bottom-left low, bottom-right calm.
            drawRoundRect(Color(0xFFFFEFD6).copy(alpha = 0.55f), Offset(pad, pad), cell, CornerRadius(10.dp.toPx()))
            drawRoundRect(Color(0xFFD9F5E6).copy(alpha = 0.55f), Offset(size.width - pad - cell.width, pad), cell, CornerRadius(10.dp.toPx()))
            drawRoundRect(Color(0xFFFFDDDD).copy(alpha = 0.45f), Offset(pad, size.height - pad - cell.height), cell, CornerRadius(10.dp.toPx()))
            drawRoundRect(Color(0xFFE6E0FF).copy(alpha = 0.55f), Offset(size.width - pad - cell.width, size.height - pad - cell.height), cell, CornerRadius(10.dp.toPx()))
            drawLine(
                Color(0xFFCFC8EA),
                Offset(size.width / 2f, pad),
                Offset(size.width / 2f, size.height - pad),
                1.5.dp.toPx(),
            )
            drawLine(
                Color(0xFFCFC8EA),
                Offset(pad, size.height / 2f),
                Offset(size.width - pad, size.height / 2f),
                1.5.dp.toPx(),
            )
        }
        QuadrantLabel(stringResource(R.string.quad_tense), Modifier.align(Alignment.TopStart))
        QuadrantLabel(stringResource(R.string.quad_excited), Modifier.align(Alignment.TopEnd))
        QuadrantLabel(stringResource(R.string.quad_low), Modifier.align(Alignment.BottomStart))
        QuadrantLabel(stringResource(R.string.quad_calm), Modifier.align(Alignment.BottomEnd))
        // Dot center in the 140x140 design space: x = 70 + vFrac*56,
        // y = 118 - aFrac*92; the glow box is 32dp, so subtract its half.
        val dotOffsetX = (70f + animatedV * 56f - 16f).dp
        val dotOffsetY = (118f - animatedA * 92f - 16f).dp
        Box(
            Modifier
                .align(Alignment.TopStart)
                .offset(x = dotOffsetX, y = dotOffsetY)
                .size(32.dp)
                .background(clay.chipLilaBg, RoundedCornerShape(99.dp)),
            contentAlignment = Alignment.Center,
        ) {
            Box(
                Modifier
                    .size(16.dp)
                    .background(Color(0xFF8F6FE0), RoundedCornerShape(99.dp)),
            )
        }
    }
}

@Composable
private fun QuadrantLabel(text: String, modifier: Modifier = Modifier) {
    Text(
        text = text,
        fontSize = 9.sp,
        fontWeight = FontWeight.Bold,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = modifier.padding(10.dp),
    )
}

/**
 * 心情周报 (v14): 7-day valence bars + arousal polyline + per-day mood words
 * + weekly stats + relation change + a generated summary.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun WeekSheet(
    week: List<MoodDay>?,
    demoMode: Boolean,
    onDismiss: () -> Unit,
    onBackToToday: () -> Unit,
) {
    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(stringResource(R.string.sheet_week)) {
                if (demoMode) {
                    TonedChip(text = stringResource(R.string.mood_demo), tone = ChipTone.LILA)
                }
            }
            if (week == null) {
                StateTokenChip(token = "AWAITING_API")
                DimText(stringResource(R.string.mood_awaiting))
            } else if (week.none { it.valence != null && it.arousal != null }) {
                StateTokenChip(token = "NOT_AVAILABLE")
                DimText(stringResource(R.string.mood_awaiting))
            } else {
                ClayCard(Modifier.fillMaxWidth()) {
                    Column(Modifier.padding(12.dp)) {
                        SectionLabel(stringResource(R.string.week_chart_title))
                        WeekChart(week = week, modifier = Modifier.fillMaxWidth().height(120.dp))
                        if (demoMode) {
                            DimText(
                                stringResource(
                                    R.string.week_stats_fmt,
                                    DEMO_UTTERANCES,
                                    DEMO_ACTIVE_DAYS,
                                    peakDayLabel(week),
                                ),
                                modifier = Modifier.padding(top = 4.dp),
                            )
                        }
                    }
                }
                if (demoMode) {
                    ClayCard(Modifier.fillMaxWidth()) {
                        Column(Modifier.padding(horizontal = 12.dp, vertical = 8.dp)) {
                            Row(
                                Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                SectionLabel(stringResource(R.string.week_relation))
                                Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
                                    StateTokenChip(token = "KNOWN")
                                    Text("→", fontSize = 11.sp)
                                    StateTokenChip(token = "TRUSTED")
                                }
                            }
                            KeyValueRow(
                                stringResource(R.string.week_best),
                                stringResource(R.string.week_best_val_fmt, bestDayWord(week)),
                            )
                            KeyValueRow(
                                stringResource(R.string.week_watch),
                                stringResource(R.string.week_watch_val_fmt, watchDayWord(week)),
                            )
                        }
                    }
                    DimText(
                        stringResource(
                            R.string.week_summary,
                            DEMO_UTTERANCES,
                            EmotionCatalog.moodWord(500, 700),
                            "TRUSTED",
                        ),
                    )
                }
            }
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.CenterStart) {
                ClayMiniButton(label = stringResource(R.string.week_back), onClick = onBackToToday)
            }
        }
    }
}

/** Valence bars (positive up / negative down), arousal line, day mood words. */
@Composable
private fun WeekChart(week: List<MoodDay>, modifier: Modifier = Modifier) {
    val clay = LocalClayColors.current
    Canvas(modifier = modifier) {
        if (week.isEmpty()) return@Canvas
        val baselineY = size.height * 0.62f
        drawLine(
            Color(0xFFD9D2F2),
            Offset(0f, baselineY),
            Offset(size.width, baselineY),
            1.5.dp.toPx(),
        )
        val slot = size.width / week.size
        val barWidth = slot * 0.5f
        val arousalPoints = arrayOfNulls<Offset>(week.size)
        week.forEachIndexed { index, day ->
            val cx = slot * index + slot / 2f
            val valence = day.valence
            val arousal = day.arousal
            if (valence != null && arousal != null) {
                val fraction = valence.coerceIn(-1000, 1000) / 1000f
                val barHeight = (Math.abs(fraction) * size.height * 0.5f).toFloat().coerceAtLeast(4f)
                val top = if (fraction >= 0) baselineY - barHeight else baselineY
                drawRoundRect(
                    color = if (fraction >= 0) clay.weekPositive else clay.weekNegative,
                    topLeft = Offset(cx - barWidth / 2f, top),
                    size = Size(barWidth, barHeight),
                    cornerRadius = CornerRadius(6.dp.toPx()),
                )
                arousalPoints[index] = Offset(
                    cx,
                    baselineY - (arousal.coerceIn(0, 1000) / 1000f) * size.height * 0.5f,
                )
            }
        }
        for (i in 0 until arousalPoints.size - 1) {
            val start = arousalPoints[i] ?: continue
            val end = arousalPoints[i + 1] ?: continue
            drawLine(
                clay.arousalBlue,
                start,
                end,
                2.dp.toPx(),
                cap = StrokeCap.Round,
            )
        }
        val textPaint = android.graphics.Paint().apply {
            color = android.graphics.Color.parseColor("#6D6786")
            textSize = 8.sp.toPx()
            textAlign = android.graphics.Paint.Align.CENTER
            isAntiAlias = true
            isFakeBoldText = true
        }
        val dayPaint = android.graphics.Paint(textPaint).apply {
            color = android.graphics.Color.parseColor("#8B85A0")
            isFakeBoldText = false
        }
        week.forEachIndexed { index, day ->
            val cx = slot * index + slot / 2f
            val valence = day.valence
            val arousal = day.arousal
            if (valence != null && arousal != null) {
                val fraction = valence.coerceIn(-1000, 1000) / 1000f
                val barHeight =
                    (Math.abs(fraction) * size.height * 0.5f).toFloat().coerceAtLeast(4f)
                val wordY =
                    (if (fraction >= 0) baselineY - barHeight else baselineY + barHeight) -
                        6.dp.toPx()
                drawContext.canvas.nativeCanvas.drawText(
                    EmotionCatalog.moodWord(valence, arousal),
                    cx,
                    wordY,
                    textPaint,
                )
            }
            drawContext.canvas.nativeCanvas.drawText(
                day.dayLabel,
                cx,
                baselineY + 14.dp.toPx(),
                dayPaint,
            )
        }
    }
}

private fun peakDayLabel(week: List<MoodDay>): String =
    week.filter { it.valence != null }.maxByOrNull { it.valence ?: Int.MIN_VALUE }?.dayLabel ?: "—"

private fun bestDayWord(week: List<MoodDay>): String {
    val day = week.filter { it.valence != null && it.arousal != null }
        .maxByOrNull { (it.valence ?: Int.MIN_VALUE) * 1000 + (it.arousal ?: 0) } ?: return "—"
    return EmotionCatalog.moodWord(day.valence ?: 0, day.arousal ?: 0)
}

private fun watchDayWord(week: List<MoodDay>): String {
    val day = week.filter { it.valence != null && it.arousal != null }
        .minByOrNull { it.valence ?: Int.MAX_VALUE } ?: return "—"
    return EmotionCatalog.moodWord(day.valence ?: 0, day.arousal ?: 0)
}

internal const val DEMO_UTTERANCES = 88
internal const val DEMO_ACTIVE_DAYS = 5
internal const val DEMO_TALK = 14
internal const val DEMO_RECOGNIZED = 3
internal const val DEMO_PRESENCE = "5.2"

// Today valence curve demo series (09:00 → now), matching the prototype.
internal val MOOD_CURVE = listOf(0.42f, 0.48f, 0.4f, 0.55f, 0.48f, 0.68f, 0.6f, 0.78f, 0.72f, 0.85f, 0.8f)
