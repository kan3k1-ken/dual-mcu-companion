package dev.companion.console.core

import android.content.Context
import android.os.Build
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyPermanentlyInvalidatedException
import android.security.keystore.KeyProperties
import android.util.Base64
import androidx.biometric.BiometricManager
import androidx.biometric.BiometricPrompt
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import java.security.KeyStore
import java.security.UnrecoverableKeyException
import javax.crypto.AEADBadTagException
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

data class EncryptedLocalPin(
    val deviceAddress: String,
    val iv: String,
    val ciphertext: String,
)

data class LocalPinPromptCopy(
    val title: String,
    val subtitle: String,
    val cancel: String,
)

sealed interface LocalPinVaultResult {
    data class Encrypted(val value: EncryptedLocalPin) : LocalPinVaultResult
    data class Unlocked(val pin: String) : LocalPinVaultResult
    data object NoCredential : LocalPinVaultResult
    data object WrongDevice : LocalPinVaultResult
    data object Cancelled : LocalPinVaultResult
    data object Unavailable : LocalPinVaultResult
    data object Invalidated : LocalPinVaultResult
    data object Failed : LocalPinVaultResult
}

/**
 * Stores only an AES-GCM ciphertext. The Android Keystore key requires a
 * strong biometric for every encryption or decryption operation.
 */
class LocalPinVault(context: Context) {

