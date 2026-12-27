package io.github.blackberry5155.smartwatch

import android.content.SharedPreferences
import java.security.MessageDigest
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/** Wie sicher ist, dass am anderen Ende die eigene Uhr ist? Nur bei OK und OLD gehen Daten hinaus. */
enum class Trust {
    OK,
    /** Firmware vor 2.2.0: kennt keine Kopplung, die Verbindung ist ungeschützt. */ OLD,
    /** Die Uhr will gekoppelt werden, der Nutzer muss es anstossen. */ PAIR,
    /** Gerade wird gekoppelt, die Uhr zeigt den Code. */ CODE,
    /** Koppeln hat nicht geklappt. */ FAILED,
    /** War gekoppelt, weist sich jetzt aber nicht mehr aus. */ LOST
}

/**
 * Android sagt einer App nicht, ob die Verbindung wirklich verschlüsselt ist. Darum holt die App gleich nach dem Koppeln
 * ein Geheimnis von der Uhr und prüft es bei jeder Verbindung. Gegenstück: onLock() in ble_link.cpp
 */
class WatchKeys(private val prefs: SharedPreferences) {
    enum class Next { CHECK, PAIR, LEGACY, REFUSE }

    operator fun get(address: String): ByteArray? = prefs.getString("key $address", null)
        ?.let { hex -> runCatching { hex.chunked(2).map { it.toInt(16).toByte() }.toByteArray() }.getOrNull() }?.takeIf { it.size == SIZE }
    operator fun set(address: String, secret: ByteArray?) = prefs.edit().run {
        if (secret == null) remove("key $address") else putString("key $address", secret.joinToString("") { "%02x".format(it) })
        apply()
    }

    /** Eine einmal gekoppelte Uhr, die plötzlich ohne Schutz auftaucht, ist verdächtig. */
    fun next(address: String, protected: Boolean) = when {
        protected -> if (this[address] != null) Next.CHECK else Next.PAIR
        this[address] != null -> Next.REFUSE
        else -> Next.LEGACY
    }

    companion object {
        const val SIZE = 16
        val FETCH = byteArrayOf(0)
        fun question(nonce: ByteArray) = byteArrayOf(1) + nonce
        fun answer(secret: ByteArray, nonce: ByteArray): ByteArray =
            Mac.getInstance("HmacSHA256").run { init(SecretKeySpec(secret, "HmacSHA256")); doFinal(nonce) }.copyOf(SIZE)
        fun genuine(secret: ByteArray, nonce: ByteArray, answer: ByteArray?) = answer != null && MessageDigest.isEqual(answer(secret, nonce), answer)
    }
}
