package dev.companion.console.ui.components

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.ui.theme.LocalClayColors

/** Extra dismissible-button gradient variants keyed by prototype roles. */
enum class ClayButtonTone { PRIMARY, BLUE, GREEN, RED, SCAN }

/**
 * Claymorphism card: white surface, generous 20dp rounding, soft lavender
 * drop shadow. The whole console is assembled from this card.
 */
@Composable
fun ClayCard(
    modifier: Modifier = Modifier,
    content: @Composable () -> Unit,
) {
    Surface(
        modifier = modifier,
        shape = RoundedCornerShape(20.dp),
        color = MaterialTheme.colorScheme.surface,
        shadowElevation = 6.dp,
        content = content,
    )
}

@Composable
fun ClayButton(
    label: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    tone: ClayButtonTone = ClayButtonTone.PRIMARY,
    enabled: Boolean = true,
    height: Dp = 46.dp,
) {
    Box(
        modifier = modifier
            .heightIn(min = height)
            .clip(RoundedCornerShape(percent = 50))
            .clayGradient(tone)
            .alpha(if (enabled) 1f else 0.45f)
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, enabled = enabled, onClick = onClick)
            .padding(horizontal = 16.dp, vertical = 12.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = label,
            color = Color.White,
            fontWeight = FontWeight.Bold,
            fontSize = 13.sp,
            textAlign = TextAlign.Center,
        )
    }
}

/** Small pill button used inside sheets (复制 / 生成密码 / bio buttons). */
@Composable
fun ClayMiniButton(
    label: String,
    modifier: Modifier = Modifier,
    tone: ClayButtonTone = ClayButtonTone.BLUE,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(percent = 50))
            .clayGradient(tone)
            .alpha(if (enabled) 1f else 0.45f)
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 8.dp),
    ) {
        Text(
            text = label,
            color = Color.White,
            fontWeight = FontWeight.Bold,
            fontSize = 11.sp,
        )
    }
}

/** 42x24 mini toggle matching the prototype switch, animated with a spring. */
@Composable
fun ClayToggle(
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
) {
    val clay = LocalClayColors.current
    val track = animateColorAsState(
        targetValue = if (checked) clay.accentPurple else clay.track,
        animationSpec = spring(),
        label = "toggleTrack",
    )
    val thumbOffset by animateDpAsState(
        targetValue = if (checked) 21.dp else 3.dp,
        animationSpec = spring(dampingRatio = 0.6f, stiffness = 380f),
        label = "toggleThumb",
    )
    Box(
        modifier = modifier
            .width(42.dp)
            .heightIn(min = 24.dp)
            .alpha(if (enabled) 1f else 0.45f)
            .clip(RoundedCornerShape(99.dp))
            .background(track.value)
            .clickable(enabled = enabled) { onCheckedChange(!checked) },
        contentAlignment = Alignment.CenterStart,
    ) {
        Box(
            Modifier
                .padding(start = thumbOffset)
                .size(18.dp)
                .background(Color.White, RoundedCornerShape(99.dp)),
        )
    }
}

/** Segmented control (低/中/高, 永久/定时, admin tabs). */
@Composable
fun ClaySegmented(
    options: List<String>,
    selectedIndex: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .background(clay.track)
            .padding(3.dp),
        horizontalArrangement = Arrangement.spacedBy(3.dp),
    ) {
        options.forEachIndexed { index, option ->
            val selected = index == selectedIndex
            Box(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(11.dp))
                    .background(if (selected) MaterialTheme.colorScheme.surface else Color.Transparent)
                    .clickable { onSelect(index) }
                    .padding(vertical = 8.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    text = option,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    color = if (selected) clay.accentPurple else MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}

/** Clay inset text field (login password, chat input, wizard, alarm rows). */
@Composable
fun ClayField(
    value: String,
    onValueChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    hint: String = "",
    keyboardOptions: KeyboardOptions = KeyboardOptions.Default,
    visualTransformation: VisualTransformation = VisualTransformation.None,
    textStyle: TextStyle = TextStyle(
        fontWeight = FontWeight.SemiBold,
        fontSize = 13.sp,
        letterSpacing = 1.sp,
        fontFamily = FontFamily.Monospace,
        color = MaterialTheme.colorScheme.onSurface,
    ),
) {
    BasicTextField(
        value = value,
        onValueChange = onValueChange,
        singleLine = true,
        keyboardOptions = keyboardOptions,
        visualTransformation = visualTransformation,
        textStyle = textStyle,
        cursorBrush = SolidColor(LocalClayColors.current.accentPurple),
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .background(MaterialTheme.colorScheme.surface)
            .heightIn(min = 42.dp)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        decorationBox = { inner ->
            Box {
                if (value.isEmpty() && hint.isNotEmpty()) {
                    Text(
                        text = hint,
                        style = textStyle.copy(color = MaterialTheme.colorScheme.onSurfaceVariant),
                    )
                }
                inner()
            }
        },
    )
}

/** Small bold gray section label (`.k` in the prototype). */
@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) {
    Text(
        text = text,
        fontSize = 10.sp,
        fontWeight = FontWeight.ExtraBold,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = modifier,
    )
}

/** Monospace value text (`.v` in the prototype). */
@Composable
fun MonoValue(text: String, modifier: Modifier = Modifier, fontSize: Int = 11) {
    Text(
        text = text,
        fontSize = fontSize.sp,
        fontWeight = FontWeight.SemiBold,
        fontFamily = FontFamily.Monospace,
        color = MaterialTheme.colorScheme.onSurface,
        modifier = modifier,
    )
}

/** Muted helper text (`.dim`). */
@Composable
fun DimText(text: String, modifier: Modifier = Modifier, fontSize: Int = 10) {
    Text(
        text = text,
        fontSize = fontSize.sp,
        lineHeight = 15.sp,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = modifier,
    )
}

/** Permission chip in the member list: granted vs struck-through missing. */
@Composable
fun PermChip(label: String, granted: Boolean, modifier: Modifier = Modifier) {
    val clay = LocalClayColors.current
    Surface(
        color = if (granted) clay.chipNeutralBg else clay.chipOffBg,
        contentColor = if (granted) clay.chipNeutralFg else clay.chipOffFg,
        shape = RoundedCornerShape(6.dp),
        modifier = modifier,
    ) {
        Text(
            text = label,
            fontSize = 8.sp,
            fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1,
            softWrap = false,
            modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp),
        )
    }
}

