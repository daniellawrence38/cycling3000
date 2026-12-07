package cc700.sync.flash

import java.io.IOException
import java.security.MessageDigest

/** Where a flash has got to, for the progress bar. [done] and [total] count blocks while [phase] is [Phase.WRITING], else 0 and 0. */
class FlashProgress(val phase: Phase, val done: Int = 0, val total: Int = 0) {
    enum class Phase(val text: String) {
        CHECKING("Checking the image"),
        ENTERING("Putting the unit into download mode"),
        SYNCING("Waiting for the unit's bootloader"),
        IDENTIFYING("Checking the chip"),
        ERASING("Erasing ota_1"),
        WRITING("Writing"),
        VERIFYING("Checking what was written"),
        RESETTING("Restarting the unit"),
        DONE("Done"),
    }
}

class FlashResult(val report: ImageReport, val md5: String)

/**
 * Writes one image to ota_1 and nothing else. The address is a private constant: there is no way to pass one in,
 * and no code here writes otadata, the bootloader, the partition table, ota_0, nvs, phy_init or coredump.
 *
 * If otadata currently selects the stock ota_0, an image in ota_1 is harmless: the unit keeps starting the stock
 * firmware. Switching otadata stays a PC job (`tools\fw\flash_app.ps1`).
 *
 * Blocking; run it off the main thread. [cancelled] is polled between blocks; a flash cancelled part-way leaves
 * a partly written ota_1, which the unit never starts unless otadata selects it.
 */
