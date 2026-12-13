package dev.companion.console.ui.admin

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.companion.console.AppContainer
import dev.companion.console.R
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.model.AlarmItem
import dev.companion.console.core.model.BioKind
import dev.companion.console.core.model.MemberDraft
import dev.companion.console.core.model.MemberRole
import dev.companion.console.core.model.MemberValidity
import dev.companion.console.core.model.PermissionKey
import dev.companion.console.core.model.Person
import dev.companion.console.core.model.can
import dev.companion.console.data.AuditTone
import dev.companion.console.ui.components.ChipTone
import dev.companion.console.ui.components.ClayButton
import dev.companion.console.ui.components.ClayButtonTone
import dev.companion.console.ui.components.ClayCard
import dev.companion.console.ui.components.ClayField
import dev.companion.console.ui.components.ClayMiniButton
import dev.companion.console.ui.components.ClaySegmented
import dev.companion.console.ui.components.ClayToggle
import dev.companion.console.ui.components.DimText
import dev.companion.console.ui.components.LilaChip
import dev.companion.console.ui.components.MonoValue
import dev.companion.console.ui.components.PasscodeRow
import dev.companion.console.ui.components.PermChip
import dev.companion.console.ui.components.SectionLabel
import dev.companion.console.ui.components.SheetColumn
import dev.companion.console.ui.components.SheetHeader
import dev.companion.console.ui.components.StateTokenChip
import dev.companion.console.ui.components.StepperButton
import dev.companion.console.ui.components.ToggleRow
import dev.companion.console.ui.components.TonedChip
import dev.companion.console.ui.components.gated
import dev.companion.console.ui.theme.LocalClayColors
import java.time.Instant
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.UUID
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

private enum class AdminTab { MEMBERS, SETTINGS }

private enum class BioEnrollState { IDLE, CAPTURING, DONE }

/** Permission rows in the fixed order used by member sheets and the wizard. */
private val PERM_ROWS = listOf(
    PermissionKey.CHAT to R.string.perm_full_chat,
    PermissionKey.PHOTO to R.string.perm_full_photo,
    PermissionKey.VOICE to R.string.perm_full_voice,
    PermissionKey.MOTION to R.string.perm_full_motion,
    PermissionKey.NETWORK to R.string.perm_full_network,
    PermissionKey.SCAN to R.string.perm_full_scan,
    PermissionKey.POLICY to R.string.perm_full_policy,
    PermissionKey.ALARM to R.string.perm_full_alarm,
)

private fun permShortLabel(key: PermissionKey): Int = when (key) {
    PermissionKey.CHAT -> R.string.perm_chat
    PermissionKey.PHOTO -> R.string.perm_photo
    PermissionKey.VOICE -> R.string.perm_voice
    PermissionKey.MOTION -> R.string.perm_motion
    PermissionKey.NETWORK -> R.string.perm_network
    PermissionKey.SCAN -> R.string.perm_scan
    PermissionKey.POLICY -> R.string.perm_policy
    PermissionKey.ALARM -> R.string.perm_alarm
}

private fun bioName(kind: BioKind): Int = when (kind) {
    BioKind.FACE -> R.string.bio_face
    BioKind.VOICE -> R.string.bio_voice_name
    BioKind.FINGERPRINT -> R.string.bio_fingerprint
}

private fun formatMinutes(minutes: Int): String =
    String.format(Locale.US, "%02d:%02d", (minutes / 60) % 24, minutes % 60)

/**
 * S4 admin: administrators get the 人员与权限 / 设置·审计 tabs; authorized
 * members see only 设置·审计. Member management, the add-member wizard, bio
 * enrollment, the scan entry, alarms, behavior policy, quiet hours, the live
 * audit stream and 退出账号 all live here.
 */
