package io.github.blackberry5155.smartwatch

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.AdvertiseCallback
import android.bluetooth.le.AdvertiseData
import android.bluetooth.le.AdvertiseSettings
import android.bluetooth.le.BluetoothLeAdvertiser
import android.content.Context
import android.os.ParcelUuid
import java.util.UUID

/** Funkt beim Klingeln eine Kennung, auf die die schlafende Uhr alle paar Sekunden hört. Gegenstück: listen.cpp */
class Beacon(private val context: Context) {
    private var sender: BluetoothLeAdvertiser? = null
    val sending get() = sender != null
    private val result = object : AdvertiseCallback() {
        override fun onStartFailure(error: Int) { Log.add("Anruf: Uhr wecken geht nicht, Fehler $error") }
    }

    @SuppressLint("MissingPermission")
    fun start(address: String) {
        if (sender != null) return
        if (!context.allowed(Manifest.permission.BLUETOOTH_ADVERTISE)) return Log.add("Anruf: Berechtigung zum Wecken fehlt")
        val adapter = context.getSystemService(BluetoothManager::class.java).adapter
        if (adapter?.isEnabled != true) return
        val s = adapter.bluetoothLeAdvertiser ?: return Log.add("Anruf: Handy kann die Uhr nicht wecken")
        val settings = AdvertiseSettings.Builder().setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY)
            .setTxPowerLevel(AdvertiseSettings.ADVERTISE_TX_POWER_HIGH).setConnectable(false).setTimeout(120_000).build()
        runCatching { s.startAdvertising(settings, AdvertiseData.Builder().addServiceUuid(ParcelUuid(id(address))).build(), result) }
            .onSuccess { sender = s; Log.add("Anruf: wecke die Uhr") }.onFailure { Log.add("Anruf: ${it.javaClass.simpleName}") }
    }
    @SuppressLint("MissingPermission")
    fun stop() {
        sender?.let { runCatching { it.stopAdvertising(result) } }
        sender = null
    }

    companion object {
        fun id(address: String): UUID = UUID.fromString("7a1e0005-5b0e-4c2a-9c3f-" + address.replace(":", "").lowercase())
    }
}
