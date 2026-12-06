package cc700

import cc700.link.LinkClient
import cc700.link.LinkException
import cc700.link.LinkTransport
import cc700.link.Op
import cc700.link.Reassembler
import cc700.link.Status
import cc700.link.fragment
import cc700.util.ByteBuf
import cc700.util.ByteReader
import cc700.util.crc32
import org.junit.jupiter.api.Assertions.assertArrayEquals
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.assertThrows

class RideFetchRetryTest {

    private class MockRideTransport(
        private val rideBytes: ByteArray,
        private val dropFirstPacketAbove: Int,
        private val notFound: Boolean = false,
        private val advanceClock: (Long) -> Unit,
    ) : LinkTransport {
        override val mtu = 247
        private val rx = Reassembler()
        private val inbox = ArrayDeque<ByteArray>()
        val requestedLengths = mutableListOf<Int>()

        override fun send(packet: ByteArray) {
            val msg = rx.feed(packet, 0L) ?: return
            val op = msg[0].toInt() and 0xFF
            val req = msg[1].toInt() and 0xFF
            val r = ByteReader(msg.copyOfRange(2, msg.size))
            when (op) {
                Op.RIDE_OPEN -> {
                    r.u32()
                    val resp = if (notFound) {
                        byteArrayOf((op or 0x80).toByte(), req.toByte(), Status.NOT_FOUND.toByte())
                    } else {
                        ByteBuf()
                            .u8(op or 0x80).u8(req).u8(Status.OK)
                            .u32(rideBytes.size.toLong()).u32(crc32(rideBytes))
                            .toByteArray()
                    }
                    inbox.addAll(fragment(resp, mtu - 4))
                }
                Op.RIDE_READ -> {
                    r.u32()
                    val off = r.u32().toInt()
                    val len = r.u16()
                    requestedLengths += len
                    if (notFound) {
                        inbox += byteArrayOf((0x80 or 0x40).toByte(), (op or 0x80).toByte(), req.toByte(), Status.NOT_FOUND.toByte())
                        return
                    }
                    val end = minOf(rideBytes.size, off + len)
                    val resp = ByteBuf()
                        .u8(op or 0x80).u8(req).u8(Status.OK)
                        .bytes(rideBytes.copyOfRange(off, end))
                        .toByteArray()
                    val pkts = fragment(resp, mtu - 4)
                    if (len > dropFirstPacketAbove && pkts.size > 1) {
                        // Simulate a dropped packet in a large notification burst (e.g. NimBLE mbuf exhaustion).
                        pkts.drop(1).forEach { inbox.addLast(it) }
                    } else {
                        pkts.forEach { inbox.addLast(it) }
                    }
                }
            }
        }

        override fun receive(timeoutMs: Long): ByteArray? {
            if (inbox.isNotEmpty()) return inbox.removeFirst()
            advanceClock(timeoutMs)
            return null
        }
    }

    @Test
    fun rideFetchHalvesChunkAndRetriesAfterBurstTimeout() {
        val ride = ByteArray(2500) { i -> ((i * 37 + 13) and 0xFF).toByte() }
        var now = 0L
        val transport = MockRideTransport(rideBytes = ride, dropFirstPacketAbove = 480) { dt -> now += dt }
        val client = LinkClient(transport, clock = { now })

        val fetched = client.rideFetch(1793000000L)

        assertArrayEquals(ride, fetched)
        // First attempt at 960 times out, halves to 480, and succeeds for the rest of the ride.
        assertEquals(960, transport.requestedLengths.first())
        assertTrue(transport.requestedLengths.drop(1).all { it == 480 })
    }

    @Test
    fun rideFetchFailsImmediatelyOnNotFoundWithoutRetrying() {
        val ride = ByteArray(100)
        var now = 0L
        val transport = MockRideTransport(rideBytes = ride, dropFirstPacketAbove = 480, notFound = true) { dt -> now += dt }
        val client = LinkClient(transport, clock = { now })

        val err = assertThrows<LinkException> { client.rideFetch(42L) }
        assertEquals(Status.NOT_FOUND, err.status)
        assertTrue(transport.requestedLengths.isEmpty())
    }
}
