package cc700.sync.flash

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest

/**
 * The ROM bootloader's side of the serial protocol over a simulated 16 MB flash. It is strict: any request that
 * a real ROM would refuse or that breaks the protocol rules the app relies on (checksum, sequence, block size,
 * order of commands, a write outside erased sectors) is answered with an error and recorded in [violations].
 */
internal class FakeRom(
    private val chipMagic: Long = 9L,
    private var ignoreSyncs: Int = 0,
    private val statusLen: Int = 4,
    private val corruptMd5: Boolean = false,
    private val respondToAnything: Boolean = true,
) : SerialPort {
    val flash = ByteArray(FLASH_SIZE) { 0xFF.toByte() }
    val erased = mutableListOf<IntRange>()
    val written = mutableListOf<IntRange>()
    val violations = mutableListOf<String>()
    val lineStates = mutableListOf<Pair<Boolean, Boolean>>()
    val commands = mutableListOf<Int>()
    var bytesReceived = 0
    var syncsSeen = 0
    var closed = false

    private val decoder = Slip.Decoder()
    private val out = ArrayDeque<Byte>()
    private var attached = false
    private var begun = false
    private var beginOffset = 0
    private var beginBlocks = 0
    private var beginBlockSize = 0
    private var beginEnd = 0
    private var nextSeq = 0

    val inDownloadMode: Boolean
        get() {
            val want = UsbJtagReset.ENTER_DOWNLOAD.map { it.dtr to it.rts }
            return lineStates.size >= want.size && lineStates.takeLast(want.size) == want
        }

    val hardResetSeen: Boolean
        get() {
            val want = UsbJtagReset.HARD_RESET.map { it.dtr to it.rts }
            return lineStates.size >= want.size && lineStates.takeLast(want.size) == want
        }

    override fun write(bytes: ByteArray) {
        bytesReceived += bytes.size
        for (f in decoder.feed(bytes)) handle(f)
    }

    override fun read(timeoutMs: Int): ByteArray {
        val r = ByteArray(out.size) { out.removeFirst() }
        return r
    }

    override fun setDtrRts(dtr: Boolean, rts: Boolean) { lineStates.add(dtr to rts) }
    override fun close() { closed = true }

    /** Chip registers written, and whether FLASH_BEGIN had happened yet when each was written. */
    val regs = HashMap<Long, Long>().apply { put(Esp32s3Rtc.RTC_CNTL_WDTCONFIG0_REG, 0x8000_0000L); put(Esp32s3Rtc.RTC_CNTL_OPTION1_REG, 1L) }
    val regWrites = ArrayList<Triple<Long, Long, Boolean>>()
    private val WRITABLE_REGS = setOf(
        Esp32s3Rtc.RTC_CNTL_WDTCONFIG0_REG, Esp32s3Rtc.RTC_CNTL_WDTWPROTECT_REG, Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG,
        Esp32s3Rtc.RTC_CNTL_SWD_WPROTECT_REG, Esp32s3Rtc.RTC_CNTL_OPTION1_REG,
    )

    private fun le(b: ByteArray) = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN)

    private fun handle(f: ByteArray) {
        if (!inDownloadMode && !respondToAnything) return
        if (!inDownloadMode) return // the unit is running its application and ignores SLIP frames
        if (f.size < 8 || f[0].toInt() != 0) { violations.add("bad request header"); return }
        val cmd = f[1].toInt() and 0xFF
        val size = le(f).getShort(2).toInt() and 0xFFFF
        val chk = le(f).getInt(4)
        val data = f.copyOfRange(8, f.size)
        commands.add(cmd)
        if (size != data.size) { fail(cmd, "size field $size but ${data.size} data bytes"); return }
        when (cmd) {
            RomLoader.CMD_SYNC -> {
                syncsSeen++
                if (ignoreSyncs > 0) { ignoreSyncs--; return }
                if (data.size != 36 || data[0].toInt() != 7 || data[3].toInt() != 0x20) { fail(cmd, "bad sync body"); return }
                repeat(3) { reply(cmd, 0, ByteArray(0)) }
            }
            RomLoader.CMD_READ_REG -> {
                val addr = le(data).getInt(0).toLong() and 0xFFFFFFFFL
                when (addr) {
                    0x40001000L -> reply(cmd, chipMagic, ByteArray(0))
                    Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG -> reply(cmd, regs[addr] ?: 0L, ByteArray(0))
                    else -> fail(cmd, "unexpected register $addr")
                }
            }
            RomLoader.CMD_WRITE_REG -> {
                if (data.size != 16) { fail(cmd, "WRITE_REG length ${data.size}"); return }
                val b = le(data)
                val addr = b.getInt(0).toLong() and 0xFFFFFFFFL
                val value = b.getInt(4).toLong() and 0xFFFFFFFFL
                val mask = b.getInt(8).toLong() and 0xFFFFFFFFL
                if (addr !in WRITABLE_REGS) { fail(cmd, "write to unexpected register $addr"); return }
                if (addr == Esp32s3Rtc.RTC_CNTL_WDTCONFIG0_REG && regs[Esp32s3Rtc.RTC_CNTL_WDTWPROTECT_REG] != Esp32s3Rtc.RTC_CNTL_WDT_WKEY) { fail(cmd, "RTC WDT written while locked"); return }
                if (addr == Esp32s3Rtc.RTC_CNTL_SWD_CONF_REG && regs[Esp32s3Rtc.RTC_CNTL_SWD_WPROTECT_REG] != Esp32s3Rtc.RTC_CNTL_SWD_WKEY) { fail(cmd, "SWD written while locked"); return }
                regs[addr] = ((regs[addr] ?: 0L) and mask.inv()) or (value and mask)
                regWrites.add(Triple(addr, value, begun))
                reply(cmd, 0, ByteArray(0))
            }
            RomLoader.CMD_SPI_ATTACH -> {
                if (data.size != 8) { fail(cmd, "attach length"); return }
                attached = true; reply(cmd, 0, ByteArray(0))
            }
            RomLoader.CMD_SPI_SET_PARAMS -> {
                if (data.size != 24 || le(data).getInt(4) != FLASH_SIZE) { fail(cmd, "set params"); return }
                reply(cmd, 0, ByteArray(0))
            }
            RomLoader.CMD_FLASH_BEGIN -> flashBegin(cmd, data)
            RomLoader.CMD_FLASH_DATA -> flashData(cmd, data, chk)
            RomLoader.CMD_FLASH_END -> { reply(cmd, 0, ByteArray(0)) }
            RomLoader.CMD_SPI_FLASH_MD5 -> {
                val b = le(data)
                val off = b.getInt(0); val len = b.getInt(4)
                if (data.size != 16 || off < 0 || len < 0 || off + len > FLASH_SIZE) { fail(cmd, "md5 range"); return }
                var d = MessageDigest.getInstance("MD5").digest(flash.copyOfRange(off, off + len))
                if (corruptMd5) d = d.also { it[0] = (it[0].toInt() xor 1).toByte() }
                reply(cmd, 0, d.joinToString("") { "%02x".format(it) }.toByteArray(Charsets.US_ASCII))
            }
            else -> fail(cmd, "unexpected command 0x${cmd.toString(16)}")
        }
    }

    private fun flashBegin(cmd: Int, data: ByteArray) {
        val b = le(data)
        if (!attached) { fail(cmd, "FLASH_BEGIN before SPI_ATTACH"); return }
        if (data.size != 20) { fail(cmd, "FLASH_BEGIN length ${data.size}"); return }
        val eraseSize = b.getInt(0); val blocks = b.getInt(4); val blockSize = b.getInt(8); val offset = b.getInt(12)
        if (blockSize != 0x400) { fail(cmd, "block size $blockSize"); return }
        if (eraseSize <= 0 || offset < 0 || offset % 4096 != 0 || offset + eraseSize > FLASH_SIZE) { fail(cmd, "erase range"); return }
        if (blocks != (eraseSize + blockSize - 1) / blockSize) { fail(cmd, "block count $blocks for $eraseSize"); return }
        val end = (offset + eraseSize + 4095) / 4096 * 4096 // the ROM erases whole 4 KB sectors
        erased.add(offset until end)
        java.util.Arrays.fill(flash, offset, end, 0xFF.toByte())
        begun = true; beginOffset = offset; beginBlocks = blocks; beginBlockSize = blockSize; beginEnd = end; nextSeq = 0
        reply(cmd, 0, ByteArray(0))
    }

    private fun flashData(cmd: Int, data: ByteArray, chk: Int) {
        if (!begun) { fail(cmd, "FLASH_DATA before FLASH_BEGIN"); return }
        val b = le(data)
        val len = b.getInt(0); val seq = b.getInt(4)
        if (data.size != 16 + len || len != beginBlockSize) { fail(cmd, "data length $len"); return }
        if (seq != nextSeq || seq >= beginBlocks) { fail(cmd, "sequence $seq, wanted $nextSeq of $beginBlocks"); return }
        val block = data.copyOfRange(16, data.size)
        if (RomLoader.checksum(block) != (chk and 0xFF) || chk != (chk and 0xFF)) { fail(cmd, "checksum"); return }
        val at = beginOffset + seq * beginBlockSize
        if (at + len > beginEnd) { fail(cmd, "write outside erased range"); return }
        System.arraycopy(block, 0, flash, at, len)
        written.add(at until at + len)
        nextSeq++
        reply(cmd, 0, ByteArray(0))
    }

    private fun fail(cmd: Int, why: String) {
        violations.add("0x${cmd.toString(16)}: $why")
        reply(cmd, 0, ByteArray(0), status = 1, error = 5)
    }

    private fun reply(cmd: Int, value: Long, payload: ByteArray, status: Int = 0, error: Int = 0) {
        val st = ByteArray(statusLen); st[0] = status.toByte(); st[1] = error.toByte()
        val body = payload + st
        val b = ByteBuffer.allocate(8 + body.size).order(ByteOrder.LITTLE_ENDIAN)
        b.put(1).put(cmd.toByte()).putShort(body.size.toShort()).putInt(value.toInt()).put(body)
        // The ROM prints a plain-text banner before and between frames; the loader must ignore it.
        "ESP-ROM:esp32s3\r\n".forEach { out.add(it.code.toByte()) }
        Slip.encode(b.array()).forEach { out.add(it) }
    }

    companion object { const val FLASH_SIZE = 16 * 1024 * 1024 }
}
