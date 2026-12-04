package com.andy.finstack.core

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import android.util.Log
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * Where the core keeps sign-in tokens on Android: encrypted with an AES key that lives in the Android Keystore
 * (it never leaves the phone's secure hardware), stored in private SharedPreferences. Called by the core.
 */
class SecretBridge(context: Context) {
    private val prefs = context.getSharedPreferences("finstack_secrets", Context.MODE_PRIVATE)

    fun get(key: ByteArray): ByteArray? {
        val stored = prefs.getString(String(key, Charsets.UTF_8), null) ?: return null
        return try {
            val bytes = Base64.decode(stored, Base64.NO_WRAP)
            val iv = bytes.copyOfRange(0, IV_SIZE)
            val cipher = Cipher.getInstance(TRANSFORMATION)
            cipher.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(TAG_BITS, iv))
            cipher.doFinal(bytes, IV_SIZE, bytes.size - IV_SIZE)
        } catch (e: Exception) {
            // A key reset (e.g. after restoring a backup on another phone) makes old tokens unreadable: the user
            // simply signs in again.
            Log.w(TAG, "Couldn't read a stored token: ${e.javaClass.simpleName}")
            null
        }
    }

    fun put(key: ByteArray, value: ByteArray) {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key())
        val encrypted = cipher.iv + cipher.doFinal(value)
        prefs.edit().putString(String(key, Charsets.UTF_8), Base64.encodeToString(encrypted, Base64.NO_WRAP)).apply()
    }

    fun remove(key: ByteArray) {
        prefs.edit().remove(String(key, Charsets.UTF_8)).apply()
    }

    private fun key(): SecretKey {
        val store = KeyStore.getInstance(KEYSTORE).apply { load(null) }
        (store.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE)
        generator.init(
            KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build()
        )
        return generator.generateKey()
    }

    private companion object {
        const val TAG = "Finstack/secrets"
        const val KEYSTORE = "AndroidKeyStore"
        const val ALIAS = "finstack.tokens"
        const val TRANSFORMATION = "AES/GCM/NoPadding"
        const val IV_SIZE = 12
        const val TAG_BITS = 128
    }
}
