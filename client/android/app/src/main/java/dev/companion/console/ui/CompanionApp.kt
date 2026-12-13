package dev.companion.console.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import dev.companion.console.AppContainer
import dev.companion.console.R
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.can
import dev.companion.console.data.ConnectionState
import dev.companion.console.ui.admin.AdminScreen
import dev.companion.console.ui.chat.ChatScreen
import dev.companion.console.ui.components.ScanOverlay
import dev.companion.console.ui.components.StopOverlay
import dev.companion.console.ui.components.gated
import dev.companion.console.ui.home.HomeScreen
import dev.companion.console.ui.home.HomeTab
import dev.companion.console.ui.login.LoginScreen
import dev.companion.console.ui.media.MediaScreen
import dev.companion.console.ui.theme.LocalClayColors

/**
 * The live console opens status, photo and account screens after PIN login.
 * Demo mode also shows chat and the scan simulation.
 */
@Composable
fun CompanionApp(container: AppContainer) {
    val sessionState by container.repository.sessionState.collectAsStateWithLifecycle()

    when (val state = sessionState) {
        is ConnectionState.Disconnected -> LoginScreen(container = container)
        is ConnectionState.Connected -> ConsoleShell(
            container = container,
            person = state.person,
        )
    }
}

@Composable
private fun ConsoleShell(container: AppContainer, person: Person) {
    var selectedTab by rememberSaveable { mutableIntStateOf(TAB_HOME) }
    val activeTab = if (selectedTab == TAB_CHAT && !container.demoMode) TAB_HOME else selectedTab
    var scanVisible by remember { mutableStateOf(false) }
    var stopVisible by remember { mutableStateOf(false) }
    val stopState by container.stopController.state.collectAsStateWithLifecycle()
    val clay = LocalClayColors.current

    Box(
        Modifier
            .fillMaxSize()
            .background(
                Brush.verticalGradient(
                    colors = clay.gradientScreen,
                ),
            ),
    ) {
        Scaffold(
            containerColor = Color.Transparent,
            contentWindowInsets = WindowInsets.safeDrawing,
            bottomBar = {
                ConsoleNavBar(
                    selectedTab = activeTab,
                    demoMode = container.demoMode,
                    scanGated = !person.can(PermissionKey.SCAN),
                    onSelect = { selectedTab = it },
                    onScan = { scanVisible = true },
                )
            },
        ) { innerPadding ->
            Box(
                Modifier
                    .padding(innerPadding)
                    .fillMaxSize(),
            ) {
                when (activeTab) {
                    TAB_HOME -> HomeScreen(
                        container = container,
                        person = person,
                        onStop = {
                            container.stopController.stop()
                            container.auditLog.add("STOP", "SENT", dev.companion.console.data.AuditTone.INFO)
                            stopVisible = true
                        },
                        onNavigate = { tab ->
                            selectedTab = when (tab) {
                                HomeTab.HOME -> TAB_HOME
                                HomeTab.CHAT -> TAB_CHAT
                                HomeTab.MEDIA -> TAB_MEDIA
                                HomeTab.ADMIN -> TAB_ADMIN
                            }
                        },
                    )
                    TAB_CHAT -> ChatScreen(container = container, person = person)
                    TAB_MEDIA -> MediaScreen(container = container, person = person)
                    else -> AdminScreen(
                        container = container,
                        person = person,
                        onScan = { scanVisible = true },
                    )
                }
            }
        }

        if (container.demoMode && scanVisible) {
            ScanOverlay(
                hasScanPermission = person.can(PermissionKey.SCAN),
                personName = person.name,
                onClose = { scanVisible = false },
            )
        }
        if (stopVisible) {
            StopOverlay(
                state = stopState,
                onClose = { stopVisible = false },
            )
        }
    }
}

