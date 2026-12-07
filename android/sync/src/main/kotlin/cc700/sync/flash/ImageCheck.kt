package cc700.sync.flash

import java.security.MessageDigest
import kotlin.math.roundToInt

/** ota_1's size from the unit's partition table, the same figure `tools/fw/flash_app.ps1` uses. */
const val OTA1_SIZE_BYTES = 8_192_000

/** The image is not one this app will flash. [message] says why, in plain words. */
class ImageRefused(message: String) : Exception(message)

/** What [ImageCheck] read from an image, for the screen. */
class ImageReport(
    val sizeBytes: Int,
    val percentOfOta1: Int,
    val versionStamp: String,
    /** Build time then date as the firmware wrote them, e.g. "14:03:22 Dec  7 2026". */
    val builtAt: String,
    /** First 16 hex digits of the file's SHA-256. */
    val sha256Prefix: String,
    /** The stamp ends in "-dirty": built from uncommitted changes, so the stamp will not identify the source. */
    val dirty: Boolean,
)

/**
 * The offline checks of `tools/fw/flash_app.ps1`, plus the chip id from the image header. Nothing here touches
 * the unit. The version stamp, build time and build date are at bytes 48, 112 and 128 (the app descriptor that
 * follows the image header, one segment header and the first segment's start), read as NUL-padded ASCII.
 */
object ImageCheck {
    private const val MAGIC = 0xE9
    private const val CHIP_ID_OFFSET = 12
    private const val CHIP_ID_ESP32S3 = 9
    private const val STAMP_OFFSET = 48
    private const val STAMP_LEN = 32
    private const val TIME_OFFSET = 112
    private const val DATE_OFFSET = 128
    private const val DESC_FIELD_LEN = 16

    fun check(image: ByteArray): ImageReport {
        if (image.isEmpty() || (image[0].toInt() and 0xFF) != MAGIC) {
            throw ImageRefused("This file does not start with the ESP image marker (0xE9), so it is not a firmware image. Nothing was sent to the unit.")
        }
        if (image.size > OTA1_SIZE_BYTES) {
            throw ImageRefused("The image is ${image.size} bytes, more than the $OTA1_SIZE_BYTES bytes available in ota_1. Nothing was sent to the unit.")
        }
        if (image.size < DATE_OFFSET + DESC_FIELD_LEN) {
            throw ImageRefused("The file is only ${image.size} bytes, too short to be a firmware image. Nothing was sent to the unit.")
        }
        val chip = (image[CHIP_ID_OFFSET].toInt() and 0xFF) or ((image[CHIP_ID_OFFSET + 1].toInt() and 0xFF) shl 8)
        if (chip != CHIP_ID_ESP32S3) {
            throw ImageRefused("This image is built for chip id $chip, not the ESP32-S3 (id 9). Nothing was sent to the unit.")
        }
        val stamp = ascii(image, STAMP_OFFSET, STAMP_LEN)
        val built = ascii(image, TIME_OFFSET, DESC_FIELD_LEN) + " " + ascii(image, DATE_OFFSET, DESC_FIELD_LEN)
        val sha = MessageDigest.getInstance("SHA-256").digest(image).joinToString("") { "%02x".format(it) }.substring(0, 16)
        return ImageReport(
            sizeBytes = image.size,
            percentOfOta1 = (100.0 * image.size / OTA1_SIZE_BYTES).roundToInt(),
            versionStamp = stamp,
            builtAt = built,
            sha256Prefix = sha,
            dirty = stamp.endsWith("-dirty"),
        )
    }

    private fun ascii(b: ByteArray, off: Int, len: Int): String {
        var end = off
        while (end < off + len && b[end].toInt() != 0) end++
        return String(b, off, end - off, Charsets.US_ASCII)
    }
}
