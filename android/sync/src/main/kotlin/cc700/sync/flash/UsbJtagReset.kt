package cc700.sync.flash

/**
 * The DTR/RTS sequences for the ESP32-S3's built-in USB-Serial/JTAG port, from Espressif's boot-mode
 * documentation (DTR drives GPIO0 and RTS drives EN, through the peripheral's own logic, not a UART bridge).
 * One step sets the two lines, then waits [delayMs].
 */
internal object UsbJtagReset {
    data class Step(val dtr: Boolean, val rts: Boolean, val delayMs: Long)

    /** Reset into the ROM download mode: GPIO0 low while EN is released. */
    val ENTER_DOWNLOAD = listOf(
        Step(dtr = false, rts = false, delayMs = 100), // idle
        Step(dtr = true, rts = false, delayMs = 100),  // GPIO0 low
        Step(dtr = true, rts = true, delayMs = 0),     // EN low (reset), GPIO0 still low
        Step(dtr = false, rts = true, delayMs = 100),  // GPIO0 released; EN stays low
        Step(dtr = false, rts = false, delayMs = 0),   // EN released: the chip starts with GPIO0 sampled low
    )

    /** Reset into the normal boot: GPIO0 not held, a pulse on EN. */
    val HARD_RESET = listOf(
        Step(dtr = false, rts = true, delayMs = 200),  // EN low
        Step(dtr = false, rts = false, delayMs = 200), // EN released
    )

    fun run(port: SerialPort, steps: List<Step>, sleep: (Long) -> Unit) {
        for (s in steps) {
            port.setDtrRts(s.dtr, s.rts)
            if (s.delayMs > 0) sleep(s.delayMs)
        }
    }
}