@Composable
fun AdminScreen(
    container: AppContainer,
    person: Person,
    onScan: () -> Unit,
) {
    val isAdmin = person.role == MemberRole.ADMIN
    val showMembers = isAdmin
    var tab by rememberSaveable { mutableStateOf(if (showMembers) AdminTab.MEMBERS else AdminTab.SETTINGS) }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = 14.dp, end = 14.dp, top = 8.dp, bottom = 6.dp),
        verticalArrangement = Arrangement.spacedBy(7.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = stringResource(R.string.admin_title),
                fontSize = 18.sp,
                fontWeight = FontWeight.ExtraBold,
            )
            if (isAdmin) {
                TonedChip(text = stringResource(R.string.admin_chip_admin), tone = ChipTone.OK)
            } else {
                LilaChip(stringResource(R.string.admin_chip_member))
            }
        }
        if (showMembers) {
            ClaySegmented(
                options = listOf(
                    stringResource(R.string.tab_members),
                    stringResource(R.string.tab_settings),
                ),
                selectedIndex = if (tab == AdminTab.MEMBERS) 0 else 1,
                onSelect = { index -> tab = if (index == 0) AdminTab.MEMBERS else AdminTab.SETTINGS },
            )
        }
        when (if (showMembers) tab else AdminTab.SETTINGS) {
            AdminTab.MEMBERS -> MembersTab(container = container)
            AdminTab.SETTINGS -> SettingsTab(
                container = container,
                person = person,
                onScan = onScan,
                canScan = person.can(PermissionKey.SCAN),
                canPolicy = person.can(PermissionKey.POLICY),
                canAlarm = person.can(PermissionKey.ALARM),
            )
        }
    }
}

@Composable
private fun MembersTab(container: AppContainer) {
    val scope = rememberCoroutineScope()
    val context = LocalContext.current
    var members by remember { mutableStateOf<List<Person>>(emptyList()) }
    var memberStatus by remember { mutableStateOf<String?>(null) }
    var detailMember by remember { mutableStateOf<Person?>(null) }
    var wizardVisible by remember { mutableStateOf(false) }

    fun tokenOf(result: GatewayResult<*>): String = when (result) {
        is GatewayResult.Ok -> "OK"
        is GatewayResult.Rejected -> result.reason
        is GatewayResult.Offline -> "OFFLINE"
        is GatewayResult.Malformed -> "MALFORMED_RESPONSE"
    }

    fun refresh() {
        scope.launch {
            when (val result = container.repository.members()) {
                is GatewayResult.Ok -> {
                    members = result.value
                    memberStatus = null
                }
                else -> memberStatus = tokenOf(result)
            }
        }
    }
    LaunchedEffect(Unit) { refresh() }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(7.dp),
    ) {
        memberStatus?.let { token -> StateTokenChip(token = token) }
        members.forEach { member ->
            MemberRow(member = member, onClick = { detailMember = member })
        }
        ClayButton(
            label = stringResource(R.string.member_add),
            onClick = { wizardVisible = true },
            modifier = Modifier.fillMaxWidth(),
        )
        ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                SectionLabel(stringResource(R.string.member_model_title))
                DimText(stringResource(R.string.member_model_body), fontSize = 11)
            }
        }
    }

    detailMember?.let { member ->
        MemberDetailSheet(
            member = member,
            onDismiss = { detailMember = null },
            onSave = { updated ->
                scope.launch {
                    val result = container.repository.updateMember(updated)
                    if (result is GatewayResult.Ok) {
                        memberStatus = null
                        refresh()
                        detailMember = result.value
                    } else {
                        memberStatus = tokenOf(result)
                    }
                }
            },
            onResetPassword = { memberId ->
                scope.launch {
                    when (val result = container.repository.resetMemberPassword(memberId)) {
                        is GatewayResult.Ok -> {
                            memberStatus = null
                            refresh()
                            detailMember = detailMember?.copy(password = result.value)
                        }
                        else -> memberStatus = tokenOf(result)
                    }
                }
            },
            onDelete = { memberId ->
                scope.launch {
                    val result = container.repository.removeMember(memberId)
                    if (result is GatewayResult.Ok) {
                        container.auditLog.add(
                            "MEMBER_DELETE ${member.name}",
                            context.getString(R.string.audit_member_delete_reason),
                            AuditTone.WARN,
                        )
                        memberStatus = null
                        detailMember = null
                        refresh()
                    } else {
                        memberStatus = tokenOf(result)
                    }
                }
            },
        )
    }
    if (wizardVisible) {
        AddMemberWizardSheet(
            onDismiss = { wizardVisible = false },
            onCreate = { draft, onGenerated ->
                scope.launch {
                    when (val result = container.repository.addMember(draft)) {
                        is GatewayResult.Ok -> {
                            container.auditLog.add(
                                "MEMBER_ENROLL ${result.value.name}",
                                if (draft.validity.forever) {
                                    context.getString(R.string.validity_forever)
                                } else {
                                    context.getString(R.string.audit_limited)
                                },
                                AuditTone.OK,
                            )
                            memberStatus = null
                            onGenerated(result.value.password)
                            refresh()
                        }
                        else -> memberStatus = tokenOf(result)
                    }
                }
            },
        )
    }
}