    private val appContext = context.applicationContext
    private val preferences = appContext.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE)

    fun hasCredentialFor(deviceAddress: String): Boolean =
        readRecord()?.deviceAddress == normalizeAddress(deviceAddress)

    fun store(record: EncryptedLocalPin): Boolean {
        if (!record.deviceAddress.matches(DEVICE_ADDRESS_PATTERN) ||
            !record.iv.isNotBlank() ||
            !record.ciphertext.isNotBlank()
        ) {
            return false
        }
        return preferences.edit()
            .putString(KEY_DEVICE_ADDRESS, record.deviceAddress)
            .putString(KEY_IV, record.iv)
            .putString(KEY_CIPHERTEXT, record.ciphertext)
            .commit()
    }

    fun clear() {
        preferences.edit().clear().commit()
        deleteKey()
    }

    fun encryptForFingerprint(
        activity: FragmentActivity,
        pin: String,
        deviceAddress: String,
        copy: LocalPinPromptCopy,
        onResult: (LocalPinVaultResult) -> Unit,
    ) {
        val normalizedAddress = normalizeAddress(deviceAddress)
        if (normalizedAddress.isEmpty() || !PIN_PATTERN.matches(pin)) {
            onResult(LocalPinVaultResult.Failed)
            return
        }
        if (!canAuthenticate(activity)) {
            onResult(LocalPinVaultResult.Unavailable)
            return
        }

        val cipher = try {
            newEncryptionCipher()
        } catch (_: KeyPermanentlyInvalidatedException) {
            clear()
            try {
                newEncryptionCipher()
            } catch (_: Exception) {
                onResult(LocalPinVaultResult.Failed)
                return
            }
        } catch (_: UnrecoverableKeyException) {
            clear()
            try {
                newEncryptionCipher()
            } catch (_: Exception) {
                onResult(LocalPinVaultResult.Failed)
                return
            }
        } catch (_: Exception) {
            onResult(LocalPinVaultResult.Failed)
            return
        }

        authenticate(activity, cipher, copy) { result ->
            if (result != null) {
                onResult(result)
                return@authenticate
            }
            val bytes = pin.toByteArray(Charsets.UTF_8)
            try {
                val encrypted = cipher.doFinal(bytes)
                onResult(
                    LocalPinVaultResult.Encrypted(
                        EncryptedLocalPin(
                            deviceAddress = normalizedAddress,
                            iv = Base64.encodeToString(cipher.iv, Base64.NO_WRAP),
                            ciphertext = Base64.encodeToString(encrypted, Base64.NO_WRAP),
                        ),
                    ),
                )
            } catch (_: Exception) {
                onResult(LocalPinVaultResult.Failed)
            } finally {
                bytes.fill(0)
            }
        }
    }

    fun unlockWithFingerprint(
        activity: FragmentActivity,
        deviceAddress: String,
        copy: LocalPinPromptCopy,
        onResult: (LocalPinVaultResult) -> Unit,
    ) {
        val record = readRecord() ?: run {
            onResult(LocalPinVaultResult.NoCredential)
            return
        }
        if (record.deviceAddress != normalizeAddress(deviceAddress)) {
            onResult(LocalPinVaultResult.WrongDevice)
            return
        }
        if (!canAuthenticate(activity)) {
            onResult(LocalPinVaultResult.Unavailable)
            return
        }

        val iv: ByteArray
        val ciphertext: ByteArray
        val cipher: Cipher
        try {
            iv = Base64.decode(record.iv, Base64.NO_WRAP)
            ciphertext = Base64.decode(record.ciphertext, Base64.NO_WRAP)
            require(iv.size == GCM_IV_LENGTH_BYTES)
            require(ciphertext.size == PIN_LENGTH_BYTES + GCM_TAG_LENGTH_BYTES)
            cipher = Cipher.getInstance(TRANSFORMATION)
            cipher.init(
                Cipher.DECRYPT_MODE,
                readKey(),
                GCMParameterSpec(GCM_TAG_LENGTH_BITS, iv),
            )
        } catch (_: KeyPermanentlyInvalidatedException) {
            clear()
            onResult(LocalPinVaultResult.Invalidated)
            return
        } catch (_: UnrecoverableKeyException) {
            clear()
            onResult(LocalPinVaultResult.Invalidated)
            return
        } catch (_: Exception) {
            clear()
            onResult(LocalPinVaultResult.Failed)
            return
        }

        authenticate(activity, cipher, copy) { result ->
            if (result != null) {
                onResult(result)
                return@authenticate
            }
            try {
                val bytes = cipher.doFinal(ciphertext)
                val pin = String(bytes, Charsets.UTF_8)
                bytes.fill(0)
                if (!PIN_PATTERN.matches(pin)) {
                    clear()
                    onResult(LocalPinVaultResult.Failed)
                } else {
                    onResult(LocalPinVaultResult.Unlocked(pin))
                }
            } catch (_: AEADBadTagException) {
                clear()
                onResult(LocalPinVaultResult.Failed)
            } catch (_: Exception) {
                onResult(LocalPinVaultResult.Failed)
            } finally {
                ciphertext.fill(0)
            }
        }
    }

    private fun authenticate(
        activity: FragmentActivity,
        cipher: Cipher,
        copy: LocalPinPromptCopy,
        onResult: (LocalPinVaultResult?) -> Unit,
    ) {
        val prompt = BiometricPrompt(
            activity,
            ContextCompat.getMainExecutor(activity),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(
                    result: BiometricPrompt.AuthenticationResult,
                ) {
                    if (result.cryptoObject?.cipher == null) {
                        onResult(LocalPinVaultResult.Failed)
                    } else {
                        onResult(null)
                    }
                }

                override fun onAuthenticationError(errorCode: Int, errString: CharSequence) {
                    onResult(
                        if (errorCode == BiometricPrompt.ERROR_CANCELED ||
                            errorCode == BiometricPrompt.ERROR_USER_CANCELED ||
                            errorCode == BiometricPrompt.ERROR_NEGATIVE_BUTTON
                        ) {
                            LocalPinVaultResult.Cancelled
                        } else {
                            LocalPinVaultResult.Unavailable
                        },
                    )
                }
            },
        )
        val promptInfo = BiometricPrompt.PromptInfo.Builder()
            .setTitle(copy.title)
            .setSubtitle(copy.subtitle)
            .setNegativeButtonText(copy.cancel)
            .setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG)
            .build()
        prompt.authenticate(promptInfo, BiometricPrompt.CryptoObject(cipher))
    }

    private fun canAuthenticate(context: Context): Boolean =
        BiometricManager.from(context)
            .canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_STRONG) ==
            BiometricManager.BIOMETRIC_SUCCESS

    private fun newEncryptionCipher(): Cipher {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, getOrCreateKey())
        return cipher
    }

    private fun getOrCreateKey(): SecretKey {
        val keyStore = keyStore()
        val existing = keyStore.getKey(KEY_ALIAS, null) as? SecretKey
        if (existing != null) return existing

        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE_PROVIDER)
        val builder = KeyGenParameterSpec.Builder(
            KEY_ALIAS,
            KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT,
        )
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setUserAuthenticationRequired(true)
            .setInvalidatedByBiometricEnrollment(true)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            builder.setUserAuthenticationParameters(
                0,
                KeyProperties.AUTH_BIOMETRIC_STRONG,
            )
        } else {
            builder.setUserAuthenticationValidityDurationSeconds(-1)
        }
        generator.init(builder.build())
        return generator.generateKey()
    }

    private fun readKey(): SecretKey =
        keyStore().getKey(KEY_ALIAS, null) as? SecretKey
            ?: throw UnrecoverableKeyException("Local PIN key is missing")

    private fun keyStore(): KeyStore =
        KeyStore.getInstance(KEYSTORE_PROVIDER).apply { load(null) }

    private fun deleteKey() {
        try {
            keyStore().deleteEntry(KEY_ALIAS)
        } catch (_: Exception) {
            // The next explicit PIN sign-in can create a fresh key.
        }
    }

    private fun readRecord(): EncryptedLocalPin? {
        val address = preferences.getString(KEY_DEVICE_ADDRESS, null) ?: return null
        val iv = preferences.getString(KEY_IV, null) ?: return null
        val ciphertext = preferences.getString(KEY_CIPHERTEXT, null) ?: return null
        if (address.isBlank() || iv.isBlank() || ciphertext.isBlank()) {
            clear()
            return null
        }
        return EncryptedLocalPin(address, iv, ciphertext)
    }

    private fun normalizeAddress(value: String): String = value.trim().trimEnd('/')

    private companion object {
        const val PREFERENCES = "companion_console_pin_vault"
        const val KEY_ALIAS = "companion_console_fingerprint_pin_v1"
        const val KEY_DEVICE_ADDRESS = "deviceAddress"
        const val KEY_IV = "iv"
        const val KEY_CIPHERTEXT = "ciphertext"
        const val KEYSTORE_PROVIDER = "AndroidKeyStore"
        const val TRANSFORMATION = "AES/GCM/NoPadding"
        const val GCM_IV_LENGTH_BYTES = 12
        const val GCM_TAG_LENGTH_BITS = 128
        const val GCM_TAG_LENGTH_BYTES = GCM_TAG_LENGTH_BITS / 8
        const val PIN_LENGTH_BYTES = 4
        val PIN_PATTERN = Regex("[0-9]{4}")
        val DEVICE_ADDRESS_PATTERN = Regex("https?://.+")
    }
}
