package dev.companion.console.ui.media

import android.graphics.BitmapFactory
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import dev.companion.console.AppContainer
import dev.companion.console.R
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.StatusSnapshot
import dev.companion.console.core.model.can
import dev.companion.console.data.AuditTone
import dev.companion.console.ui.components.ChipTone
import dev.companion.console.ui.components.ClayButton
import dev.companion.console.ui.components.ClayButtonTone
import dev.companion.console.ui.components.ClayCard
import dev.companion.console.ui.components.DimText
import dev.companion.console.ui.components.SectionLabel
import dev.companion.console.ui.components.StateTokenChip
import dev.companion.console.ui.components.TonedChip
import dev.companion.console.ui.components.gated
import dev.companion.console.ui.theme.LocalClayColors
import java.util.Locale
import kotlinx.coroutines.Job
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private enum class PhotoState {
    IDLE,
    PENDING,
    READY,
}

/**
 * On-demand S3 photos. Demo mode also offers a simulated live view and album.
 */
@Composable
fun MediaScreen(
    container: AppContainer,
    person: Person,
) {
    val canPhoto = person.can(PermissionKey.PHOTO)
    val canVideo = canPhoto && person.role == MemberRole.ADMIN
    val demoMode = container.demoMode
    val scope = rememberCoroutineScope()
    val context = androidx.compose.ui.platform.LocalContext.current

    var status by remember { mutableStateOf<StatusSnapshot?>(null) }
    var liveRunning by remember { mutableStateOf(false) }
    var frameCount by remember { mutableIntStateOf(0) }
    var seconds by remember { mutableIntStateOf(0) }
    var mediaStateText by remember { mutableStateOf<String?>(null) }
    var photoState by remember { mutableStateOf(PhotoState.IDLE) }
    var photoToken by remember { mutableStateOf<String?>(null) }
    var photoBitmap by remember { mutableStateOf<android.graphics.Bitmap?>(null) }
    var liveBitmap by remember { mutableStateOf<android.graphics.Bitmap?>(null) }
    var liveJob by remember { mutableStateOf<Job?>(null) }
    val albumTiles = remember { listOf(0, 1, 2, 3, 4, 5) }

    LaunchedEffect(Unit) {
        when (val result = container.repository.status()) {
            is GatewayResult.Ok -> status = result.value
            else -> Unit
        }
    }

    // Session timer while the live view is running.
    LaunchedEffect(liveRunning) {
        while (liveRunning) {
            delay(1000)
            seconds++
        }
    }

    fun stopLive() {
        liveJob?.cancel()
        liveJob = null
        liveRunning = false
        mediaStateText = context.getString(
            if (demoMode) R.string.media_stopped_demo else R.string.media_received_fmt,
            frameCount,
        )
    }

    fun startLive() {
        if (!canVideo || liveRunning) return
        frameCount = 0
        seconds = 0
        mediaStateText = null
        liveRunning = true
        photoBitmap = null
        liveBitmap = null
        photoToken = null
        if (demoMode) {
            // Simulated counter only: the mock produces no media.
            liveJob = scope.launch {
                while (true) {
                    delay(200)
                    frameCount++
                }
            }
        } else {
            liveJob = scope.launch {
                val result = container.repository.streamLiveClip(
                    fps = 2,
                    frames = 0,
                    onFrame = { jpeg ->
                        BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size)?.let { liveBitmap = it }
                        frameCount++
                    },
                )
                liveRunning = false
                liveJob = null
                when (result) {
                    is GatewayResult.Ok -> mediaStateText =
                        context.getString(R.string.media_received_fmt, result.value)
                    is GatewayResult.Rejected -> mediaStateText = result.reason
                    is GatewayResult.Offline -> mediaStateText = "OFFLINE"
                    is GatewayResult.Malformed -> mediaStateText = "MALFORMED_RESPONSE"
                }
            }
        }
    }

    val lifecycle = LocalLifecycleOwner.current.lifecycle
    DisposableEffect(lifecycle, person.id) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_STOP) stopLive()
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer)
            liveJob?.cancel()
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(start = 14.dp, end = 14.dp, top = 8.dp, bottom = 6.dp),
        verticalArrangement = Arrangement.spacedBy(7.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = stringResource(R.string.media_title),
                fontSize = 18.sp,
                fontWeight = FontWeight.ExtraBold,
                modifier = Modifier.weight(1f),
            )
            if (liveRunning) {
                LiveChip()
            } else {
                TonedChip(text = stringResource(R.string.media_idle), tone = ChipTone.NEUTRAL)
            }
        }

        ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(11.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (demoMode) SectionLabel(stringResource(R.string.media_live_section_demo))
                // Viewfinder: dark placeholder; shows the demo counter overlay
                // while running, or the captured single frame when available.
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .aspectRatio(4f / 3f)
                        .clip(RoundedCornerShape(20.dp))
                        .background(LocalClayColors.current.viewfinderBg),
                ) {
                    (if (liveRunning) liveBitmap else photoBitmap ?: liveBitmap)?.let { bitmap ->
                        Image(
                            bitmap = bitmap.asImageBitmap(),
                            contentDescription = null,
                            modifier = Modifier.fillMaxSize(),
                        )
                    }
                    if (liveRunning) {
                        Row(
                            modifier = Modifier
                                .padding(8.dp)
                                .clip(RoundedCornerShape(99.dp))
                                .background(Color(0x73000000))
                                .padding(horizontal = 10.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Box(
                                Modifier
                                    .size(8.dp)
                                    .background(Color(0xFFFF5D5D), CircleShape),
                            )
                            Text(
                                text = stringResource(
                                    R.string.media_live_stats_fmt,
                                    formatSeconds(seconds),
                                    frameCount,
                                    if (demoMode) 5 else 2,
                                ),
                                color = Color.White,
                                fontSize = 9.sp,
                                fontFamily = FontFamily.Monospace,
                            )
                        }
                    }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (demoMode) ClayButton(
                        label = stringResource(if (liveRunning) R.string.media_stop else R.string.media_start),
                        tone = if (liveRunning) ClayButtonTone.RED else ClayButtonTone.PRIMARY,
                        enabled = canVideo,
                        modifier = Modifier.weight(1f),
                        onClick = {
                            if (liveRunning) stopLive() else startLive()
                        },
                    )
                    ClayButton(
                        label = stringResource(R.string.media_photo),
                        tone = ClayButtonTone.BLUE,
                        enabled = canPhoto && !liveRunning && photoState != PhotoState.PENDING,
                        modifier = Modifier.weight(1f),
                        onClick = {
                            photoBitmap = null
                            photoState = PhotoState.PENDING
                            scope.launch {
                                if (demoMode) {
                                    // Demo placeholder: never claims a real capture.
                                    delay(900)
                                    photoState = PhotoState.READY
                                    photoToken = "PHOTO_READY"
                                    container.auditLog.add("PHOTO_REQUEST", "ACCEPTED", AuditTone.OK)
                                } else {
                                    when (val result = container.repository.requestPhoto()) {
                                        is GatewayResult.Ok -> {
                                            photoBitmap = withContext(Dispatchers.IO) {
                                                BitmapFactory.decodeByteArray(result.value, 0, result.value.size)
                                            }
                                            if (photoBitmap == null) {
                                                photoState = PhotoState.IDLE
                                                photoToken = "MALFORMED_RESPONSE"
                                            } else {
                                                photoState = PhotoState.READY
                                                photoToken = "PHOTO_READY"
                                                container.auditLog.add("PHOTO_REQUEST", "ACCEPTED", AuditTone.OK)
                                            }
                                        }
                                        is GatewayResult.Rejected -> {
                                            photoState = PhotoState.IDLE
                                            photoToken = result.reason
                                        }
                                        is GatewayResult.Offline -> {
                                            photoState = PhotoState.IDLE
                                            photoToken = "OFFLINE"
                                        }
                                        is GatewayResult.Malformed -> {
                                            photoState = PhotoState.IDLE
                                            photoToken = "MALFORMED_RESPONSE"
                                        }
                                    }
                                }
                            }
                        },
                    )
                }
                Row(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    when {
                        photoState == PhotoState.PENDING ->
                            StateTokenChip(token = stringResource(R.string.media_photo_pending))
                        photoToken != null ->
                            StateTokenChip(token = photoToken)
                        mediaStateText != null ->
                            TonedChip(text = mediaStateText.orEmpty(), tone = ChipTone.INFO)
                        else ->
                            StateTokenChip(
                                token = stringResource(
                                    R.string.media_camera_gate,
                                    status?.camera ?: "UNKNOWN",
                                ),
                            )
                    }
                }
                StateTokenChip(token = stringResource(R.string.media_firmware_note))
            }
        }

        if (demoMode) ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(11.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    SectionLabel(stringResource(R.string.media_album_saved))
                    TonedChip(
                        text = stringResource(R.string.media_album_count_fmt, 12, 20),
                        tone = ChipTone.LILA,
                    )
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    albumTiles.forEach { tile ->
                        Box(
                            Modifier
                                .weight(1f)
                                .aspectRatio(1f)
                                .clip(RoundedCornerShape(14.dp))
                                .background(
                                    Brush.linearGradient(
                                        albumGradient(tile),
                                        start = androidx.compose.ui.geometry.Offset.Zero,
                                        end = androidx.compose.ui.geometry.Offset.Infinite,
                                    ),
                                ),
                        )
                    }
                }
                DimText(stringResource(R.string.media_demo_note))
            }
        }
    }
}

/** Album tile pastel gradients (v13 `.album .ph`). */
private fun albumGradient(tile: Int): List<Color> = when (tile % 3) {
    0 -> listOf(Color(0xFFD7E6FF), Color(0xFFEAD9FF), Color(0xFFFFE3D6))
    1 -> listOf(Color(0xFFFFE3D6), Color(0xFFD7E6FF))
    else -> listOf(Color(0xFFE8FFE0), Color(0xFFD7E6FF))
}

@Composable
private fun LiveChip() {
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(99.dp))
            .background(LocalClayColors.current.chipBadBg)
            .padding(horizontal = 8.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Box(
            Modifier
                .size(8.dp)
                .background(Color(0xFFFF5D5D), CircleShape),
        )
        Text(
            text = stringResource(R.string.media_live),
            fontSize = 9.sp,
            fontWeight = FontWeight.SemiBold,
            fontFamily = FontFamily.Monospace,
            color = LocalClayColors.current.chipBadFg,
        )
    }
}

private fun formatSeconds(total: Int): String =
    String.format(
        Locale.US,
        "%02d:%02d",
        total / 60,
        total % 60,
    )
