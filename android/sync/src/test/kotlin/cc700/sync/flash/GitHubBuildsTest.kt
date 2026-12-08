package cc700.sync.flash

import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okio.Buffer
import org.junit.jupiter.api.AfterEach
import org.junit.jupiter.api.Assertions.assertArrayEquals
import org.junit.jupiter.api.Assertions.assertEquals
import org.junit.jupiter.api.Assertions.assertFalse
import org.junit.jupiter.api.Assertions.assertNull
import org.junit.jupiter.api.Assertions.assertTrue
import org.junit.jupiter.api.BeforeEach
import org.junit.jupiter.api.Test
import org.junit.jupiter.api.assertThrows
import java.io.ByteArrayOutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class GitHubBuildsTest {
    private val fakeToken = "test-token-ZZ9"
    private val sha = "abcdef0123456789abcdef0123456789abcdef01"
    private val short = "abcdef0"
    private lateinit var server: MockWebServer
    private lateinit var other: MockWebServer
    private var token: String? = fakeToken

    @BeforeEach fun up() { server = MockWebServer().also { it.start() }; other = MockWebServer().also { it.start() } }
    @AfterEach fun down() { server.shutdown(); other.shutdown() }

    private fun builds() = GitHubBuilds(OkHttpClient(), { token }, server.url("/").toString().trimEnd('/'))

    private fun image(stamp: String = "abcdef0", size: Int = 5001, chip: Int = 9): ByteArray {
        val b = ByteArray(size) { ((it * 31 + 7) and 0xFF).toByte() }
        b[0] = 0xE9.toByte(); b[12] = chip.toByte(); b[13] = 0
        fun put(off: Int, s: String, len: Int) { for (i in 0 until len) b[off + i] = if (i < s.length) s[i].code.toByte() else 0 }
        put(48, stamp, 32); put(112, "12:34:56", 16); put(128, "Dec  7 2026", 16)
        return b
    }

    private fun info(sha: String = this.sha, short: String = this.short) =
        """{"sha":"$sha","short":"$short","branch":"main","run":42,"built":"2026-12-08T01:02:03Z"}"""

    private fun zip(vararg files: Pair<String, ByteArray>): ByteArray {
        val out = ByteArrayOutputStream()
        ZipOutputStream(out).use { z -> for ((n, d) in files) { z.putNextEntry(ZipEntry(n)); z.write(d); z.closeEntry() } }
        return out.toByteArray()
    }

    private fun good(img: ByteArray = image(), inf: String = info()) = zip("app.bin" to img, "build-info.json" to inf.toByteArray())

    private fun artifact(id: Int, created: String, expired: Boolean = false, branch: String = "main", headSha: String = sha) =
        """{"id":$id,"name":"cc700-fw","size_in_bytes":1234,"expired":$expired,"created_at":"$created",
        "archive_download_url":"${server.url("/repos/daniellawrence38/cycling3000/actions/artifacts/$id/zip")}",
        "workflow_run":{"id":9,"head_branch":"$branch","head_sha":"$headSha"}}"""

    private fun listBody(vararg a: String) = """{"total_count":${a.size},"artifacts":[${a.joinToString(",")}]}"""

    private fun build(id: Long = 7, headSha: String = sha) = FwBuild(
        id, 100, "2026-12-08T01:00:00Z", "main", headSha,
        server.url("/repos/daniellawrence38/cycling3000/actions/artifacts/$id/zip").toString(),
    )

    private fun zipResponse(bytes: ByteArray) = MockResponse().setBody(Buffer().write(bytes))

    @Test fun listParsesSortsAndDropsExpired() {
        server.enqueue(MockResponse().setBody(listBody(
            artifact(1, "2026-12-01T10:00:00Z", branch = "old"),
            artifact(3, "2026-12-07T10:00:00Z", branch = "new"),
            artifact(2, "2026-12-05T10:00:00Z", expired = true, branch = "gone"),
            artifact(4, "2026-12-06T10:00:00Z", branch = "mid"),
        )))
        val got = builds().list()
        assertEquals(listOf(3L, 4L, 1L), got.map { it.id })
        assertEquals(listOf("new", "mid", "old"), got.map { it.branch })
        assertEquals(sha, got[0].sha)
        assertEquals(short, got[0].shortSha)
        assertEquals(1234L, got[0].sizeInBytes)
        assertTrue(got[0].downloadUrl.endsWith("/artifacts/3/zip"))
        assertEquals(2, builds().also { server.enqueue(MockResponse().setBody(listBody(artifact(1, "2026-12-01T10:00:00Z"), artifact(2, "2026-12-02T10:00:00Z"), artifact(3, "2026-12-03T10:00:00Z")))) }.list(limit = 2).size)
    }

    @Test fun listSendsTheRightRequest() {
        server.enqueue(MockResponse().setBody(listBody(artifact(1, "2026-12-01T10:00:00Z"))))
        builds().list()
        val r = server.takeRequest()
        assertEquals("/repos/daniellawrence38/cycling3000/actions/artifacts?name=cc700-fw&per_page=30", r.path)
        assertEquals("Bearer $fakeToken", r.getHeader("Authorization"))
        assertEquals("application/vnd.github+json", r.getHeader("Accept"))
        assertEquals("2022-11-28", r.getHeader("X-GitHub-Api-Version"))
        assertEquals("cc700-app", r.getHeader("User-Agent"))
    }

    @Test fun noBuildsIsAClearError() {
        server.enqueue(MockResponse().setBody(listBody(artifact(1, "2026-12-01T10:00:00Z", expired = true))))
        val e = assertThrows<GitHubException> { builds().list() }
        assertTrue(e.message!!.startsWith("No firmware builds"))
    }

    @Test fun downloadHappyPath() {
        val img = image()
        server.enqueue(zipResponse(good(img)))
        val d = builds().download(build(), 8_192_000)
        assertArrayEquals(img, d.image)
        assertEquals(sha, d.info.sha)
        assertEquals(short, d.info.short)
        assertEquals("main", d.info.branch)
        assertEquals(42L, d.info.run)
        assertEquals("Bearer $fakeToken", server.takeRequest().getHeader("Authorization"))
    }

    @Test fun redirectIsFollowedWithoutTheToken() {
        val img = image()
        server.enqueue(MockResponse().setResponseCode(302).setHeader("Location", other.url("/storage/blob?sig=abc").toString()))
        other.enqueue(zipResponse(good(img)))
        val d = builds().download(build(), 8_192_000)
        assertArrayEquals(img, d.image)
        assertEquals("Bearer $fakeToken", server.takeRequest().getHeader("Authorization"))
        val second = other.takeRequest()
        assertNull(second.getHeader("Authorization"))
        assertEquals("/storage/blob?sig=abc", second.path)
    }

    @Test fun redirectBackToSameHostAlsoDropsTheToken() {
        server.enqueue(MockResponse().setResponseCode(302).setHeader("Location", server.url("/elsewhere").toString()))
        server.enqueue(zipResponse(good()))
        builds().download(build(), 8_192_000)
        assertEquals("Bearer $fakeToken", server.takeRequest().getHeader("Authorization"))
        assertNull(server.takeRequest().getHeader("Authorization"))
    }

    @Test fun shaMismatchWithTheArtifactIsRefused() {
        val other40 = "1".repeat(40)
        server.enqueue(zipResponse(good(inf = info(sha = other40, short = "1111111"))))
        val e = assertThrows<GitHubException> { builds().download(build(), 8_192_000) }
        assertTrue(e.message!!.contains("does not match the commit"), e.message)
    }

    @Test fun stampMismatchIsRefused() {
        server.enqueue(zipResponse(good(img = image(stamp = "9999999"))))
        val e = assertThrows<GitHubException> { builds().download(build(), 8_192_000) }
        assertTrue(e.message!!.contains("version stamp"), e.message)
    }

    @Test fun badImageIsRefused() {
        server.enqueue(zipResponse(good(img = image(chip = 5))))
        val e = assertThrows<GitHubException> { builds().download(build(), 8_192_000) }
        assertTrue(e.message!!.contains("refused"), e.message)
    }

    @Test fun missingFilesAreRefused() {
        server.enqueue(zipResponse(zip("build-info.json" to info().toByteArray())))
        assertTrue(assertThrows<GitHubException> { builds().download(build(), 8_192_000) }.message!!.contains("no app.bin"))
        server.enqueue(zipResponse(zip("app.bin" to image())))
        assertTrue(assertThrows<GitHubException> { builds().download(build(), 8_192_000) }.message!!.contains("no build-info.json"))
        server.enqueue(zipResponse("not a zip at all".toByteArray()))
        assertThrows<GitHubException> { builds().download(build(), 8_192_000) }
    }

    @Test fun oversizeIsRefused() {
        server.enqueue(zipResponse(good(img = image(size = 6000))))
        assertTrue(assertThrows<GitHubException> { builds().download(build(), 5000) }.message!!.contains("larger"))
        // A zip over 10 MB is refused without being unpacked (incompressible filler so the zip itself is big).
        val big = ByteArray(10 * 1024 * 1024 + 10).also { java.util.Random(1).nextBytes(it) }
        server.enqueue(zipResponse(zip("app.bin" to big)))
        assertTrue(assertThrows<GitHubException> { builds().download(build(), 20_000_000) }.message!!.contains("10 MB"))
    }

    @Test fun downloadUrlOutsideTheApiHostIsRefusedWithoutSendingTheToken() {
        val b = FwBuild(1, 1, "2026-12-08T01:00:00Z", "main", sha, other.url("/x").toString())
        assertThrows<GitHubException> { builds().download(b, 8_192_000) }
        assertEquals(0, other.requestCount)
    }

    @Test fun httpErrorsHaveClearMessages() {
        for ((code, text) in listOf(401 to "may have expired", 403 to "needs Actions: read on cycling3000", 404 to "needs Actions: read on cycling3000")) {
            server.enqueue(MockResponse().setResponseCode(code))
            assertTrue(assertThrows<GitHubException> { builds().list() }.message!!.contains(text), "list $code")
            server.enqueue(MockResponse().setResponseCode(code))
            assertTrue(assertThrows<GitHubException> { builds().download(build(), 8_192_000) }.message!!.contains(text), "download $code")
        }
    }

    @Test fun noTokenAsksForOneAndSendsNothing() {
        token = null
        assertEquals("Add a GitHub token in Settings.", assertThrows<GitHubException> { builds().list() }.message)
        token = "  "
        assertEquals("Add a GitHub token in Settings.", assertThrows<GitHubException> { builds().download(build(), 1) }.message)
        assertEquals(0, server.requestCount)
    }

    @Test fun networkFailureIsPlain() {
        val b = builds()
        server.shutdown()
        assertTrue(assertThrows<GitHubException> { b.list() }.message!!.contains("Could not reach GitHub"))
    }

    @Test fun theTokenNeverAppearsInAnyMessage() {
        val msgs = mutableListOf<String>()
        fun grab(f: () -> Unit) { try { f() } catch (e: GitHubException) { msgs += e.message!!; assertNull(e.cause) } }
        for (code in listOf(401, 403, 404, 410, 500)) {
            server.enqueue(MockResponse().setResponseCode(code)); grab { builds().list() }
            server.enqueue(MockResponse().setResponseCode(code)); grab { builds().download(build(), 1) }
        }
        server.enqueue(MockResponse().setBody("{}")); grab { builds().list() }
        server.enqueue(zipResponse(good(inf = info(sha = "2".repeat(40))))); grab { builds().download(build(), 8_192_000) }
        token = "bad token\nwith newline"
        grab { builds().list() }
        assertTrue(msgs.size >= 12)
        for (m in msgs) { assertFalse(m.contains(fakeToken)); assertFalse(m.contains("test-token")); assertFalse(m.contains("newline")) }
    }

    @Test fun flashCodeStillHasNoNewAddressLiterals() {
        // GitHubBuilds.kt lives in the flash package, which the address-literal test scans; keep it clean here too.
        val f = java.io.File(System.getProperty("cc700.root"), "android/sync/src/main/kotlin/cc700/sync/flash/GitHubBuilds.kt")
        assertTrue(Regex("0x[0-9A-Fa-f]{5,}").findAll(f.readText()).none())
    }
}
