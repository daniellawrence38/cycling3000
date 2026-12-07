package cc700.sync.flash

import java.io.ByteArrayOutputStream

/** SLIP framing as the ESP ROM bootloader uses it: 0xC0 delimits, 0xDB 0xDC stands for 0xC0, 0xDB 0xDD for 0xDB. */
internal object Slip {
    const val END = 0xC0
    const val ESC = 0xDB
    const val ESC_END = 0xDC
    const val ESC_ESC = 0xDD

    fun encode(payload: ByteArray): ByteArray {
        val out = ByteArrayOutputStream(payload.size + 16)
        out.write(END)
        for (b in payload) {
            when (b.toInt() and 0xFF) {
                END -> { out.write(ESC); out.write(ESC_END) }
                ESC -> { out.write(ESC); out.write(ESC_ESC) }
                else -> out.write(b.toInt())
            }
        }
        out.write(END)
        return out.toByteArray()
    }

    /**
     * Incremental decoder. Bytes outside a frame (the ROM prints a boot banner as plain text) are dropped.
     * A bad escape sequence discards the frame it is in.
     */
    class Decoder {
        private var inFrame = false
        private var escaped = false
        private var bad = false
        private var buf = ByteArrayOutputStream()

        /** Feeds [data]; returns each frame completed by it, in order. */
        fun feed(data: ByteArray): List<ByteArray> {
            val frames = mutableListOf<ByteArray>()
            for (raw in data) {
                val b = raw.toInt() and 0xFF
                if (!inFrame) {
                    if (b == END) start()
                    continue
                }
                if (b == END) {
                    if (buf.size() > 0 || escaped) {
                        if (!bad && !escaped) frames.add(buf.toByteArray())
                        inFrame = false
                    } else {
                        start() // back-to-back delimiters: still waiting for the frame's first byte
                    }
                    continue
                }
                if (escaped) {
                    escaped = false
                    when (b) {
                        ESC_END -> buf.write(END)
                        ESC_ESC -> buf.write(ESC)
                        else -> bad = true
                    }
                } else if (b == ESC) {
                    escaped = true
                } else {
                    buf.write(b)
                }
            }
            return frames
        }

        private fun start() {
            inFrame = true; escaped = false; bad = false; buf = ByteArrayOutputStream()
        }
    }
}
