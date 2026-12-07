package cc700.sync.flash

import java.io.File
import java.io.IOException
import java.security.MessageDigest
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.assertThrows
import org.junit.jupiter.api.Assertions.assertArrayEquals
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertFalse
import org.junit.jupiter.api.Assertions.assertTrue

class FlasherTest {
    private val ota1 = 0x7F0000

    private fun image(size: Int = 5001, chip: Int = 9, magic: Int = 0xE9): ByteArray {
        val b = ByteArray(size) { ((it * 31 + 7) and 0xFF).toByte() }
        if (size < 300) { b[0] = magic.toByte(); return b }
        // Sprinkle SLIP special bytes so escaping is exercised on the wire.
        b[200] = 0xC0.toByte(); b[201] = 0xDB.toByte()
        b[0] = magic.toByte()
        b[12] = chip.toByte(); b[13] = 0
        fun put(off: Int, s: String, len: Int) { for (i in 0 until len) b[off + i] = if (i < s.length) s[i].code.toByte() else 0 }
        put(48, "ab12cd3", 32); put(112, "12:34:56", 16); put(128, "Dec  7 2026", 16)
        return b
    }

    private fun flasher(rom: FakeRom, cancelled: () -> Boolean = { false }) = Flasher(rom, sleep = {}, cancelled = cancelled)

    @Test
    fun fullFlashWritesOnlyOta1() {
        val img = image()
        val rom = FakeRom()
        val phases = mutableListOf<FlashProgress.Phase>()
        var last = 0 to 0
        val res = flasher(rom).flash(img) { phases.add(it.phase); if (it.phase == FlashProgress.Phase.WRITING) last = it.done to it.total }
        assertEquals(emptyList<String>(), rom.violations)
        assertEquals(5001, res.report.sizeBytes)
        assertEquals("ab12cd3", res.report.versionStamp)
        assertEquals("12:34:56 Dec  7 2026", res.report.builtAt)
        assertEquals(res.md5, MessageDigest.getInstance("MD5").digest(img + ByteArray(3) { 0xFF.toByte() }).joinToString("") { "%02x".format(it) })
        // The image is in flash at ota_1, padded with 0xFF to a word.
        assertArrayEquals(img, rom.flash.copyOfRange(ota1, ota1 + img.size))
        // Nothing outside the image's sectors was erased or written; everything else still reads 0xFF.
        val limit = ota1 + (img.size + 4095) / 4096 * 4096
        assertTrue(rom.erased.all { it.first >= ota1 && it.last < limit }, "erased ${rom.erased}")
        assertTrue(rom.written.all { it.first >= ota1 && it.last < ota1 + 5 * 1024 }, "written ${rom.written}")
        assertTrue((0 until ota1).all { rom.flash[it] == 0xFF.toByte() })
        assertTrue((limit until FakeRom.FLASH_SIZE).all { rom.flash[it] == 0xFF.toByte() })
        assertEquals(5, rom.written.size) // 5001 -> 5004 bytes -> five 1 KB blocks
        assertEquals(5 to 5, last)
        assertTrue(rom.hardResetSeen, "the unit is restarted at the end")
        assertEquals(FlashProgress.Phase.DONE, phases.last())
    }

    @Test
    fun watchdogsStoppedBeforeEraseAndForceDownloadClearedAtEnd() {
        val rom = FakeRom()
        flasher(rom).flash(image())
        assertEquals(emptyList<String>(), rom.violations)
        assertEquals(0L, rom.regs[Esp32s3Rtc.RTC_CNTL_WDTCONFIG0_REG], "RTC watchdog off")
        assertEquals(Esp32s3Rtc.RTC_CNTL_SWD_AUTO_FEED_EN, (rom.regs[Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG] ?: 0L) and Esp32s3Rtc.RTC_CNTL_SWD_AUTO_FEED_EN, "super watchdog fed")
        assertEquals(0L, rom.regs[Esp32s3Rtc.RTC_CNTL_WDTWPROTECT_REG], "relocked")
        assertEquals(0L, rom.regs[Esp32s3Rtc.RTC_CNTL_SWD_WPROTECT_REG], "relocked")
        val watchdogWrites = rom.regWrites.filter { it.first != Esp32s3Rtc.RTC_CNTL_OPTION1_REG }
        assertTrue(watchdogWrites.isNotEmpty() && watchdogWrites.none { it.third }, "watchdog writes all before FLASH_BEGIN")
        assertEquals(0L, (rom.regs[Esp32s3Rtc.RTC_CNTL_OPTION1_REG] ?: 1L) and 1L, "force-download bit cleared before the reset")
    }

    @Test
    fun twoByteStatusReplyIsAccepted() {
        val rom = FakeRom(statusLen = 2)
        flasher(rom).flash(image())
        assertEquals(emptyList<String>(), rom.violations)
    }

    @Test
    fun syncIsRetriedUntilTheRomAnswers() {
        val rom = FakeRom(ignoreSyncs = 5)
        flasher(rom).flash(image())
        assertEquals(6, rom.syncsSeen)
    }

