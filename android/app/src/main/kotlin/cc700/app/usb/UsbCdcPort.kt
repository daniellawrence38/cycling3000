package cc700.app.usb

import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import cc700.sync.flash.FlashException
import cc700.sync.flash.SerialPort
import java.io.IOException

/**
 * The CC700 unit's ESP32-S3 USB-Serial/JTAG port (VID 0x303A, PID 0x1001) as a [SerialPort], over the phone's
 * USB host API. The port is a CDC-ACM function: a communication interface (class 2, carries the control
 * requests) and a data interface (class 10, a bulk IN and a bulk OUT endpoint). The chip's JTAG interface
 * (vendor class) is never claimed.
 *
 * Reset into download mode does not make the peripheral re-enumerate, so the connection stays valid. If the
 * unit is unplugged or does re-enumerate, the next transfer fails and the caller gets an [IOException] saying so.
 */
class UsbCdcPort private constructor(
    private val manager: UsbManager,
    private val device: UsbDevice,
    private val connection: UsbDeviceConnection,
    private val comm: UsbInterface?,
    private val data: UsbInterface,
    private val bulkIn: UsbEndpoint,
    private val bulkOut: UsbEndpoint,
) : SerialPort {
    private val readBuf = ByteArray(512)
    private var isOpen = true

    override fun write(bytes: ByteArray) {
        var off = 0
        while (off < bytes.size) {
            val n = minOf(WRITE_CHUNK, bytes.size - off)
            val chunk = if (off == 0 && n == bytes.size) bytes else bytes.copyOfRange(off, off + n)
            val sent = connection.bulkTransfer(bulkOut, chunk, n, WRITE_TIMEOUT_MS)
            if (sent < 0) throw IOException(if (stillAttached()) "USB write failed" else "the unit was unplugged")
            off += sent
        }
    }

    override fun read(timeoutMs: Int): ByteArray {
        val n = connection.bulkTransfer(bulkIn, readBuf, readBuf.size, timeoutMs.coerceAtLeast(1))
        if (n > 0) return readBuf.copyOf(n)
        if (n < 0 && !stillAttached()) throw IOException("the unit was unplugged or restarted its USB connection")
        return ByteArray(0) // timed out with nothing
    }

    override fun setDtrRts(dtr: Boolean, rts: Boolean) {
        val value = (if (dtr) 1 else 0) or (if (rts) 2 else 0)
        // SET_CONTROL_LINE_STATE, addressed to the communication interface. DTR is bit 0, RTS bit 1.
        val r = connection.controlTransfer(REQ_TYPE_CLASS_INTERFACE_OUT, SET_CONTROL_LINE_STATE, value, (comm ?: data).id, null, 0, CONTROL_TIMEOUT_MS)
        if (r < 0) throw IOException(if (stillAttached()) "the unit refused the reset line change" else "the unit was unplugged")
    }

    override fun close() {
        if (!isOpen) return
        isOpen = false
        try { comm?.let { connection.releaseInterface(it) } } catch (e: RuntimeException) { /* already gone */ }
        try { connection.releaseInterface(data) } catch (e: RuntimeException) { /* already gone */ }
        connection.close()
    }

    private fun stillAttached(): Boolean = manager.deviceList.containsKey(device.deviceName)

    companion object {
        const val VENDOR_ID = 0x303A
        const val PRODUCT_ID = 0x1001
        private const val REQ_TYPE_CLASS_INTERFACE_OUT = 0x21
        private const val SET_LINE_CODING = 0x20
        private const val SET_CONTROL_LINE_STATE = 0x22
        private const val CONTROL_TIMEOUT_MS = 1000
        private const val WRITE_TIMEOUT_MS = 2000
        private const val WRITE_CHUNK = 4096

        /** The attached unit, if the phone sees one. */
        fun find(manager: UsbManager): UsbDevice? =
            manager.deviceList.values.firstOrNull { it.vendorId == VENDOR_ID && it.productId == PRODUCT_ID }

        /** Opens [device] (permission already granted) and claims its CDC interfaces. */
        fun open(manager: UsbManager, device: UsbDevice): UsbCdcPort {
            var comm: UsbInterface? = null
            var data: UsbInterface? = null
            var bin: UsbEndpoint? = null
            var bout: UsbEndpoint? = null
            for (i in 0 until device.interfaceCount) {
                val itf = device.getInterface(i)
                when (itf.interfaceClass) {
                    UsbConstants.USB_CLASS_COMM -> if (comm == null) comm = itf
                    UsbConstants.USB_CLASS_CDC_DATA -> if (data == null) {
                        for (e in 0 until itf.endpointCount) {
                            val ep = itf.getEndpoint(e)
                            if (ep.type != UsbConstants.USB_ENDPOINT_XFER_BULK) continue
                            if (ep.direction == UsbConstants.USB_DIR_IN) bin = ep else bout = ep
                        }
                        if (bin != null && bout != null) data = itf
                    }
                }
            }
            val d = data
            val ei = bin
            val eo = bout
            if (d == null || ei == null || eo == null) throw FlashException("The device does not have a USB serial (CDC) data interface, so it is not the unit's USB port.")
            val conn = manager.openDevice(device) ?: throw FlashException("Android would not open the USB device. Unplug and replug the cable, then allow access when asked.")
            try {
                if (comm != null && !conn.claimInterface(comm, true)) throw FlashException("Another app is using the unit's USB port. Close it and try again.")
                if (!conn.claimInterface(d, true)) throw FlashException("Another app is using the unit's USB data port. Close it and try again.")
                // 115200 8N1: ignored by the USB-Serial/JTAG peripheral, but a CDC host is expected to set it.
                val coding = byteArrayOf(0x00, 0xC2.toByte(), 0x01, 0x00, 0x00, 0x00, 0x08)
                conn.controlTransfer(REQ_TYPE_CLASS_INTERFACE_OUT, SET_LINE_CODING, 0, (comm ?: d).id, coding, coding.size, CONTROL_TIMEOUT_MS)
            } catch (e: FlashException) {
                conn.close()
                throw e
            }
            return UsbCdcPort(manager, device, conn, comm, d, ei, eo)
        }
    }
}