@Composable
@OptIn(ExperimentalLayoutApi::class)
private fun MemberRow(member: Person, onClick: () -> Unit) {
    ClayCard(Modifier.fillMaxWidth()) {
        Row(
            Modifier
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = onClick,
                )
                .padding(10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Box(
                Modifier
                    .size(34.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(LocalClayColors.current.chipInfoBg),
                contentAlignment = Alignment.Center,
            ) {
                PersonGlyph(Modifier.size(16.dp), tint = LocalClayColors.current.chipInfoFg)
            }
            Column(Modifier.weight(1f)) {
                Text(member.name, fontSize = 12.5.sp, fontWeight = FontWeight.ExtraBold)
                DimText(
                    stringResource(
                        R.string.member_type_fmt,
                        stringResource(
                            if (member.validity.forever) R.string.validity_forever else R.string.validity_until_fmt,
                            member.validity.label,
                        ),
                    ) + " · " + stringResource(
                        R.string.member_pass_fmt,
                        member.password.ifBlank { "••••" },
                    ),
                    fontSize = 10,
                )
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                    verticalArrangement = Arrangement.spacedBy(3.dp),
                    modifier = Modifier.padding(top = 3.dp),
                ) {
                    PermissionKey.entries.forEach { key ->
                        PermChip(
                            label = stringResource(permShortLabel(key)),
                            granted = member.can(key),
                        )
                    }
                }
            }
            MonoValue("›", fontSize = 14)
        }
    }
}