@Composable
private fun ConsoleNavBar(
    selectedTab: Int,
    demoMode: Boolean,
    scanGated: Boolean,
    onSelect: (Int) -> Unit,
    onScan: () -> Unit,
) {
    Surface(
        color = MaterialTheme.colorScheme.surface.copy(alpha = 0.94f),
        shape = RoundedCornerShape(topStart = 22.dp, topEnd = 22.dp),
        shadowElevation = 10.dp,
        modifier = Modifier.fillMaxWidth(),
    ) {
        Row(
            modifier = Modifier
                .navigationBarsPadding()
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.SpaceAround,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            NavItem(
                label = stringResource(R.string.nav_home),
                selected = selectedTab == TAB_HOME,
                onClick = { onSelect(TAB_HOME) },
            )
            if (demoMode) {
                NavItem(
                    label = stringResource(R.string.nav_chat),
                    selected = selectedTab == TAB_CHAT,
                    onClick = { onSelect(TAB_CHAT) },
                )
                ScanNavButton(scanGated = scanGated, onScan = onScan)
            }
            NavItem(
                label = stringResource(R.string.nav_media),
                selected = selectedTab == TAB_MEDIA,
                onClick = { onSelect(TAB_MEDIA) },
            )
            NavItem(
                label = stringResource(R.string.nav_admin),
                selected = selectedTab == TAB_ADMIN,
                onClick = { onSelect(TAB_ADMIN) },
            )
        }
    }
}

@Composable
private fun RowScope.NavItem(label: String, selected: Boolean, onClick: () -> Unit) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = Modifier
            .clip(RoundedCornerShape(12.dp))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClick,
            )
            .padding(horizontal = 8.dp, vertical = 4.dp),
    ) {
        Text(
            text = label,
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            color = if (selected) {
                LocalClayColors.current.accentPurple
            } else {
                MaterialTheme.colorScheme.onSurfaceVariant
            },
        )
    }
}

/** The center scan button of the navbar (56x44, blue gradient, QR glyph). */
@Composable
private fun ScanNavButton(scanGated: Boolean, onScan: () -> Unit) {
    Box(
        modifier = Modifier
            .size(width = 56.dp, height = 44.dp)
            .clip(RoundedCornerShape(20.dp))
            .background(
                Brush.linearGradient(
                    LocalClayColors.current.gradientScan,
                    start = Offset.Zero,
                    end = Offset.Infinite,
                ),
            )
            .alpha(if (scanGated) 0.45f else 1f)
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onScan,
            ),
        contentAlignment = Alignment.Center,
    ) {
        QrGlyph(Modifier.size(22.dp))
    }
}

/** QR corner brackets + scan line, mirroring the prototype nav icon. */
@Composable
private fun QrGlyph(modifier: Modifier = Modifier) {
    val color = Color.White
    Canvas(modifier = modifier) {
        val inset = size.minDimension * 0.08f
        val len = size.minDimension * 0.3f
        val stroke = 2.dp.toPx()
        // Four corner brackets.
        drawLine(color, Offset(inset, inset), Offset(inset + len, inset), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(inset, inset), Offset(inset, inset + len), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(size.width - inset, inset), Offset(size.width - inset - len, inset), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(size.width - inset, inset), Offset(size.width - inset, inset + len), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(inset, size.height - inset), Offset(inset + len, size.height - inset), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(inset, size.height - inset), Offset(inset, size.height - inset - len), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(size.width - inset, size.height - inset), Offset(size.width - inset - len, size.height - inset), stroke, cap = StrokeCap.Round)
        drawLine(color, Offset(size.width - inset, size.height - inset), Offset(size.width - inset, size.height - inset - len), stroke, cap = StrokeCap.Round)
        // Center scan line.
        drawLine(
            color,
            Offset(inset + len * 0.4f, size.height / 2f),
            Offset(size.width - inset - len * 0.4f, size.height / 2f),
            stroke,
            cap = StrokeCap.Round,
        )
    }
}

private const val TAB_HOME = 0
private const val TAB_CHAT = 1
private const val TAB_MEDIA = 2
private const val TAB_ADMIN = 3
