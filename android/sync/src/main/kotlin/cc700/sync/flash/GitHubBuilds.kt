package cc700.sync.flash

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.longOrNull
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.time.Instant
import java.util.zip.ZipException
import java.util.zip.ZipInputStream

/** One firmware build the CI workflow uploaded, as the Actions artifact list describes it. */
class FwBuild(
    val id: Long,
    val sizeInBytes: Long,
    /** ISO-8601 UTC, as GitHub wrote it. */
    val createdAt: String,
    val branch: String,
    /** The full commit sha of the workflow run that built it. */
    val sha: String,
    val downloadUrl: String,
) {
    val shortSha: String get() = sha.take(7)
    val created: Instant? get() = runCatching { Instant.parse(createdAt) }.getOrNull()
}

/** `build-info.json` from inside the artifact. */
class BuildInfo(val sha: String, val short: String, val branch: String, val run: Long, val built: String)

/** A downloaded, cross-checked build. [image] has passed [ImageCheck]. */
class FwDownload(val image: ByteArray, val info: BuildInfo)

/** Something went wrong fetching a build. [message] is for the rider and never contains the token. */
class GitHubException(message: String) : Exception(message)

/**
 * Lists and downloads the firmware builds that the GitHub Actions workflow uploads as the artifact `cc700-fw`
 * (`app.bin` and `build-info.json` at the zip root). The repository is private, so every request carries a
 * fine-grained token with Actions: read; [token] is called for each request and the value is kept nowhere.
 * The token is sent only to [baseUrl]: the download is redirected by GitHub to a storage host, and the redirect
 * is followed here by hand, without the Authorization header.
 *
 * Blocking; run it off the main thread.
 */
