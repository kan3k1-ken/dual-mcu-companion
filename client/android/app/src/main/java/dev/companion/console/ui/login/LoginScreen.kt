package dev.companion.console.ui.login

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Checkbox
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import dev.companion.console.AppContainer
import dev.companion.console.R
import dev.companion.console.core.EncryptedLocalPin
import dev.companion.console.core.LocalPinPromptCopy
import dev.companion.console.core.LocalPinVault
import dev.companion.console.core.LocalPinVaultResult
import dev.companion.console.core.gateway.GatewayResult
import dev.companion.console.core.gateway.LanDeviceDiscovery
import dev.companion.console.core.model.BioKind
import dev.companion.console.core.model.Person
import dev.companion.console.ui.components.ClayButton
import dev.companion.console.ui.components.ClayButtonTone
import dev.companion.console.ui.components.ClayCard
import dev.companion.console.ui.components.ClayField
import dev.companion.console.ui.components.DimText
import dev.companion.console.ui.components.FaceCanvas
import dev.companion.console.ui.components.FingerprintGlyph
import dev.companion.console.ui.components.LilaChip
import dev.companion.console.ui.components.SectionLabel
import dev.companion.console.ui.components.StateTokenChip
import dev.companion.console.ui.theme.LocalClayColors
import kotlinx.coroutines.launch

/**
 * S0 login: the 4-digit password decides identity and the full permission
 * set. First-owner setup requires the pairing proof emitted on device serial.
 */
