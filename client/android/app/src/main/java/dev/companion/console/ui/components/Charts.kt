package dev.companion.console.ui.components

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.ui.theme.LocalClayColors
import kotlin.math.cos
import kotlin.math.sin

/**
 * Semicircular gauge with an animated needle (v13 `.arc` + `.needle`):
 * the value fraction sweeps the needle from -84deg to +84deg around the
 * baseline center, mirroring the prototype SVG geometry.
 */
@Composable
fun GaugeArc(
    fraction: Float,
    color: Color,
    modifier: Modifier = Modifier,
    stroke: Dp = 8.dp,
    needleColor: Color = MaterialTheme.colorScheme.onSurface,
) {
    val clamped = fraction.coerceIn(0f, 1f)
    val animated by animateFloatAsState(
        targetValue = clamped,
        animationSpec = spring(dampingRatio = 0.7f, stiffness = 90f),
        label = "gaugeFraction",
    )
    val clay = LocalClayColors.current
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        val radius = minOf(w / 2f - stroke.toPx() / 2f, h - stroke.toPx() / 2f)
        val center = Offset(w / 2f, h)
        val arcTopLeft = Offset(center.x - radius, center.y - radius)
        val arcSize = Size(radius * 2f, radius * 2f)
        drawArc(
            color = clay.track,
            startAngle = 180f,
            sweepAngle = 180f,
            useCenter = false,
            topLeft = arcTopLeft,
            size = arcSize,
            style = Stroke(width = stroke.toPx(), cap = StrokeCap.Round),
        )
        drawArc(
            color = color,
            startAngle = 180f,
            sweepAngle = 180f * animated,
            useCenter = false,
            topLeft = arcTopLeft,
            size = arcSize,
            style = Stroke(width = stroke.toPx(), cap = StrokeCap.Round),
        )
        rotate(degrees = -84f + animated * 168f, pivot = center) {
            drawLine(
                color = needleColor,
                start = center,
                end = Offset(center.x, center.y - radius * 0.82f),
                strokeWidth = 3.dp.toPx(),
                cap = StrokeCap.Round,
            )
        }
        drawCircle(color = needleColor, radius = 4.dp.toPx(), center = center)
    }
}

