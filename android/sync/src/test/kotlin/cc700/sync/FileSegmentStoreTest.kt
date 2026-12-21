package cc700.sync

import cc700.route.Pt
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.io.TempDir
import java.io.File

class FileSegmentStoreTest {
    @Test fun survivesAReopenAndSkipsADamagedFile(@TempDir dir: File) {
        val a = SegmentRecord("a", 1, "Hill \"one\"", listOf(Pt(-320000000, 1160000000), Pt(-319990000, 1160000000)),
            listOf(100, -20), 111, 4, -36, 5, rides = mapOf(7L to 9L, 8L to 0L), bestTimesDs = listOf(0, 300),
            bestDate = 9, bestRideId = 7, keepOnUnit = false, deleted = true, sentId = "00ff")
        val b = SegmentRecord("b", 2, "Flat", a.points, null, 111, 0, 0, 6)
        val store = FileSegmentStore(dir)
        store.put(a)
        store.put(b)
        store.setProcessed(7, 0)
        store.setProcessed(8, 3600)
        File(dir, "c.seg.json").writeText("{\"key\":")
        val again = FileSegmentStore(dir)
        assertEquals(listOf(a, b), again.all())
        assertEquals(mapOf(7L to 0L, 8L to 3600L), again.processed())
        again.delete("b")
        assertEquals(listOf(a), FileSegmentStore(dir).all())
        assertEquals(emptyList<String>(), dir.list()!!.filter { it.endsWith(".tmp") })
    }
}