    @Test
    fun md5MismatchIsAFailure() {
        val rom = FakeRom(corruptMd5 = true)
        val e = assertThrows<FlashException> { flasher(rom).flash(image()) }
        assertTrue("MD5" in (e.message ?: ""), e.message)
        assertTrue(rom.hardResetSeen, "the unit is still restarted so it is not left in download mode")
    }

    @Test
    fun badImagesAreRefusedBeforeAnyByteIsSent() {
        val cases = listOf(
            image(magic = 0x00),
            image(size = OTA1_SIZE_BYTES + 1),
            image(chip = 5),
            ByteArray(0),
            image(size = 100),
        )
        for (img in cases) {
            val rom = FakeRom()
            assertThrows<FlashException> { flasher(rom).flash(img) }
            assertEquals(0, rom.bytesReceived)
            assertTrue(rom.lineStates.isEmpty(), "no control line was touched")
        }
    }

    @Test
    fun syncFailureReportsAClearError() {
        val rom = FakeRom(ignoreSyncs = Int.MAX_VALUE)
        val e = assertThrows<FlashException> { flasher(rom).flash(image()) }
        assertTrue("did not answer" in (e.message ?: ""), e.message)
        assertTrue(rom.syncsSeen >= 8)
        assertTrue(rom.erased.isEmpty() && rom.written.isEmpty())
    }

    @Test
    fun wrongChipOnTheDeviceWritesNothing() {
        val rom = FakeRom(chipMagic = 0x00F01D83) // an original ESP32
        val e = assertThrows<FlashException> { flasher(rom).flash(image()) }
        assertTrue("ESP32-S3" in (e.message ?: ""), e.message)
        assertTrue(rom.erased.isEmpty() && rom.written.isEmpty())
        assertFalse(rom.commands.contains(RomLoader.CMD_FLASH_BEGIN))
    }

    @Test
    fun aDroppedLinkIsReportedAsFlashException() {
        val rom = FakeRom()
        val port = object : SerialPort by rom {
            var n = 0
            override fun write(bytes: ByteArray) { if (++n > 4) throw IOException("device removed"); rom.write(bytes) }
        }
        val e = assertThrows<FlashException> { Flasher(port, sleep = {}).flash(image()) }
        assertTrue("USB link" in (e.message ?: ""), e.message)
    }

    @Test
    fun cancelStopsBetweenBlocks() {
        val rom = FakeRom()
        var n = 0
        assertThrows<FlashException> { flasher(rom) { ++n > 2 }.flash(image()) }
        assertEquals(2, rom.written.size)
        assertTrue(rom.written.all { it.first >= ota1 })
    }

    @Test
    fun slipRoundTripsEveryByteValue() {
        val all = ByteArray(256) { it.toByte() }
        val frames = Slip.Decoder().feed(byteArrayOf(0x41, 0x42) + Slip.encode(all) + Slip.encode(all))
        assertEquals(2, frames.size)
        assertArrayEquals(all, frames[0])
    }

    @Test
    fun checksumUsesTheEfSeed() {
        assertEquals(0xEF, RomLoader.checksum(ByteArray(0)))
        assertEquals(0xEF xor 1 xor 2, RomLoader.checksum(byteArrayOf(1, 2)))
    }

    @Test
    fun imageCheckReadsTheFieldsTheScriptReads() {
        val r = ImageCheck.check(image(size = 4_096_000))
        assertEquals(50, r.percentOfOta1)
        assertEquals(16, r.sha256Prefix.length)
        assertFalse(r.dirty)
    }

    @Test
    fun noOtherFlashAddressExistsInTheFlashCode() {
        val root = File(System.getProperty("cc700.root"), "android/sync/src/main/kotlin/cc700/sync/flash")
        val files = root.listFiles { f -> f.extension == "kt" }!!
        assertTrue(files.isNotEmpty())
        // Any hex literal of five or more digits must be one of: ota_1, the chip-id register, a 32-bit mask, or the
        // ESP32-S3 RTC control registers and keys used to stop the watchdogs (chip registers, not flash).
        val allowed = setOf(
            "0x7F0000", "0x40001000", "0xFFFFFFFF",
            "0x60008098", "0x600080B0", "0x600080B4", "0x600080B8", "0x6000812C", "0x50D83AA1", "0x8F1D312A", "0x80000000",
        ).map { it.uppercase().replace("0X", "0x") }.toSet()
        val re = Regex("0x[0-9A-Fa-f]{5,}")
        for (f in files) for (m in re.findAll(f.readText())) {
            assertTrue(m.value.uppercase().replace("0X", "0x").removeSuffix("L") in allowed, "${f.name}: unexpected address-like literal ${m.value}")
        }
        // The one write address is declared once, in Flasher, and nothing public takes an address.
        val flasher = File(root, "Flasher.kt").readText()
        assertEquals(1, Regex("0x7F0000").findAll(flasher).count())
        assertFalse(Regex("fun flash\\([^)]*(addr|offset)", RegexOption.IGNORE_CASE).containsMatchIn(flasher))
    }
}
