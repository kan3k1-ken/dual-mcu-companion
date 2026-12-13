package dev.companion.console.ui.chat

import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.keyframes
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.AppContainer
import dev.companion.console.R
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.StatusSnapshot
import dev.companion.console.core.model.can
import dev.companion.console.data.AuditTone
import dev.companion.console.data.TextOutcome
import dev.companion.console.ui.components.ClayField
import dev.companion.console.ui.components.StateTokenChip
import dev.companion.console.ui.components.gated
import dev.companion.console.ui.theme.LocalClayColors
import java.util.UUID
import kotlinx.coroutines.launch

private data class ChatMessage(
    val id: String = UUID.randomUUID().toString(),
    val fromUser: Boolean,
    val text: String,
    val sourceTag: String? = null,
    val reason: String? = null,
    val typing: Boolean = false,
)

/** Mobility words the prototype's safety-boundary demo reacts to. */
private val MOBILITY_TRIGGER = Regex("舞|走|动|转")

/**
 * S2 conversation: message list with source tag + verbatim reason tokens,
 * typing indicator, canned mock replies through the gateway, and the input
 * row gated by the chat permission.
 */
@Composable
fun ChatScreen(
    container: AppContainer,
    person: Person,
) {
    val scope = rememberCoroutineScope()
    val canChat = person.can(PermissionKey.CHAT)
    val mobilityReply = stringResource(R.string.chat_mobility_reply)

    val messages = remember { mutableStateListOf<ChatMessage>() }
    var input by remember { mutableStateOf("") }
    var sending by remember { mutableStateOf(false) }
    var status by remember { mutableStateOf<StatusSnapshot?>(null) }

    LaunchedEffect(Unit) {
        when (val result = container.repository.status()) {
            is GatewayResult.Ok -> status = result.value
            else -> Unit
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .imePadding()
            .padding(start = 14.dp, end = 14.dp, top = 8.dp, bottom = 6.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = stringResource(R.string.chat_title),
                fontSize = 18.sp,
                fontWeight = FontWeight.ExtraBold,
            )
            StateTokenChip(token = status?.s3Network)
        }
        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth(),
            reverseLayout = true,
            verticalArrangement = Arrangement.spacedBy(9.dp, alignment = Alignment.Top),
        ) {
            items(
                count = messages.size,
                key = { index -> messages[messages.size - 1 - index].id },
            ) { index ->
                val message = messages[messages.size - 1 - index]
                if (message.typing) TypingBubble() else MessageBubble(message)
            }
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .gated(canChat),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            ClayField(
                value = input,
                onValueChange = { input = it },
                hint = stringResource(R.string.chat_input_hint),
                textStyle = TextStyle(
                    fontWeight = FontWeight.SemiBold,
                    fontSize = 13.sp,
                    color = MaterialTheme.colorScheme.onSurface,
                ),
                modifier = Modifier.weight(1f),
            )
            SendButton(enabled = canChat && !sending && input.isNotBlank()) {
                val text = input.trim()
                if (text.isEmpty() || !canChat || sending) return@SendButton
                input = ""
                messages.add(ChatMessage(fromUser = true, text = text))
                if (MOBILITY_TRIGGER.containsMatchIn(text)) {
                    messages.add(
                        ChatMessage(
                            fromUser = false,
                            text = mobilityReply,
                            reason = "MOBILITY_NOT_INSTALLED",
                        ),
                    )
                    container.auditLog.add("DANCE", "MOBILITY_NOT_INSTALLED", AuditTone.BAD)
                    return@SendButton
                }
                sending = true
                messages.add(ChatMessage(fromUser = false, text = "", typing = true))
                scope.launch {
                    val outcome = container.repository.sendText(text)
                    messages.removeAll { it.typing }
                    when (outcome) {
                        is TextOutcome.Reply -> {
                            messages.add(
                                ChatMessage(
                                    fromUser = false,
                                    text = outcome.text,
                                    sourceTag = outcome.sourceTag,
                                    reason = outcome.reason ?: "COMPLETED",
                                ),
                            )
                            container.auditLog.add("TEXT_REQUEST", outcome.reason ?: "COMPLETED", AuditTone.OK)
                        }
                        is TextOutcome.Failed -> {
                            messages.add(ChatMessage(fromUser = false, text = "", reason = outcome.reason))
                            container.auditLog.add("TEXT_REQUEST", outcome.reason, AuditTone.BAD)
                        }
                        TextOutcome.Pending -> {
                            messages.add(ChatMessage(fromUser = false, text = "", reason = "PENDING"))
                        }
                    }
                    sending = false
                }
            }
        }
    }
}