@Composable
private fun PersonGlyph(modifier: Modifier = Modifier, tint: Color) {
    Canvas(modifier = modifier) {
        drawCircle(
            color = tint,
            radius = size.minDimension * 0.22f,
            center = Offset(size.width / 2f, size.height * 0.34f),
        )
        drawArc(
            color = tint,
            startAngle = 180f,
            sweepAngle = 180f,
            useCenter = true,
            topLeft = Offset(size.width * 0.12f, size.height * 0.52f),
            size = Size(size.width * 0.76f, size.height * 0.9f),
        )
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun MemberDetailSheet(
    member: Person,
    onDismiss: () -> Unit,
    onSave: (Person) -> Unit,
    onResetPassword: (String) -> Unit,
    onDelete: (String) -> Unit,
) {
    val clipboard = LocalClipboardManager.current
    var perms by remember(member.id, member.password) { mutableStateOf(member.permissions) }
    var copied by remember(member.password) { mutableStateOf(false) }

    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            SheetHeader(member.name) {
                LilaChip(
                    stringResource(
                        R.string.member_type_fmt,
                        stringResource(
                            if (member.validity.forever) R.string.validity_forever else R.string.validity_until_fmt,
                            member.validity.label,
                        ),
                    ),
                )
            }
            SectionLabel(stringResource(R.string.member_pass_section))
            PasscodeRow(
                passcode = member.password.ifBlank { "••••" },
                actionLabel = stringResource(if (copied) R.string.copied_done else R.string.action_copy),
                onAction = {
                    if (member.password.isNotBlank()) {
                        clipboard.setText(AnnotatedString(member.password))
                        copied = true
                    }
                },
            )
            SectionLabel(stringResource(R.string.member_perm_section))
            ClayCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(horizontal = 12.dp, vertical = 4.dp)) {
                    PERM_ROWS.forEach { (key, labelRes) ->
                        ToggleRow {
                            Text(
                                text = stringResource(labelRes),
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.weight(1f),
                            )
                            ClayToggle(
                                checked = key in perms,
                                onCheckedChange = { on ->
                                    perms = if (on) perms + key else perms - key
                                },
                            )
                        }
                    }
                }
            }
            SectionLabel(stringResource(R.string.member_bio_section))
            Row(horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                BioChip(stringResource(R.string.bio_face), member.bio.face)
                BioChip(stringResource(R.string.bio_voice_name), member.bio.voice)
                BioChip(stringResource(R.string.bio_fingerprint), member.bio.fingerprint)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 10.dp)) {
                ClayMiniButton(
                    label = stringResource(R.string.action_save),
                    tone = ClayButtonTone.BLUE,
                    onClick = { onSave(member.copy(permissions = perms)) },
                )
                ClayMiniButton(
                    label = stringResource(R.string.action_reset_pass),
                    tone = ClayButtonTone.BLUE,
                    onClick = { onResetPassword(member.id) },
                )
                ClayMiniButton(
                    label = stringResource(R.string.action_delete_member),
                    tone = ClayButtonTone.RED,
                    onClick = { onDelete(member.id) },
                )
            }
            DimText(stringResource(R.string.member_delete_note))
        }
    }
}

@Composable
private fun BioChip(name: String, registered: Boolean) {
    TonedChip(
        text = stringResource(
            if (registered) R.string.bio_registered_fmt else R.string.bio_missing_fmt,
            name,
        ),
        tone = if (registered) ChipTone.OK else ChipTone.BAD,
    )
}