@Composable
fun LoginScreen(container: AppContainer) {
    val scope = rememberCoroutineScope()
    val context = LocalContext.current
    val appContext = context.applicationContext
    val pinVault = remember(appContext) { LocalPinVault(appContext) }
    val discovery = remember(appContext) { LanDeviceDiscovery(appContext) }
    val discoveryState by discovery.state.collectAsStateWithLifecycle()
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    DisposableEffect(discovery, lifecycle) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_STOP) discovery.stop()
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer)
            discovery.stop()
        }
    }
    var password by remember { mutableStateOf("") }
    var pairingProof by remember { mutableStateOf("") }
    var ownerName by rememberSaveable { mutableStateOf("") }
    var deviceAddress by rememberSaveable {
        mutableStateOf(container.repository.currentBaseUrl().ifEmpty { "http://192.168.4.1" })
    }
    var savePinForFingerprint by remember {
        mutableStateOf(pinVault.hasCredentialFor(deviceAddress))
    }
    var settingUpOwner by rememberSaveable { mutableStateOf(false) }
    var busy by remember { mutableStateOf(false) }
    var pendingCopy by remember { mutableStateOf<String?>(null) }
    var resultToken by remember { mutableStateOf<String?>(null) }
    val bioOkCopy = stringResource(R.string.login_bio_ok)
    val bioPendingCopy = stringResource(R.string.login_bio_pending)
    val fingerOkCopy = stringResource(R.string.login_finger_ok)
    val fingerPendingCopy = stringResource(R.string.login_finger_pending)
    val fingerprintSaveTitle = stringResource(R.string.login_fingerprint_save_title)
    val fingerprintSaveSubtitle = stringResource(R.string.login_fingerprint_save_subtitle)
    val fingerprintUnlockTitle = stringResource(R.string.login_fingerprint_unlock_title)
    val fingerprintUnlockSubtitle = stringResource(R.string.login_fingerprint_unlock_subtitle)
    val fingerprintCancel = stringResource(R.string.login_fingerprint_cancel)
    val fingerprintCancelledCopy = stringResource(R.string.login_fingerprint_cancelled)
    val fingerprintUnavailableCopy = stringResource(R.string.login_fingerprint_unavailable)
    val fingerprintNoPinCopy = stringResource(R.string.login_fingerprint_no_pin)
    val fingerprintWrongDeviceCopy = stringResource(R.string.login_fingerprint_wrong_device)
    val fingerprintInvalidatedCopy = stringResource(R.string.login_fingerprint_invalidated)
    val fingerprintFailedCopy = stringResource(R.string.login_fingerprint_failed)
    val fingerprintSaveLabel = stringResource(R.string.login_fingerprint_save_label)

    fun onResult(result: GatewayResult<Person>, okCopy: String?) {
        when (result) {
            is GatewayResult.Ok -> {
                pendingCopy = okCopy
                resultToken = null
            }
            is GatewayResult.Rejected -> {
                pendingCopy = null
                resultToken = result.reason
            }
            is GatewayResult.Offline -> {
                pendingCopy = null
                resultToken = "OFFLINE"
            }
            is GatewayResult.Malformed -> {
                pendingCopy = null
                resultToken = "MALFORMED_RESPONSE"
            }
        }
        busy = false
    }

    fun promptCopy(title: String, subtitle: String) = LocalPinPromptCopy(
        title = title,
        subtitle = subtitle,
        cancel = fingerprintCancel,
    )

    fun presentVaultResult(result: LocalPinVaultResult) {
        pendingCopy = when (result) {
            LocalPinVaultResult.Cancelled -> fingerprintCancelledCopy
            LocalPinVaultResult.Unavailable -> fingerprintUnavailableCopy
            LocalPinVaultResult.NoCredential -> fingerprintNoPinCopy
            LocalPinVaultResult.WrongDevice -> fingerprintWrongDeviceCopy
            LocalPinVaultResult.Invalidated -> fingerprintInvalidatedCopy
            LocalPinVaultResult.Failed -> fingerprintFailedCopy
            is LocalPinVaultResult.Encrypted,
            is LocalPinVaultResult.Unlocked -> null
        }
        busy = false
    }

    fun loginWithPin(pin: String, pairingCode: String, encryptedPin: EncryptedLocalPin?) {
        scope.launch {
            try {
                container.repository.configureDevice(deviceAddress)
                val result = if (settingUpOwner) {
                    container.repository.provisionOwner(ownerName, pin, pairingCode)
                } else {
                    container.repository.loginWithPassword(pin)
                }
                if (result is GatewayResult.Ok && encryptedPin != null) {
                    pinVault.store(encryptedPin)
                }
                onResult(result, okCopy = null)
            } finally {
                password = ""
                pairingProof = ""
                busy = false
            }
        }
    }

    fun beginFingerprintUnlock() {
        val activity = context.findFragmentActivity()
        if (activity == null) {
            pendingCopy = fingerprintUnavailableCopy
            return
        }
        busy = true
        resultToken = null
        pendingCopy = fingerPendingCopy
        pinVault.unlockWithFingerprint(
            activity = activity,
            deviceAddress = deviceAddress,
            copy = promptCopy(fingerprintUnlockTitle, fingerprintUnlockSubtitle),
        ) { vaultResult ->
            when (vaultResult) {
                is LocalPinVaultResult.Unlocked -> {
                    container.repository.configureDevice(deviceAddress)
                    scope.launch {
                        try {
                            val result = container.repository.loginWithPassword(vaultResult.pin)
                            if (result is GatewayResult.Rejected && result.reason == "AUTH_REQUIRED") {
                                pinVault.clear()
                                savePinForFingerprint = false
                            }
                            onResult(result, okCopy = fingerOkCopy)
                        } finally {
                            busy = false
                        }
                    }
                }
                else -> presentVaultResult(vaultResult)
            }
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(
            text = stringResource(R.string.login_title),
            fontSize = 20.sp,
            fontWeight = FontWeight.ExtraBold,
            color = MaterialTheme.colorScheme.onBackground,
        )
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
            ClayCard {
                FaceCanvas(
                    modifier = Modifier
                        .padding(12.dp)
                        .size(width = 140.dp, height = 96.dp),
                )
            }
        }
        SectionLabel(stringResource(R.string.login_device_section))
        ClayButton(
            label = stringResource(
                if (discoveryState.searching) R.string.login_discovering else R.string.login_discover,
            ),
            tone = ClayButtonTone.BLUE,
            enabled = !busy && !discoveryState.searching,
            modifier = Modifier.fillMaxWidth(),
            onClick = { discovery.start() },
        )
        if (discoveryState.failed) {
            DimText(stringResource(R.string.login_discovery_failed))
        } else if (discoveryState.completed && discoveryState.devices.isEmpty()) {
            DimText(stringResource(R.string.login_discovery_empty))
        }
        discoveryState.devices.forEach { device ->
            ClayButton(
                label = "${device.name}\n${device.baseUrl}",
                tone = ClayButtonTone.BLUE,
                enabled = !busy,
                modifier = Modifier.fillMaxWidth(),
                onClick = {
                    deviceAddress = device.baseUrl
                    savePinForFingerprint = pinVault.hasCredentialFor(device.baseUrl)
                    discovery.stop()
                },
            )
        }
        ClayField(
            value = deviceAddress,
            onValueChange = {
                if (!busy) {
                    deviceAddress = it
                    savePinForFingerprint = pinVault.hasCredentialFor(it)
                }
            },
            hint = stringResource(R.string.login_device_hint),
            keyboardOptions = KeyboardOptions(
                keyboardType = KeyboardType.Uri,
                imeAction = ImeAction.Next,
            ),
        )
        ClayButton(
            label = stringResource(
                if (settingUpOwner) R.string.login_existing_owner else R.string.login_first_owner,
            ),
            tone = ClayButtonTone.BLUE,
            enabled = !busy,
            modifier = Modifier.fillMaxWidth(),
            onClick = {
                val nextSettingUpOwner = !settingUpOwner
                settingUpOwner = nextSettingUpOwner
                password = ""
                pairingProof = ""
                pendingCopy = null
                resultToken = null
                if (!nextSettingUpOwner) {
                    savePinForFingerprint = pinVault.hasCredentialFor(deviceAddress)
                }
            },
        )
        if (settingUpOwner) {
            ClayField(
                value = ownerName,
                onValueChange = { if (!busy) ownerName = it },
                hint = stringResource(R.string.login_owner_name_hint),
            )
            ClayButton(
                label = stringResource(R.string.login_request_pairing),
                tone = ClayButtonTone.BLUE,
                enabled = !busy,
                modifier = Modifier.fillMaxWidth(),
                onClick = {
                    busy = true
                    pendingCopy = null
                    resultToken = null
                    container.repository.configureDevice(deviceAddress)
                    scope.launch {
                        try {
                            resultToken = when (val result = container.repository.requestOwnerPairing()) {
                                is GatewayResult.Ok -> result.value
                                is GatewayResult.Rejected -> result.reason
                                is GatewayResult.Offline -> "OFFLINE"
                                is GatewayResult.Malformed -> "MALFORMED_RESPONSE"
                            }
                        } finally {
                            busy = false
                        }
                    }
                },
            )
            DimText(stringResource(R.string.login_pairing_note))
            ClayField(
                value = pairingProof,
                onValueChange = { value ->
                    if (!busy) pairingProof = value.filter { it in '0'..'9' }.take(8)
                },
                hint = stringResource(R.string.login_pairing_hint),
                keyboardOptions = KeyboardOptions(
                    keyboardType = KeyboardType.NumberPassword,
                    imeAction = ImeAction.Next,
                ),
                visualTransformation = PasswordVisualTransformation(),
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            SectionLabel(stringResource(R.string.login_password_section))
            LilaChip(stringResource(R.string.login_password_note))
        }
        ClayField(
            value = password,
            onValueChange = { value ->
                if (!busy) password = value.filter { it in '0'..'9' }.take(4)
            },
            hint = stringResource(R.string.login_password_hint),
            keyboardOptions = KeyboardOptions(
                keyboardType = KeyboardType.NumberPassword,
                imeAction = ImeAction.Done,
            ),
            visualTransformation = PasswordVisualTransformation(),
        )
        if (!settingUpOwner) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Checkbox(
                    checked = savePinForFingerprint,
                    enabled = !busy,
                    onCheckedChange = { enabled ->
                        savePinForFingerprint = enabled
                        if (!enabled) pinVault.clear()
                    },
                )
                Text(
                    text = fingerprintSaveLabel,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    fontSize = 12.sp,
                    modifier = Modifier.weight(1f),
                )
            }
        }
        ClayButton(
            label = stringResource(
                when {
                    busy -> R.string.login_verifying
                    settingUpOwner -> R.string.login_create_owner
                    else -> R.string.login_action
                },
            ),
            enabled = !busy,
            onClick = {
                if (busy) return@ClayButton
                busy = true
                pendingCopy = null
                resultToken = null
                val pin = password
                val proof = pairingProof
                if (!settingUpOwner && savePinForFingerprint) {
                    val activity = context.findFragmentActivity()
                    if (activity == null) {
                        busy = false
                        pendingCopy = fingerprintUnavailableCopy
                    } else {
                        pinVault.encryptForFingerprint(
                            activity = activity,
                            pin = pin,
                            deviceAddress = deviceAddress,
                            copy = promptCopy(fingerprintSaveTitle, fingerprintSaveSubtitle),
                        ) { vaultResult ->
                            when (vaultResult) {
                                is LocalPinVaultResult.Encrypted ->
                                    loginWithPin(pin, proof, vaultResult.value)
                                else -> presentVaultResult(vaultResult)
                            }
                        }
                    }
                } else {
                    loginWithPin(pin, proof, encryptedPin = null)
                }
            },
            modifier = Modifier.fillMaxWidth(),
        )
        StatusLine(pendingCopy = pendingCopy, resultToken = resultToken)
        if (container.demoMode) Row(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            modifier = Modifier.fillMaxWidth(),
        ) {
            ClayButton(
                label = stringResource(R.string.login_face),
                tone = ClayButtonTone.BLUE,
                modifier = Modifier.weight(1f),
                enabled = !busy,
                onClick = {
                    busy = true
                    resultToken = null
                    pendingCopy = bioPendingCopy
                    scope.launch {
                        onResult(
                            container.repository.loginWithBiometric(BioKind.FACE),
                            okCopy = bioOkCopy,
                        )
                    }
                },
            )
            ClayButton(
                label = stringResource(R.string.login_voice),
                tone = ClayButtonTone.GREEN,
                modifier = Modifier.weight(1f),
                enabled = !busy,
                onClick = {
                    busy = true
                    resultToken = null
                    pendingCopy = bioPendingCopy
                    scope.launch {
                        onResult(
                            container.repository.loginWithBiometric(BioKind.VOICE),
                            okCopy = bioOkCopy,
                        )
                    }
                },
            )
        }
        DimText(stringResource(R.string.login_note))
        Spacer(Modifier.weight(1f))
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
            Box(
                modifier = Modifier
                    .size(78.dp)
                    .background(
                        Brush.linearGradient(
                            listOf(MaterialTheme.colorScheme.surfaceVariant, LocalClayColors.current.chipLilaBg),
                            start = Offset.Zero,
                            end = Offset.Infinite,
                        ),
                        RoundedCornerShape(26.dp),
                    )
                    .clickable(
                        interactionSource = remember { MutableInteractionSource() },
                        indication = null,
                    ) {
                        if (busy) return@clickable
                        beginFingerprintUnlock()
                    },
                contentAlignment = Alignment.Center,
            ) {
                FingerprintGlyph(modifier = Modifier.size(44.dp))
            }
        }
        Text(
            text = stringResource(R.string.login_finger_caption),
            fontSize = 10.sp,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.Center,
            modifier = Modifier
                .fillMaxWidth()
                .padding(bottom = 4.dp),
        )
    }
}

private tailrec fun Context.findFragmentActivity(): FragmentActivity? = when (this) {
    is FragmentActivity -> this
    is ContextWrapper -> baseContext.findFragmentActivity()
    else -> null
}

@Composable
private fun StatusLine(pendingCopy: String?, resultToken: String?) {
    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
        when {
            resultToken != null -> StateTokenChip(token = resultToken)
            pendingCopy != null -> LilaChip(pendingCopy)
        }
    }
}