/** Row used across toggle lists (Wi-Fi, permissions, alarms, audit). */
@Composable
fun ToggleRow(
    modifier: Modifier = Modifier,
    content: @Composable androidx.compose.foundation.layout.RowScope.() -> Unit,
) {
    Row(
        modifier = modifier
            .fillMaxWidth()
            .padding(vertical = 7.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
        content = content,
    )
}

/** Lila info chip (non-token, copy-driven) matching the prototype `.tok.lila`. */
@Composable
fun LilaChip(text: String, modifier: Modifier = Modifier) {
    TonedChip(text = text, tone = ChipTone.LILA, modifier = modifier)
}

/** Prototype token tint families: `.tok.ok/bad/info/lila/warn`. */
enum class ChipTone { OK, BAD, INFO, LILA, WARN, NEUTRAL }

@Composable
fun TonedChip(text: String, tone: ChipTone, modifier: Modifier = Modifier) {
    val clay = LocalClayColors.current
    val colors = when (tone) {
        ChipTone.OK -> clay.chipOkBg to clay.chipOkFg
        ChipTone.BAD -> clay.chipBadBg to clay.chipBadFg
        ChipTone.INFO -> clay.chipInfoBg to clay.chipInfoFg
        ChipTone.LILA -> clay.chipLilaBg to clay.chipLilaFg
        ChipTone.WARN -> clay.chipWarnBg to clay.chipWarnFg
        ChipTone.NEUTRAL -> clay.chipNeutralBg to clay.chipNeutralFg
    }
    Surface(
        color = colors.first,
        contentColor = colors.second,
        shape = RoundedCornerShape(99.dp),
        modifier = modifier,
    ) {
        Text(
            text = text,
            fontSize = 9.sp,
            fontWeight = FontWeight.SemiBold,
            modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
        )
    }
}

/** The 4-digit passcode display row with an action button. */
@Composable
fun PasscodeRow(
    passcode: String,
    actionLabel: String,
    onAction: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val clay = LocalClayColors.current
    Surface(
        color = MaterialTheme.colorScheme.surface,
        shape = RoundedCornerShape(12.dp),
        shadowElevation = 2.dp,
        modifier = modifier.fillMaxWidth(),
    ) {
        ToggleRow(modifier = Modifier.padding(horizontal = 12.dp, vertical = 9.dp)) {
            Text(
                text = passcode,
                fontSize = 13.sp,
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace,
                letterSpacing = 2.sp,
                color = clay.accentPurple,
            )
            ClayMiniButton(label = actionLabel, onClick = onAction)
        }
    }
}

/** Horizontal stepper minus/plus button used by the quiet-hours card. */
@Composable
fun StepperButton(
    label: String,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(percent = 50))
            .clayGradient(ClayButtonTone.BLUE)
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 6.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = label, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 12.sp)
    }
}

/** Diagonal clay gradient for buttons and tiles. */
private fun Modifier.clayGradient(tone: ClayButtonTone): Modifier = this.composed {
    val clay = LocalClayColors.current
    val gradient = when (tone) {
        ClayButtonTone.PRIMARY -> clay.gradientPrimary
        ClayButtonTone.BLUE -> clay.gradientBlue
        ClayButtonTone.GREEN -> clay.gradientGreen
        ClayButtonTone.RED -> clay.gradientRed
        ClayButtonTone.SCAN -> clay.gradientScan
    }
    background(Brush.linearGradient(gradient, start = Offset.Zero, end = Offset.Infinite))
}

/** Convenience gate: disabled content renders at 45% alpha (prototype `.gated`). */
fun Modifier.gated(enabled: Boolean): Modifier =
    if (enabled) this else this.alpha(0.45f)
