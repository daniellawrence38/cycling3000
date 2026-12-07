package cc700.app.usb

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbManager
import android.os.Build
import androidx.core.content.ContextCompat
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlin.coroutines.resume

/** Asks Android's "Allow this app to access the USB device?" question and waits for the answer. */
object UsbPermission {
    private const val ACTION = "cc700.app.USB_PERMISSION"

    /** True if the app may open [device]: already allowed, or the user just allowed it. */
    suspend fun ensure(context: Context, manager: UsbManager, device: UsbDevice): Boolean {
        if (manager.hasPermission(device)) return true
        val app = context.applicationContext
        return suspendCancellableCoroutine { cont ->
            val receiver = object : BroadcastReceiver() {
                override fun onReceive(c: Context, intent: Intent) {
                    if (intent.action != ACTION) return
                    app.unregisterReceiver(this)
                    if (cont.isActive) cont.resume(manager.hasPermission(device))
                }
            }
            ContextCompat.registerReceiver(app, receiver, IntentFilter(ACTION), ContextCompat.RECEIVER_NOT_EXPORTED)
            cont.invokeOnCancellation { try { app.unregisterReceiver(receiver) } catch (e: IllegalArgumentException) { /* already removed */ } }
            // Android fills in the answer as extras, so the PendingIntent must be mutable from Android 12 on.
            val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) PendingIntent.FLAG_MUTABLE else 0
            val pi = PendingIntent.getBroadcast(app, 0, Intent(ACTION).setPackage(app.packageName), flags)
            manager.requestPermission(device, pi)
        }
    }
}