/** Two-step add-member wizard sheet: 称呼/有效期/权限 → 生成密码 → 完成. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun AddMemberWizardSheet(
    onDismiss: () -> Unit,
    onCreate: (MemberDraft, onGenerated: (String) -> Unit) -> Unit,
) {
    var step by remember { mutableStateOf(1) }
    var name by remember { mutableStateOf("") }
    var forever by remember { mutableStateOf(true) }
    var untilText by remember { mutableStateOf("2026-10-01 18:00") }
    var perms by remember {
        mutableStateOf(setOf(PermissionKey.CHAT, PermissionKey.VOICE, PermissionKey.SCAN, PermissionKey.ALARM))
    }
    var generatedPass by remember { mutableStateOf("") }
    var copied by remember { mutableStateOf(false) }
    val clipboard = LocalClipboardManager.current

    ModalBottomSheet(onDismissRequest = onDismiss, containerColor = MaterialTheme.colorScheme.surface) {
        SheetColumn {
            if (step == 1) {
                SheetHeader(stringResource(R.string.wizard_title1)) {
                    TonedChip(
                        text = stringResource(R.string.wizard_step_fmt, 1, 2),
                        tone = ChipTone.LILA,
                    )
                }
                ClayField(
                    value = name,
                    onValueChange = { name = it },
                    hint = stringResource(R.string.wizard_name_hint),
                    textStyle = TextStyle(
                        fontWeight = FontWeight.SemiBold,
                        fontSize = 13.sp,
                        color = MaterialTheme.colorScheme.onSurface,
                    ),
                )
                SectionLabel(stringResource(R.string.wizard_validity), modifier = Modifier.padding(top = 4.dp))
                ClaySegmented(
                    options = listOf(
                        stringResource(R.string.validity_forever),
                        stringResource(R.string.validity_scheduled),
                    ),
                    selectedIndex = if (forever) 0 else 1,
                    onSelect = { index -> forever = index == 0 },
                )
                if (!forever) {
                    ClayField(
                        value = untilText,
                        onValueChange = { untilText = it },
                        hint = "2026-10-01 18:00",
                        textStyle = TextStyle(
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 12.sp,
                            fontFamily = FontFamily.Monospace,
                            color = MaterialTheme.colorScheme.onSurface,
                        ),
                        modifier = Modifier.padding(top = 4.dp),
                    )
                }
                SectionLabel(
                    stringResource(R.string.member_perm_section),
                    modifier = Modifier.padding(top = 4.dp),
                )
                ClayCard(Modifier.fillMaxWidth()) {
                    Column(Modifier.padding(horizontal = 12.dp, vertical = 4.dp)) {
                        PERM_ROWS.forEach { (key, labelRes) ->
                            ToggleRow {
                                Text(
                                    text = stringResource(labelRes),
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.Bold,
                                    modifier = Modifier.weight(1f),
                                )
                                ClayToggle(
                                    checked = key in perms,
                                    onCheckedChange = { on ->
                                        perms = if (on) perms + key else perms - key
                                    },
                                )
                            }
                        }
                    }
                }
                ClayButton(
                    label = stringResource(R.string.action_generate_pass),
                    onClick = {
                        onCreate(
                            MemberDraft(
                                name = name,
                                validity = if (forever) {
                                    MemberValidity.FOREVER
                                } else {
                                    MemberValidity(forever = false, label = untilText, epochMilli = parseUntil(untilText))
                                },
                                permissions = perms,
                            ),
                        ) { password ->
                            generatedPass = password
                            step = 2
                        }
                    },
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 6.dp),
                )
            } else {
                SheetHeader(stringResource(R.string.wizard_title2)) {
                    TonedChip(text = stringResource(R.string.wizard_done_chip), tone = ChipTone.OK)
                }
                DimText(stringResource(R.string.wizard_done_body))
                PasscodeRow(
                    passcode = generatedPass,
                    actionLabel = stringResource(if (copied) R.string.copied_done else R.string.action_copy),
                    onAction = {
                        clipboard.setText(AnnotatedString(generatedPass))
                        copied = true
                    },
                )
                DimText(
                    stringResource(
                        if (forever) R.string.validity_note_forever else R.string.validity_note_until,
                        untilText,
                    ),
                )
                ClayButton(
                    label = stringResource(R.string.wizard_save_close),
                    onClick = onDismiss,
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 6.dp),
                )
            }
        }
    }
}

/** Parses the fixed-expiry text; returns null when unparseable (kept as label). */
private fun parseUntil(text: String): Long? = try {
    LocalDateTime.parse(text.trim().replace('T', ' '), DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm"))
        .atZone(ZoneId.systemDefault())
        .toInstant()
        .toEpochMilli()
} catch (_: Exception) {
    null
}

@Composable
private fun SettingsTab(
    container: AppContainer,
    person: Person,
    onScan: () -> Unit,
    canScan: Boolean,
    canPolicy: Boolean,
    canAlarm: Boolean,
) {
    val scope = rememberCoroutineScope()
    val context = LocalContext.current
    val clipboard = LocalClipboardManager.current
    var alarms by remember { mutableStateOf<List<AlarmItem>>(emptyList()) }
    var alarmTime by rememberSaveable { mutableStateOf("") }
    var alarmLabel by rememberSaveable { mutableStateOf("") }
    var alarmDraftId by rememberSaveable {
        mutableStateOf(((UUID.randomUUID().mostSignificantBits and 0xffff_fffeL) + 1L).toString())
    }
    var alarmBusy by remember { mutableStateOf(false) }
    var alarmClockReady by remember { mutableStateOf(false) }
    var alarmStatus by remember { mutableStateOf("NOT_AVAILABLE") }
    var policyLevel by rememberSaveable { mutableStateOf(1) }
    var quietStart by rememberSaveable { mutableStateOf(1350) }
    var quietEnd by rememberSaveable { mutableStateOf(480) }
    var bioStates by remember { mutableStateOf(mapOf<BioKind, BioEnrollState>()) }

    fun alarmResultToken(result: GatewayResult<*>): String = when (result) {
        is GatewayResult.Ok -> "OK"
        is GatewayResult.Rejected -> result.reason
        is GatewayResult.Offline -> "OFFLINE"
        is GatewayResult.Malformed -> "MALFORMED_RESPONSE"
    }

    fun refreshAlarms() {
        if (!canAlarm || alarmBusy) return
        alarmBusy = true
        scope.launch {
            try {
                val result = container.repository.alarms()
                alarmStatus = alarmResultToken(result)
                if (result is GatewayResult.Ok) {
                    alarms = result.value.items.sortedBy { it.time }
                    alarmClockReady = result.value.clockReady
                    if (!alarmClockReady) alarmStatus = "CLOCK_NOT_READY"
                } else {
                    alarms = emptyList()
                    alarmClockReady = false
                }
            } finally {
                alarmBusy = false
            }
        }
    }
    LaunchedEffect(canAlarm) {
        if (canAlarm) refreshAlarms()
        else {
            alarms = emptyList()
            alarmClockReady = false
            alarmStatus = "PERMISSION_DENIED"
        }
    }
    val auditEntries by container.auditLog.entries.collectAsState()

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        // 语言 / Language
        ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.settings_language_section))
                // 选中态由本地状态驱动:跟随系统清空应用语言后,系统返回的
                // “生效语言”仍是系统语言(en),不能用它反推选中项。
                ClaySegmented(
                    options = listOf(
                        stringResource(R.string.lang_follow),
                        stringResource(R.string.lang_zh),
                        stringResource(R.string.lang_en),
                    ),
                    selectedIndex = when (container.languageTag) {
                        "zh-CN" -> 1
                        "en-US" -> 2
                        else -> 0
                    },
                    onSelect = { index ->
                        container.updateLanguageTag(
                            when (index) {
                                1 -> "zh-CN"
                                2 -> "en-US"
                                else -> ""
                            },
                        )
                    },
                )
            }
        }

        // 主题 / Theme
        ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.theme_section))
                // 选中态用本地状态驱动:setDefaultNightMode 在“应用效果不变”时
                // (如系统浅色下的 亮色↔跟随系统)不会重建界面,必须自行刷新选中位。
                ClaySegmented(
                    options = listOf(
                        stringResource(R.string.theme_follow),
                        stringResource(R.string.theme_light),
                        stringResource(R.string.theme_dark),
                    ),
                    selectedIndex = when (container.themeMode) {
                        "light" -> 1
                        "dark" -> 2
                        else -> 0
                    },
                    onSelect = { index ->
                        container.updateThemeMode(
                            when (index) {
                                1 -> "light"
                                2 -> "dark"
                                else -> "system"
                            },
                        )
                    },
                )
                // 当前生效 = 选中的主题三态(跟随系统时由系统决定,此处如实回显选项)
                DimText(
                    stringResource(
                        R.string.theme_current_fmt,
                        stringResource(
                            when (container.themeMode) {
                                "light" -> R.string.theme_state_light
                                "dark" -> R.string.theme_state_dark
                                else -> R.string.theme_state_system
                            },
                        ),
                    ),
                )
            }
        }

        // 我的生物登记
        if (container.demoMode) ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.settings_bio_section))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    listOf(
                        BioKind.FACE to R.string.bio_enroll_face,
                        BioKind.VOICE to R.string.bio_enroll_voice,
                        BioKind.FINGERPRINT to R.string.bio_enroll_finger,
                    ).forEach { (kind, labelRes) ->
                        val state = bioStates[kind] ?: BioEnrollState.IDLE
                        val label = when (state) {
                            BioEnrollState.IDLE -> stringResource(labelRes)
                            BioEnrollState.CAPTURING -> stringResource(R.string.bio_enrolling)
                            BioEnrollState.DONE -> stringResource(
                                R.string.bio_enrolled_fmt2,
                                stringResource(bioName(kind)),
                            )
                        }
                        ClayMiniButton(
                            label = label,
                            enabled = state != BioEnrollState.CAPTURING,
                            onClick = {
                                bioStates = bioStates + (kind to BioEnrollState.CAPTURING)
                                scope.launch {
                                    delay(1200)
                                    val token = when (val result = container.repository.enrollBiometric(kind)) {
                                        is GatewayResult.Ok -> result.value
                                        is GatewayResult.Rejected -> result.reason
                                        is GatewayResult.Offline -> "OFFLINE"
                                        is GatewayResult.Malformed -> "MALFORMED_RESPONSE"
                                    }
                                    container.auditLog.add(
                                        "BIO_ENROLL " + context.getString(bioName(kind)),
                                        token,
                                        if (token == "OK") AuditTone.OK else AuditTone.WARN,
                                    )
                                    bioStates = bioStates + (kind to BioEnrollState.DONE)
                                }
                            },
                        )
                    }
                }
                DimText(stringResource(R.string.bio_note))
            }
        }

        // 扫一扫登录 U5
        if (container.demoMode) ClayCard(Modifier.fillMaxWidth().gated(canScan)) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.scan_section))
                ClayButton(
                    label = stringResource(R.string.scan_action),
                    onClick = onScan,
                    modifier = Modifier.fillMaxWidth(),
                    height = 40.dp,
                )
                DimText(stringResource(R.string.scan_note))
            }
        }

        // 闹钟
        ClayCard(Modifier.fillMaxWidth().gated(canAlarm)) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    SectionLabel(stringResource(R.string.alarm_section))
                    ClayMiniButton(
                        label = stringResource(R.string.alarm_refresh),
                        enabled = canAlarm && !alarmBusy,
                        onClick = { refreshAlarms() },
                    )
                }
                StateTokenChip(token = if (alarmBusy) "PENDING" else alarmStatus)
                alarms.forEach { alarm ->
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .padding(vertical = 6.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            MonoValue(alarm.time, fontSize = 12)
                            DimText(alarm.label)
                        }
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            ClayToggle(
                                checked = alarm.enabled,
                                enabled = canAlarm && !alarmBusy,
                                onCheckedChange = { enabled ->
                                    alarmBusy = true
                                    scope.launch {
                                        try {
                                            val result = container.repository.upsertAlarm(
                                                alarm.copy(enabled = enabled),
                                            )
                                            alarmStatus = alarmResultToken(result)
                                            if (result is GatewayResult.Ok) {
                                                alarms = alarms.map {
                                                    if (it.id == alarm.id) result.value else it
                                                }
                                            }
                                        } finally {
                                            alarmBusy = false
                                        }
                                    }
                                },
                            )
                            ClayMiniButton(
                                label = stringResource(R.string.alarm_delete),
                                tone = ClayButtonTone.RED,
                                enabled = canAlarm && !alarmBusy,
                                onClick = {
                                    alarmBusy = true
                                    scope.launch {
                                        try {
                                            val result = container.repository.removeAlarm(alarm.id)
                                            alarmStatus = alarmResultToken(result)
                                            if (result is GatewayResult.Ok) {
                                                alarms = alarms.filter { it.id != alarm.id }
                                            }
                                        } finally {
                                            alarmBusy = false
                                        }
                                    }
                                },
                            )
                        }
                    }
                }
                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    ClayField(
                        value = alarmTime,
                        onValueChange = { if (!alarmBusy) alarmTime = it },
                        hint = stringResource(R.string.alarm_time_hint),
                        textStyle = TextStyle(
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 12.sp,
                            fontFamily = FontFamily.Monospace,
                            color = MaterialTheme.colorScheme.onSurface,
                        ),
                        modifier = Modifier.width(92.dp),
                    )
                    ClayField(
                        value = alarmLabel,
                        onValueChange = { if (!alarmBusy) alarmLabel = it },
                        hint = stringResource(R.string.alarm_label_hint),
                        textStyle = TextStyle(
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 12.sp,
                            color = MaterialTheme.colorScheme.onSurface,
                        ),
                        modifier = Modifier.weight(1f),
                    )
                    ClayMiniButton(
                        label = stringResource(R.string.alarm_add),
                        enabled = canAlarm && alarmClockReady && !alarmBusy,
                        onClick = {
                            val time = alarmTime.trim()
                            val label = alarmLabel.trim().ifEmpty { context.getString(R.string.alarm_default_label) }
                            val draft = AlarmItem(alarmDraftId, time, label)
                            alarmBusy = true
                            scope.launch {
                                try {
                                    val result = container.repository.upsertAlarm(draft)
                                    alarmStatus = alarmResultToken(result)
                                    if (result is GatewayResult.Ok) {
                                        container.auditLog.add("ALARM_SET $time", label, AuditTone.INFO)
                                        alarms = (alarms.filter { it.id != draft.id } + result.value)
                                            .sortedBy { it.time }
                                        alarmTime = ""
                                        alarmLabel = ""
                                        alarmDraftId = ((UUID.randomUUID().mostSignificantBits and
                                            0xffff_fffeL) + 1L).toString()
                                    }
                                } finally {
                                    alarmBusy = false
                                }
                            }
                        },
                    )
                }
                DimText(stringResource(R.string.alarm_note))
            }
        }

        // 活跃值
        if (container.demoMode) ClayCard(Modifier.fillMaxWidth().gated(canPolicy)) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.policy_section))
                ClaySegmented(
                    options = listOf(
                        stringResource(R.string.policy_low),
                        stringResource(R.string.policy_mid),
                        stringResource(R.string.policy_high),
                    ),
                    selectedIndex = policyLevel,
                    onSelect = { policyLevel = it },
                )
                DimText(
                    stringResource(
                        when (policyLevel) {
                            0 -> R.string.policy_desc_low
                            2 -> R.string.policy_desc_high
                            else -> R.string.policy_desc_mid
                        },
                    ),
                )
            }
        }

        // 静音时段
        if (container.demoMode) ClayCard(Modifier.fillMaxWidth().gated(canPolicy)) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                SectionLabel(stringResource(R.string.quiet_section))
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    StepperButton("−") { quietStart = (quietStart - 30 + 1440) % 1440 }
                    MonoValue(formatMinutes(quietStart), fontSize = 12)
                    DimText("→")
                    MonoValue(formatMinutes(quietEnd), fontSize = 12)
                    StepperButton("+") { quietEnd = (quietEnd + 30) % 1440 }
                }
            }
        }

        // 审计流
        ClayCard(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                SectionLabel(stringResource(R.string.audit_section))
                if (auditEntries.isEmpty()) {
                    DimText("—")
                } else {
                    LazyColumn(modifier = Modifier.heightIn(max = 150.dp)) {
                        items(auditEntries.take(30), key = { it.id }) { entry ->
                            Row(
                                Modifier
                                    .fillMaxWidth()
                                    .padding(vertical = 6.dp),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically,
                            ) {
                                MonoValue(
                                    formatMillis(entry.timeMillis),
                                    modifier = Modifier.padding(end = 8.dp),
                                )
                                Text(
                                    text = entry.what,
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.Bold,
                                    modifier = Modifier.weight(1f),
                                )
                                TonedChip(
                                    text = entry.reason,
                                    tone = when (entry.tone) {
                                        AuditTone.OK -> ChipTone.OK
                                        AuditTone.INFO -> ChipTone.INFO
                                        AuditTone.WARN -> ChipTone.WARN
                                        AuditTone.BAD -> ChipTone.BAD
                                    },
                                )
                            }
                        }
                    }
                }
            }
        }

        ClayButton(
            label = stringResource(R.string.action_logout),
            tone = ClayButtonTone.RED,
            onClick = {
                container.auditLog.add("LOGOUT", person.name, AuditTone.INFO)
                container.repository.disconnect()
            },
            modifier = Modifier
                .fillMaxWidth()
                .padding(bottom = 6.dp),
        )
    }
}

private fun formatMillis(millis: Long): String =
    LocalDateTime.ofInstant(Instant.ofEpochMilli(millis), ZoneId.systemDefault())
        .format(DateTimeFormatter.ofPattern("HH:mm"))