class Flasher(
    private val port: SerialPort,
    private val sleep: (Long) -> Unit = { Thread.sleep(it) },
    private val cancelled: () -> Boolean = { false },
) {
    fun flash(image: ByteArray, progress: (FlashProgress) -> Unit = {}): FlashResult {
        progress(FlashProgress(FlashProgress.Phase.CHECKING))
        val report = try { ImageCheck.check(image) } catch (e: ImageRefused) { throw FlashException(e.message ?: "Image refused", e) }

        // The ROM wants whole words; pad with 0xFF, which is what erased flash holds. The MD5 covers the padded length.
        val padded = pad(image, 4)
        val md5 = hex(MessageDigest.getInstance("MD5").digest(padded))
        val loader = RomLoader(port, sleep)
        try {
            enterAndSync(loader, progress)

            progress(FlashProgress(FlashProgress.Phase.IDENTIFYING))
            val magic = loader.readReg(CHIP_MAGIC_REG)
            if (magic != CHIP_MAGIC_ESP32S3) {
                throw FlashException("The device is not an ESP32-S3 (chip register read 0x${magic.toString(16)}, expected 0x9). Nothing was written.")
            }
            disableWatchdogs(loader)
            loader.spiAttach()
            loader.spiSetParams(FLASH_TOTAL_BYTES)

            val blocks = (padded.size + BLOCK - 1) / BLOCK
            progress(FlashProgress(FlashProgress.Phase.ERASING))
            loader.flashBegin(padded.size, blocks, BLOCK, OTA1_ADDRESS)
            for (seq in 0 until blocks) {
                if (cancelled()) throw FlashException("Cancelled. ota_1 is partly written; the unit does not start it unless it has been switched to ota_1.")
                progress(FlashProgress(FlashProgress.Phase.WRITING, seq, blocks))
                val from = seq * BLOCK
                val block = ByteArray(BLOCK) { 0xFF.toByte() }
                System.arraycopy(padded, from, block, 0, minOf(BLOCK, padded.size - from))
                loader.flashData(block, seq)
            }
            progress(FlashProgress(FlashProgress.Phase.WRITING, blocks, blocks))

            progress(FlashProgress(FlashProgress.Phase.VERIFYING))
            val got = loader.spiFlashMd5(OTA1_ADDRESS, padded.size)
            if (got != md5) throw FlashException("The check after writing failed: the unit's flash MD5 is $got, the image's is $md5. ota_1 is not usable; flash again.")
            // Tell the loader the write is finished, staying in it; a refusal now changes nothing already verified.
            try { loader.flashEnd(reboot = false) } catch (e: FlashException) { /* data already verified */ }
        } finally {
            progress(FlashProgress(FlashProgress.Phase.RESETTING))
            // Clear "force download boot" so the reset starts the firmware rather than the loader again
            // (esptool does the same on the ESP32-S3). A failure here is harmless: the reset still follows.
            try { loader.writeReg(Esp32s3Rtc.RTC_CNTL_OPTION1_REG, 0, Esp32s3Rtc.FORCE_DOWNLOAD_BOOT_MASK) } catch (e: FlashException) { /* carry on */ } catch (e: IOException) { /* carry on */ }
            try {
                UsbJtagReset.run(port, UsbJtagReset.HARD_RESET, sleep)
            } catch (e: IOException) {
                // The link is already gone; the unit restarts when it is next powered.
            }
        }
        progress(FlashProgress(FlashProgress.Phase.DONE))
        return FlashResult(report, md5)
    }

    /**
     * Over USB-Serial/JTAG the ROM leaves the RTC watchdog running and the super watchdog unfed, and either can
     * restart the chip part-way through a write. esptool disables both on connect for the ESP32-S3 over this link;
     * so does this. Chip registers only (RTC control block), never flash. Values from Espressif's esptool
     * (targets/esp32s3.py), read for the facts only.
     */
    private fun disableWatchdogs(loader: RomLoader) {
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_WDTWPROTECT_REG, Esp32s3Rtc.RTC_CNTL_WDT_WKEY)
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_WDTCONFIG0_REG, 0)
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_WDTWPROTECT_REG, 0)
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_SWD_WPROTECT_REG, Esp32s3Rtc.RTC_CNTL_SWD_WKEY)
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG, loader.readReg(Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG) or Esp32s3Rtc.RTC_CNTL_SWD_AUTO_FEED_EN)
        loader.writeReg(Esp32s3Rtc.RTC_CNTL_SWD_WPROTECT_REG, 0)
    }

    private fun enterAndSync(loader: RomLoader, progress: (FlashProgress) -> Unit) {
        for (attempt in 1..ENTRY_ATTEMPTS) {
            progress(FlashProgress(FlashProgress.Phase.ENTERING))
            try {
                UsbJtagReset.run(port, UsbJtagReset.ENTER_DOWNLOAD, sleep)
            } catch (e: IOException) {
                throw FlashException("The USB link to the unit failed: ${e.message}", e)
            }
            progress(FlashProgress(FlashProgress.Phase.SYNCING))
            if (loader.sync(SYNC_ATTEMPTS)) return
            if (cancelled()) throw FlashException("Cancelled before anything was written.")
        }
        throw FlashException(
            "The unit's bootloader did not answer after $ENTRY_ATTEMPTS tries. Check the cable is in the unit's USB-C socket, " +
                "unplug and replug it, and try again. Nothing was written.",
        )
    }

    private fun pad(b: ByteArray, to: Int): ByteArray {
        val n = (b.size + to - 1) / to * to
        if (n == b.size) return b
        return ByteArray(n) { if (it < b.size) b[it] else 0xFF.toByte() }
    }

    private fun hex(b: ByteArray) = b.joinToString("") { "%02x".format(it) }

    private companion object {
        /** ota_1 in the unit's partition table. The only flash address this code can write. */
        const val OTA1_ADDRESS = 0x7F0000
        const val BLOCK = 0x400
        const val FLASH_TOTAL_BYTES = 16 * 1024 * 1024
        const val CHIP_MAGIC_REG = 0x40001000L
        const val CHIP_MAGIC_ESP32S3 = 9L
        const val ENTRY_ATTEMPTS = 3
        const val SYNC_ATTEMPTS = 8
    }
}

/** ESP32-S3 RTC control registers (chip registers, not flash) for stopping the watchdogs and the final reset. */
internal object Esp32s3Rtc {
    const val RTC_CNTL_WDTCONFIG0_REG = 0x60008098L
    const val RTC_CNTL_WDTWPROTECT_REG = 0x600080B0L
    const val RTC_CNTL_SWD_CONF_REG = 0x600080B4L
    const val RTC_CNTL_SWD_WPROTECT_REG = 0x600080B8L
    const val RTC_CNTL_OPTION1_REG = 0x6000812CL
    const val RTC_CNTL_WDT_WKEY = 0x50D83AA1L
    const val RTC_CNTL_SWD_WKEY = 0x8F1D312AL
    const val RTC_CNTL_SWD_AUTO_FEED_EN = 0x80000000L
    const val FORCE_DOWNLOAD_BOOT_MASK = 1L
}