class GitHubBuilds(
    client: OkHttpClient,
    private val token: () -> String?,
    baseUrl: String = "https://api.github.com",
    private val owner: String = "daniellawrence38",
    private val repo: String = "cycling3000",
) {
    private val http = client.newBuilder().followRedirects(false).followSslRedirects(false).build()
    private val json = Json { ignoreUnknownKeys = true }
    private val base = baseUrl.trimEnd('/')

    fun list(limit: Int = 10): List<FwBuild> {
        val url = "$base/repos/$owner/$repo/actions/artifacts?name=$ARTIFACT_NAME&per_page=30"
        val text = fetch(url, withAuth = true).use { r ->
            if (r.code != 200) throw failure(r.code)
            try { r.body!!.string() } catch (e: IOException) { throw network() }
        }
        val root = runCatching { json.parseToJsonElement(text) as JsonObject }.getOrNull()
            ?: throw GitHubException("GitHub's answer could not be read.")
        val items = root["artifacts"] as? JsonArray ?: throw GitHubException("GitHub's answer could not be read.")
        val builds = items.mapNotNull { it as? JsonObject }
            .filter { (it["expired"] as? JsonPrimitive)?.booleanOrNull != true }
            .mapNotNull { a ->
                val run = a["workflow_run"] as? JsonObject
                val sha = str(run, "head_sha")
                val id = (a["id"] as? JsonPrimitive)?.longOrNull
                val dl = str(a, "archive_download_url")
                val created = str(a, "created_at")
                if (id == null || sha.isEmpty() || dl.isEmpty() || created.isEmpty()) null
                else FwBuild(id, (a["size_in_bytes"] as? JsonPrimitive)?.longOrNull ?: 0L, created, str(run, "head_branch"), sha, dl)
            }
            .sortedByDescending { it.created ?: Instant.EPOCH }
            .take(limit)
        if (builds.isEmpty()) throw GitHubException("No firmware builds found. They are kept for 90 days; push to the repository to make a new one.")
        return builds
    }

    fun download(build: FwBuild, maxBytes: Long): FwDownload {
        if (!build.downloadUrl.startsWith("$base/")) throw GitHubException("That build's download address is not on GitHub's API. Refresh the list.")
        val zip = fetchFollowing(build.downloadUrl)
        var app: ByteArray? = null
        var infoBytes: ByteArray? = null
        try {
            ZipInputStream(ByteArrayInputStream(zip)).use { z ->
                while (true) {
                    val e = z.nextEntry ?: break
                    when (e.name) {
                        "app.bin" -> app = readCapped(z, maxBytes) ?: throw GitHubException("app.bin in the build is larger than $maxBytes bytes. Nothing was sent to the unit.")
                        "build-info.json" -> infoBytes = readCapped(z, MAX_INFO_BYTES) ?: throw GitHubException("build-info.json in the build is unreasonably large.")
                    }
                }
            }
        } catch (e: ZipException) {
            throw GitHubException("The downloaded build is not a readable zip file.")
        } catch (e: IOException) {
            throw GitHubException("The downloaded build is not a readable zip file.")
        }
        val image = app ?: throw GitHubException("The build has no app.bin in it.")
        val info = parseInfo(infoBytes ?: throw GitHubException("The build has no build-info.json in it."))
        if (!info.sha.equals(build.sha, ignoreCase = true)) {
            throw GitHubException("The build's recorded commit (${info.short}) does not match the commit GitHub says built it (${build.shortSha}). Not used.")
        }
        val report = try { ImageCheck.check(image) } catch (e: ImageRefused) { throw GitHubException("The build's app.bin was refused: ${e.message}") }
        if (info.short.isEmpty() || !report.versionStamp.startsWith(info.short)) {
            throw GitHubException("The firmware's version stamp (${report.versionStamp.ifEmpty { "none" }}) does not match the build (${info.short}). Not used.")
        }
        return FwDownload(image, info)
    }

    private fun parseInfo(bytes: ByteArray): BuildInfo {
        val o = runCatching { json.parseToJsonElement(String(bytes, Charsets.UTF_8)) as JsonObject }.getOrNull()
            ?: throw GitHubException("build-info.json in the build could not be read.")
        val sha = str(o, "sha")
        if (!SHA_RE.matches(sha)) throw GitHubException("build-info.json in the build has no valid commit sha.")
        return BuildInfo(sha, str(o, "short"), str(o, "branch"), (o["run"] as? JsonPrimitive)?.longOrNull ?: 0L, str(o, "built"))
    }

    /** Requests [url] with the token, then follows up to three redirects without it. Returns the body, at most [MAX_ZIP_BYTES]. */
    private fun fetchFollowing(url: String): ByteArray {
        var next = url
        var auth = true
        for (hop in 0..MAX_REDIRECTS) {
            val r = fetch(next, withAuth = auth)
            val code = r.code
            if (code in REDIRECT_CODES) {
                val loc = r.use { it.header("Location") } ?: throw GitHubException("GitHub's download redirect had no address.")
                val resolved = Request.Builder().url(next).build().url.resolve(loc)?.toString()
                    ?: throw GitHubException("GitHub's download redirect was not a usable address.")
                next = resolved
                auth = false
                continue
            }
            return r.use { resp ->
                if (resp.code != 200) throw failure(resp.code)
                val body = resp.body!!
                val len = body.contentLength()
                if (len > MAX_ZIP_BYTES) throw GitHubException("The download is larger than the 10 MB a firmware build should be. Not used.")
                try {
                    readCapped(body.byteStream(), MAX_ZIP_BYTES.toLong()) ?: throw GitHubException("The download is larger than the 10 MB a firmware build should be. Not used.")
                } catch (e: IOException) {
                    throw network()
                }
            }
        }
        throw GitHubException("GitHub's download redirected too many times.")
    }

    private fun fetch(url: String, withAuth: Boolean): Response {
        val b = Request.Builder().url(url)
            .header("Accept", "application/vnd.github+json")
            .header("X-GitHub-Api-Version", "2022-11-28")
            .header("User-Agent", "cc700-app")
        if (withAuth) {
            val t = token()?.trim().orEmpty()
            if (t.isEmpty()) throw GitHubException("Add a GitHub token in Settings.")
            // A character outside printable ASCII would make OkHttp reject the header with a message that quotes it.
            if (t.any { it.code !in 0x21..0x7E }) throw GitHubException("The saved GitHub token contains characters a token never has. Save it again in Settings.")
            b.header("Authorization", "Bearer $t")
        }
        return try { http.newCall(b.build()).execute() } catch (e: IOException) { throw network() }
    }

    private fun network() = GitHubException("Could not reach GitHub. Check the connection.")

    private fun failure(code: Int): GitHubException = GitHubException(
        when (code) {
            401 -> "GitHub refused the token: it may have expired."
            403, 404 -> "The token cannot see this repository's Actions; it needs Actions: read on $repo."
            410 -> "That build has expired. Refresh the list."
            else -> "GitHub answered with an error (HTTP $code)."
        },
    )

    private fun str(o: JsonObject?, key: String): String = (o?.get(key) as? JsonPrimitive)?.takeIf { it.isString }?.content.orEmpty()

    /** Reads all of [input], or null when it holds more than [limit] bytes. */
    private fun readCapped(input: InputStream, limit: Long): ByteArray? {
        val out = ByteArrayOutputStream()
        val buf = ByteArray(64 * 1024)
        while (true) {
            val n = input.read(buf)
            if (n < 0) break
            if (out.size() + n.toLong() > limit) return null
            out.write(buf, 0, n)
        }
        return out.toByteArray()
    }

    private companion object {
        const val ARTIFACT_NAME = "cc700-fw"
        const val MAX_ZIP_BYTES = 10 * 1024 * 1024
        const val MAX_INFO_BYTES = 64L * 1024
        const val MAX_REDIRECTS = 3
        val REDIRECT_CODES = setOf(301, 302, 303, 307, 308)
        val SHA_RE = Regex("[0-9a-fA-F]{40}")
    }
}