/** Thin polyline sparkline for trends; values are 0..1 (1 = top). */
@Composable
fun Sparkline(
    values: List<Float>,
    modifier: Modifier = Modifier,
    color: Color = LocalClayColors.current.sparkBlue,
) {
    Canvas(modifier = modifier) {
        if (values.size < 2) return@Canvas
        val stepX = size.width / (values.size - 1)
        val path = Path()
        values.forEachIndexed { index, value ->
            val y = (1f - value.coerceIn(0f, 1f)) * size.height
            val x = index * stepX
            if (index == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        drawPath(
            path = path,
            color = color,
            style = Stroke(width = 2.2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round),
        )
    }
}

/** 10-segment battery display (v13 `.batseg`), filled left to right. */
@Composable
fun BatterySegments(
    percent: Int,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    val filled = (percent / 10).coerceIn(0, 10)
    Row(
        modifier = modifier.height(22.dp),
        horizontalArrangement = Arrangement.spacedBy(2.5.dp),
        verticalAlignment = Alignment.Bottom,
    ) {
        repeat(10) { index ->
            val on = index < filled
            Box(
                Modifier
                    .width(8.dp)
                    .fillMaxSize()
                    .clip(RoundedCornerShape(3.dp))
                    .background(
                        if (on) {
                            Brush.verticalGradient(listOf(clay.batteryGreenSoft, clay.batteryGreen))
                        } else {
                            Brush.verticalGradient(listOf(clay.track, clay.track))
                        },
                    ),
            )
        }
    }
}

/**
 * ToF proximity bar: red/yellow/green zones with the dot at mm/1000 from the
 * left (near zone on the left, matching the 近/中/远 scale labels).
 */
@Composable
fun TofBar(
    millimeters: Int,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    BoxWithConstraints(modifier = modifier.height(14.dp)) {
        val fraction = (millimeters / 1000f).coerceIn(0f, 1f)
        Box(
            Modifier
                .fillMaxSize()
                .clip(RoundedCornerShape(99.dp))
                .background(clay.track),
        )
        Row(Modifier.fillMaxSize()) {
            Box(
                Modifier
                    .weight(1f)
                    .fillMaxSize()
                    .background(clay.tofRed),
            )
            Box(
                Modifier
                    .weight(1f)
                    .fillMaxSize()
                    .background(clay.tofYellow),
            )
            Box(
                Modifier
                    .weight(1f)
                    .fillMaxSize()
                    .background(clay.tofGreen),
            )
        }
        val dotSize = 18.dp
        val maxOffset = maxWidth - dotSize
        Box(
            Modifier
                .align(Alignment.CenterStart)
                .offset(x = maxOffset * fraction)
                .size(dotSize)
                .background(
                    Brush.linearGradient(
                        listOf(Color(0xFFFF9D8F), clay.tofDotRed),
                        start = Offset.Zero,
                        end = Offset.Infinite,
                    ),
                    CircleShape,
                ),
        )
    }
}

/**
 * Bubble level (v13 `.lvl`): crosshair plate with the ball displaced by the
 * X/Y tilt in degrees.
 */
@Composable
fun BubbleLevel(
    tiltX: Float,
    tiltY: Float,
    modifier: Modifier = Modifier,
    sizeDp: Dp = 58.dp,
) {
    val clay = LocalClayColors.current
    Box(
        modifier = modifier
            .size(sizeDp)
            .clip(CircleShape)
            .background(MaterialTheme.colorScheme.surfaceVariant),
        contentAlignment = Alignment.Center,
    ) {
        Canvas(Modifier.fillMaxSize()) {
            drawLine(
                clay.levelCross,
                Offset(size.width / 2f, size.height * 0.12f),
                Offset(size.width / 2f, size.height * 0.88f),
                1.5.dp.toPx(),
            )
            drawLine(
                clay.levelCross,
                Offset(size.width * 0.12f, size.height / 2f),
                Offset(size.width * 0.88f, size.height / 2f),
                1.5.dp.toPx(),
            )
        }
        val ballOffsetX = tiltX.coerceIn(-6f, 6f).dp
        val ballOffsetY = tiltY.coerceIn(-6f, 6f).dp
        Box(
            Modifier
                .offset(x = ballOffsetX, y = ballOffsetY)
                .size(18.dp)
                .background(
                    Brush.radialGradient(listOf(Color(0xFFB7E8CD), clay.levelBall)),
                    CircleShape,
                ),
        )
    }
}

/**
 * Z yaw compass (v14 `sheet-mpu`): dial with cardinal ticks and the purple
 * needle rotated clockwise by the yaw angle.
 */
@Composable
fun CompassDial(
    yawDegrees: Float,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    val dialSurface = MaterialTheme.colorScheme.surfaceVariant
    val dialOutline = MaterialTheme.colorScheme.outlineVariant
    val animatedYaw by animateFloatAsState(
        targetValue = yawDegrees.coerceIn(0f, 360f),
        animationSpec = spring(dampingRatio = 0.7f, stiffness = 90f),
        label = "yaw",
    )
    Canvas(modifier = modifier.size(140.dp)) {
        val center = Offset(size.width / 2f, size.height / 2f)
        val outerRadius = size.minDimension / 2f - 12.dp.toPx()
        drawCircle(
            color = dialSurface,
            radius = outerRadius,
            center = center,
        )
        drawCircle(
            color = dialOutline,
            radius = outerRadius,
            center = center,
            style = Stroke(width = 2.5.dp.toPx()),
        )
        drawCircle(
            color = clay.track,
            radius = outerRadius * 0.8f,
            center = center,
            style = Stroke(width = 1.5.dp.toPx()),
        )
        for (i in 0 until 4) {
            val angle = Math.toRadians((i * 90).toDouble())
            val outer = Offset(
                center.x + (outerRadius * sin(angle)).toFloat(),
                center.y - (outerRadius * cos(angle)).toFloat(),
            )
            val inner = Offset(
                center.x + (outerRadius * 0.88f * sin(angle)).toFloat(),
                center.y - (outerRadius * 0.88f * cos(angle)).toFloat(),
            )
            drawLine(Color(0xFFCFC8EA), outer, inner, 1.5.dp.toPx())
        }
        rotate(degrees = animatedYaw, pivot = center) {
            drawPath(
                Path().apply {
                    moveTo(center.x, center.y - outerRadius * 0.68f)
                    lineTo(center.x + 6.dp.toPx(), center.y + 4.dp.toPx())
                    lineTo(center.x, center.y - 4.dp.toPx())
                    lineTo(center.x - 6.dp.toPx(), center.y + 4.dp.toPx())
                    close()
                },
                color = clay.compassPurple,
            )
            drawLine(
                clay.accentPurple,
                Offset(center.x, center.y + 4.dp.toPx()),
                Offset(center.x, center.y + outerRadius * 0.34f),
                2.5.dp.toPx(),
                cap = StrokeCap.Round,
            )
        }
        drawCircle(clay.compassPurple, radius = 5.dp.toPx(), center = center)
    }
}

/** Overlay labels 0/90/180/270 positioned around [CompassDial]. */
@Composable
fun CompassLabels(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxSize()) {
        CompassLabel("0°", Modifier.align(Alignment.TopCenter))
        CompassLabel("90°", Modifier.align(Alignment.CenterEnd))
        CompassLabel("180°", Modifier.align(Alignment.BottomCenter))
        CompassLabel("270°", Modifier.align(Alignment.CenterStart))
    }
}

@Composable
private fun CompassLabel(text: String, modifier: Modifier = Modifier) {
    Text(
        text = text,
        fontSize = 8.sp,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = modifier.padding(2.dp),
    )
}
