package dev.companion.console.ui.components

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.keyframes
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.foundation.Canvas
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.unit.dp
import dev.companion.console.ui.theme.LocalClayColors

/**
 * The companion face from the prototype SVG (rounded plate, two blinking
 * rounded-rect eyes, smile arc), drawn with Canvas. Eyes blink together on a
 * 5.2 s cycle like the v13 `.eye` animation.
 */
@Composable
fun FaceCanvas(
    modifier: Modifier = Modifier,
    blink: Boolean = true,
) {
    val clay = LocalClayColors.current
    val transition = rememberInfiniteTransition(label = "faceBlink")
    val blinkScale by transition.animateFloat(
        initialValue = 1f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(
            animation = keyframes {
                durationMillis = 5200
                0f at 0
                1f at 4750
                0.1f at 4900
                1f at 5050
                1f at 5200
            },
        ),
        label = "blinkScale",
    )
    val eyeScale = if (blink) blinkScale else 1f

    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        // Plate keeps the SVG aspect 96x66.
        val plate = Size(w * 0.958f, h * 0.939f)
        drawRoundRect(
            color = clay.faceBg,
            topLeft = Offset(w * 0.021f, h * 0.030f),
            size = plate,
            cornerRadius = CornerRadius(w * 0.208f, w * 0.208f),
        )
        drawRoundRect(
            color = clay.faceStroke,
            topLeft = Offset(w * 0.021f, h * 0.030f),
            size = plate,
            cornerRadius = CornerRadius(w * 0.208f, w * 0.208f),
            style = Stroke(width = 2.5.dp.toPx()),
        )
        val eyeWidth = w * 0.094f
        val eyeHeight = h * 0.258f * eyeScale
        val eyeTop = h * 0.303f + (h * 0.258f - eyeHeight) / 2f
        val eyeRadius = CornerRadius(eyeWidth / 2f, eyeWidth / 2f)
        val ink = clay.faceInk
        scale(scaleX = 1f, scaleY = 1f) {
            drawRoundRect(
                color = ink,
                topLeft = Offset(w * 0.271f, eyeTop),
                size = Size(eyeWidth, eyeHeight.coerceAtLeast(1f)),
                cornerRadius = eyeRadius,
            )
            drawRoundRect(
                color = ink,
                topLeft = Offset(w * 0.635f, eyeTop),
                size = Size(eyeWidth, eyeHeight.coerceAtLeast(1f)),
                cornerRadius = eyeRadius,
            )
        }
        // Smile: quadratic curve like `M38 44 q10 8 20 0`.
        val smile = Path().apply {
            moveTo(w * 0.396f, h * 0.667f)
            quadraticBezierTo(
                w * 0.5f,
                h * 0.788f,
                w * 0.604f,
                h * 0.667f,
            )
        }
        drawPath(
            smile,
            color = ink,
            style = Stroke(width = 3.dp.toPx(), cap = StrokeCap.Round),
        )
    }
}

/** Small material icon-ish glyph drawn for the fingerprint button. */
@Composable
fun FingerprintGlyph(
    modifier: Modifier = Modifier,
    tint: ColorTint = ColorTint.Default,
) {
    val color = when (tint) {
        ColorTint.Default -> MaterialTheme.colorScheme.onSurfaceVariant
        is ColorTint.Fixed -> tint.color
    }
    Canvas(modifier = modifier) {
        val stroke = 1.7.dp.toPx()
        val s = size.minDimension / 24f
        fun arc(cx: Float, cy: Float, radius: Float, start: Float, sweep: Float) {
            drawArc(
                color = color,
                startAngle = start,
                sweepAngle = sweep,
                useCenter = false,
                topLeft = Offset((cx - radius) * s, (cy - radius) * s),
                size = Size(radius * 2 * s, radius * 2 * s),
                style = Stroke(stroke, cap = StrokeCap.Round),
            )
        }
        // Simplified fingerprint whorl built from concentric arcs.
        arc(12f, 12f, 9f, -90f, 360f)
        arc(12f, 13f, 5.6f, -60f, 240f)
        arc(12f, 14f, 2.6f, -30f, 200f)
    }
}

sealed interface ColorTint {
    data object Default : ColorTint
    data class Fixed(val color: androidx.compose.ui.graphics.Color) : ColorTint
}