@Composable
private fun MessageBubble(message: ChatMessage) {
    if (message.fromUser) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
            Box(
                Modifier
                    .widthIn(max = 260.dp)
                    .clip(RoundedCornerShape(20.dp, 20.dp, 7.dp, 20.dp))
                    .background(
                        Brush.linearGradient(
                            LocalClayColors.current.gradientBlue,
                            start = Offset.Zero,
                            end = Offset.Infinite,
                        ),
                    )
                    .padding(horizontal = 13.dp, vertical = 10.dp),
            ) {
                Text(
                    message.text,
                    color = Color.White,
                    fontSize = 12.5.sp,
                    lineHeight = 18.sp,
                    fontWeight = FontWeight.SemiBold,
                )
            }
        }
    } else {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.Start) {
            Column(
                Modifier
                    .widthIn(max = 270.dp)
                    .clip(RoundedCornerShape(20.dp, 20.dp, 20.dp, 7.dp))
                    .background(MaterialTheme.colorScheme.surface)
                    .padding(horizontal = 13.dp, vertical = 10.dp),
            ) {
                if (message.text.isNotEmpty()) {
                    Text(message.text, fontSize = 12.5.sp, lineHeight = 18.sp, fontWeight = FontWeight.SemiBold)
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                    modifier = Modifier.padding(top = 4.dp),
                ) {
                    message.sourceTag?.let { tag ->
                        Text(
                            text = stringResource(R.string.chat_source_fmt, tag),
                            fontSize = 9.5.sp,
                            fontFamily = FontFamily.Monospace,
                            color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.75f),
                        )
                    }
                    message.reason?.let { reason ->
                        StateTokenChip(token = reason)
                    }
                }
            }
        }
    }
}

@Composable
private fun TypingBubble() {
    val transition = rememberInfiniteTransition(label = "typing")
    val phase by transition.animateFloat(
        initialValue = 0f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(keyframes { durationMillis = 1000 }),
        label = "typingPhase",
    )
    Box(
        Modifier
            .clip(RoundedCornerShape(20.dp, 20.dp, 20.dp, 7.dp))
            .background(MaterialTheme.colorScheme.surface)
            .padding(horizontal = 14.dp, vertical = 12.dp),
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            repeat(3) { index ->
                val delayFraction = index * 0.15f
                val local = ((phase - delayFraction) % 1f + 1f) % 1f
                val bounce = if (local < 0.3f) local / 0.3f else 0f
                Box(
                    Modifier
                        .size(6.dp)
                        .offset(y = (-(bounce * 4)).dp)
                        .alpha(if (bounce > 0f) 0.5f else 1f)
                        .background(Color(0xFFB7AEDE), CircleShape),
                )
            }
        }
    }
}

@Composable
private fun SendButton(enabled: Boolean, onClick: () -> Unit) {
    val clay = LocalClayColors.current
    Box(
        modifier = Modifier
            .size(46.dp)
            .alpha(if (enabled) 1f else 0.45f)
            .clip(RoundedCornerShape(22.dp))
            .background(Brush.linearGradient(clay.gradientBlue, start = Offset.Zero, end = Offset.Infinite))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                enabled = enabled,
                onClick = onClick,
            ),
        contentAlignment = Alignment.Center,
    ) {
        Canvas(Modifier.size(18.dp)) {
            val path = Path().apply {
                moveTo(0f, size.height * 0.5f)
                lineTo(size.width, 0f)
                lineTo(size.width * 0.72f, size.height * 0.5f)
                lineTo(size.width, size.height)
                close()
            }
            drawPath(path, Color.White)
        }
    }
}
