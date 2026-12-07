package cc700.sync.flash

import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * The ESP32-S3 ROM bootloader's serial protocol (Espressif's public "serial protocol" page), reduced to what
 * one flash needs: SYNC, READ_REG, SPI_ATTACH, SPI_SET_PARAMS, FLASH_BEGIN, FLASH_DATA, FLASH_END and
 * SPI_FLASH_MD5. Uncompressed writes only; no stub loader is uploaded.
 *
 * Internal on purpose: its flash commands take an address, and the only caller allowed to choose one is
 * [Flasher], which has exactly one.
 */
internal class RomLoader(
    private val port: SerialPort,
    private val sleep: (Long) -> Unit = { Thread.sleep(it) },
) {
    class Reply(val value: Long, val payload: ByteArray)

    private val decoder = Slip.Decoder()
    private val pending = ArrayDeque<ByteArray>()

    // ------------------------------------------------------------------ commands

    /** Tries SYNC up to [attempts] times, 100 ms apart. True once the ROM answers. */
    fun sync(attempts: Int): Boolean {
        val data = ByteArray(36) { 0x55 }
        data[0] = 0x07; data[1] = 0x07; data[2] = 0x12; data[3] = 0x20
        repeat(attempts) {
            discardInput()
            send(CMD_SYNC, data, 0)
            val ok = try {
                await(CMD_SYNC, 0, SYNC_TIMEOUT_MS)
                true
            } catch (e: FlashException) {
                if (e.cause is IOException) throw e
                false
            }
            if (ok) {
                // The ROM answers a SYNC several times; let the extras go by so they cannot be mistaken for later replies.
                discardInput()
                return true
            }
            sleep(50)
        }
        return false
    }

    fun readReg(addr: Long): Long = command(CMD_READ_REG, le32(addr), 0, DEFAULT_TIMEOUT_MS).value

    /** WRITE_REG: value under mask to a chip register (not flash). Only Flasher's watchdog and boot-mode registers. */
    fun writeReg(addr: Long, value: Long, mask: Long = 0xFFFFFFFFL) {
        val b = ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(addr.toInt()).putInt(value.toInt()).putInt(mask.toInt()).putInt(0)
        command(CMD_WRITE_REG, b.array(), 0, DEFAULT_TIMEOUT_MS)
    }

    fun spiAttach() {
        command(CMD_SPI_ATTACH, ByteArray(8), 0, DEFAULT_TIMEOUT_MS)
    }

    fun spiSetParams(totalSize: Int) {
        val b = ByteBuffer.allocate(24).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(0).putInt(totalSize).putInt(64 * 1024).putInt(4 * 1024).putInt(256).putInt(0xFFFF)
        command(CMD_SPI_SET_PARAMS, b.array(), 0, DEFAULT_TIMEOUT_MS)
    }

    /**
     * [eraseSize] is the number of bytes to erase from [offset] (the ROM rounds up to whole sectors);
     * [numBlocks] blocks of [blockSize] bytes will follow. The fifth word is the "encrypted" flag, 0.
     */
    fun flashBegin(eraseSize: Int, numBlocks: Int, blockSize: Int, offset: Int) {
        val b = ByteBuffer.allocate(20).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(eraseSize).putInt(numBlocks).putInt(blockSize).putInt(offset).putInt(0)
        command(CMD_FLASH_BEGIN, b.array(), 0, timeoutPerMb(ERASE_MS_PER_MB, eraseSize))
    }

    /** One block, already padded to the size given to [flashBegin]; [seq] counts from 0. */
    fun flashData(block: ByteArray, seq: Int) {
        val b = ByteBuffer.allocate(16 + block.size).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(block.size).putInt(seq).putInt(0).putInt(0).put(block)
        command(CMD_FLASH_DATA, b.array(), checksum(block), timeoutPerMb(WRITE_MS_PER_MB, block.size))
    }

    /** Leaves the loader running ([reboot] false) or reboots into the application. */
    fun flashEnd(reboot: Boolean) {
        command(CMD_FLASH_END, le32(if (reboot) 0 else 1), 0, DEFAULT_TIMEOUT_MS)
    }

    /** MD5 of [size] bytes of flash from [offset], as 32 lower-case hex digits. */
    fun spiFlashMd5(offset: Int, size: Int): String {
        val b = ByteBuffer.allocate(16).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(offset).putInt(size).putInt(0).putInt(0)
        val r = command(CMD_SPI_FLASH_MD5, b.array(), 0, timeoutPerMb(MD5_MS_PER_MB, size), payloadLen = 32)
        return String(r.payload, Charsets.US_ASCII).lowercase()
    }

    // ------------------------------------------------------------------ plumbing

    private fun command(cmd: Int, data: ByteArray, chk: Int, timeoutMs: Int, payloadLen: Int = 0): Reply {
        discardPending()
        send(cmd, data, chk)
        return await(cmd, payloadLen, timeoutMs)
    }

    private fun send(cmd: Int, data: ByteArray, chk: Int) {
        val b = ByteBuffer.allocate(8 + data.size).order(ByteOrder.LITTLE_ENDIAN)
        b.put(0).put(cmd.toByte()).putShort(data.size.toShort()).putInt(chk).put(data)
        try {
            port.write(Slip.encode(b.array()))
        } catch (e: IOException) {
            throw FlashException("The USB link to the unit failed while sending: ${e.message}", e)
        }
    }

    /** Waits for the reply to [cmd]; frames for other commands (late SYNC echoes) are skipped. */
    private fun await(cmd: Int, payloadLen: Int, timeoutMs: Int): Reply {
        val start = System.nanoTime()
        var waited = 0
        while (true) {
            while (pending.isNotEmpty()) {
                val f = pending.removeFirst()
                if (f.size < 8 || f[0].toInt() != 1 || (f[1].toInt() and 0xFF) != cmd) continue
                return parse(cmd, f, payloadLen)
            }
            val wall = (System.nanoTime() - start) / 1_000_000
            if (waited >= timeoutMs || wall >= timeoutMs.toLong() * 2) throw FlashException("The unit did not answer ${name(cmd)} within ${timeoutMs / 1000.0} s.")
            val slice = minOf(READ_SLICE_MS, timeoutMs - waited)
            val got = try {
                port.read(slice)
            } catch (e: IOException) {
                throw FlashException("The USB link to the unit dropped: ${e.message}", e)
            }
            if (got.isEmpty()) waited += slice else pending.addAll(decoder.feed(got))
        }
    }

    private fun parse(cmd: Int, f: ByteArray, payloadLen: Int): Reply {
        val bb = ByteBuffer.wrap(f).order(ByteOrder.LITTLE_ENDIAN)
        val value = bb.getInt(4).toLong() and 0xFFFFFFFFL
        val data = f.copyOfRange(8, f.size)
        // The data field is the payload, then the status bytes. The S3 ROM sends four (status, error, 0, 0);
        // some loaders send two. Whatever follows the payload decides.
        val statusLen = data.size - payloadLen
        if (statusLen != 2 && statusLen != 4) throw FlashException("The unit's reply to ${name(cmd)} was ${data.size} bytes; expected the payload plus 2 or 4 status bytes.")
        val status = data[payloadLen].toInt() and 0xFF
        val error = data[payloadLen + 1].toInt() and 0xFF
        if (status != 0) throw FlashException("The unit refused ${name(cmd)}: ${errorText(error)} (code 0x${error.toString(16)}).")
        return Reply(value, data.copyOfRange(0, payloadLen))
    }

    private fun discardPending() {
        pending.clear()
    }

    /** Throws away anything already received (the ROM's boot banner, repeated SYNC answers). */
    fun discardInput() {
        pending.clear()
        repeat(40) {
            val got = try { port.read(10) } catch (e: IOException) { throw FlashException("The USB link to the unit dropped: ${e.message}", e) }
            if (got.isEmpty()) return
            decoder.feed(got)
        }
        pending.clear()
    }

    companion object {
        const val CMD_FLASH_BEGIN = 0x02
        const val CMD_FLASH_DATA = 0x03
        const val CMD_FLASH_END = 0x04
        const val CMD_SYNC = 0x08
        const val CMD_WRITE_REG = 0x09
        const val CMD_READ_REG = 0x0A
        const val CMD_SPI_SET_PARAMS = 0x0B
        const val CMD_SPI_ATTACH = 0x0D
        const val CMD_SPI_FLASH_MD5 = 0x13

        const val SYNC_TIMEOUT_MS = 100
        const val DEFAULT_TIMEOUT_MS = 3000
        const val READ_SLICE_MS = 50
        const val ERASE_MS_PER_MB = 30_000
        const val WRITE_MS_PER_MB = 40_000
        const val MD5_MS_PER_MB = 8_000

        /** The ROM's checksum: 0xEF XOR every data byte. */
        fun checksum(block: ByteArray): Int {
            var c = 0xEF
            for (b in block) c = c xor (b.toInt() and 0xFF)
            return c
        }

        fun timeoutPerMb(msPerMb: Int, bytes: Int): Int =
            maxOf(DEFAULT_TIMEOUT_MS.toLong(), msPerMb.toLong() * bytes / 1_000_000L).coerceAtMost(Int.MAX_VALUE.toLong()).toInt()

        private fun le32(v: Long): ByteArray = ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(v.toInt()).array()

        private fun name(cmd: Int) = when (cmd) {
            CMD_FLASH_BEGIN -> "FLASH_BEGIN"
            CMD_FLASH_DATA -> "FLASH_DATA"
            CMD_FLASH_END -> "FLASH_END"
            CMD_SYNC -> "SYNC"
            CMD_READ_REG -> "READ_REG"
            CMD_SPI_SET_PARAMS -> "SPI_SET_PARAMS"
            CMD_SPI_ATTACH -> "SPI_ATTACH"
            CMD_SPI_FLASH_MD5 -> "SPI_FLASH_MD5"
            else -> "command 0x${cmd.toString(16)}"
        }

        private fun errorText(code: Int) = when (code) {
            0x05 -> "invalid message"
            0x06 -> "failed to act on the command"
            0x07 -> "invalid checksum"
            0x08 -> "flash write failed"
            0x09 -> "flash read failed"
            0x0A -> "flash read length wrong"
            0x0B -> "decompression failed"
            else -> "error"
        }
    }
}
