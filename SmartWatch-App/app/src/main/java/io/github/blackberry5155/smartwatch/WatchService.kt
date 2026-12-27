package io.github.blackberry5155.smartwatch

import android.Manifest
import android.app.*
import android.bluetooth.BluetoothAdapter
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.os.IBinder
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch

/** Hält die Verbindung, auch wenn die App zu ist. */
class WatchService : Service() {
    private var status: Job? = null
    private var connectedTo: String? = null
    private var allTypes = false
    private val system = object : BroadcastReceiver() {
        override fun onReceive(c: Context, intent: Intent) {
            when (intent.action) {
                Intent.ACTION_USER_PRESENT -> {
                    // Nach einem Neustart erlaubt Android Mikrofon und Standort erst wieder von einem sichtbaren Fenster aus
                    if (!allTypes) ScreenControl.current?.startActivity(Intent(c, WakeActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                    Hub.outbox.kick()
                }
                BluetoothAdapter.ACTION_STATE_CHANGED ->
                    if (intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, 0) == BluetoothAdapter.STATE_ON) connectedTo?.let(Hub.ble::connect)
            }
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null
    override fun onCreate() {
        super.onCreate()
        registerReceiver(system, IntentFilter(Intent.ACTION_USER_PRESENT).apply { addAction(BluetoothAdapter.ACTION_STATE_CHANGED) }, RECEIVER_EXPORTED)
        Hub.calls.start()
        Hub.music.start()
        status = Hub.scope.launch {
            Hub.watch.map { Triple(it.awake, it.asleep, it.trust) }.distinctUntilChanged().collect { getSystemService(NotificationManager::class.java).notify(1, notification()) }
        }
    }
    override fun onDestroy() {
        unregisterReceiver(system)
        Hub.calls.stop()
        status?.cancel()
        super.onDestroy()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val base = ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        var types = base
        if (allowed(Manifest.permission.RECORD_AUDIO)) types = types or ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE
        if (allowed(Manifest.permission.ACCESS_COARSE_LOCATION)) types = types or ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION
        val note = notification()
        val started = runCatching { startForeground(1, note, types) }.map { allTypes = true }.recoverCatching {
            if (!allTypes) startForeground(1, note, base)
        }
        if (started.isFailure) { Log.add("Dienst: ${started.exceptionOrNull()?.javaClass?.simpleName}"); stopSelf(); return START_NOT_STICKY }
        val address = Hub.watch.value.address
        if (address == null) { stopSelf(); return START_NOT_STICKY }
        if (address != connectedTo) { connectedTo = address; if (Hub.watch.value.trust != Trust.CODE) Hub.ble.connect(address) }
        return START_STICKY
    }

    private fun notification(): Notification {
        getSystemService(NotificationManager::class.java)
            .createNotificationChannel(NotificationChannel("verbindung", "Verbindung zur Uhr", NotificationManager.IMPORTANCE_LOW))
        return Notification.Builder(this, "verbindung").setSmallIcon(R.drawable.ic_watch).setOngoing(true)
            .setContentTitle(Hub.watch.value.run { if (trust == Trust.LOST) "Die Uhr ist nicht mehr gekoppelt" else if (trust == Trust.PAIR || trust == Trust.FAILED) "Uhr koppeln: hier tippen" else if (awake) "Uhr verbunden" else if (asleep) "Uhr schläft" else "Warte auf die Uhr" })
            .setContentIntent(PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)).build()
    }

    companion object {
        fun start(context: Context) {
            if (Hub.watch.value.address == null || !context.allowed(Manifest.permission.BLUETOOTH_CONNECT)) return
            runCatching { context.startForegroundService(Intent(context, WatchService::class.java)) }.onFailure { Log.add("Dienst: ${it.javaClass.simpleName}") }
        }
        fun stop(context: Context) { context.stopService(Intent(context, WatchService::class.java)) }
    }
}

class BootReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action == Intent.ACTION_BOOT_COMPLETED || intent.action == Intent.ACTION_MY_PACKAGE_REPLACED) WatchService.start(context)
    }
}
