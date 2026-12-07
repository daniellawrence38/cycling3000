package cc700.sync.flash

/**
 * A byte pipe to the unit's USB-Serial/JTAG port, with the two modem control lines. The Android
 * implementation is `cc700.app.usb.UsbCdcPort`; the tests use a fake that plays the ROM bootloader.
 */
interface SerialPort : AutoCloseable {
    /** Sends all of [bytes] or throws [java.io.IOException]. */
    fun write(bytes: ByteArray)

    /** Waits up to [timeoutMs] for data and returns what arrived; empty if nothing did. Throws [java.io.IOException] if the link is gone. */
    fun read(timeoutMs: Int): ByteArray

    /** Sets the DTR and RTS lines together (true = asserted). */
    fun setDtrRts(dtr: Boolean, rts: Boolean)

    override fun close()
}

/** Everything that can stop a flash, in words fit for the screen. Nothing is thrown past [Flasher.flash] except this. */
class FlashException(message: String, cause: Throwable? = null) : Exception(message, cause)
