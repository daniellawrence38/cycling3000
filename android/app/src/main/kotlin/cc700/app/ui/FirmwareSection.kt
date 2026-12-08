package cc700.app.ui

import android.app.Application
import android.content.Context
import android.hardware.usb.UsbManager
import android.net.Uri
import android.provider.OpenableColumns
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import androidx.lifecycle.viewmodel.compose.viewModel
import cc700.app.graph
import cc700.app.usb.UsbCdcPort
import cc700.app.usb.UsbPermission
import cc700.sync.flash.FlashException
import cc700.sync.flash.FlashProgress
import cc700.sync.flash.Flasher
import cc700.sync.flash.FwBuild
import cc700.sync.flash.GitHubBuilds
import cc700.sync.flash.GitHubException
import cc700.sync.flash.ImageCheck
import cc700.sync.flash.ImageRefused
import cc700.sync.flash.ImageReport
import cc700.sync.flash.OTA1_SIZE_BYTES
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.IOException
import java.time.Duration
import java.time.Instant
import java.util.Locale
import kotlin.coroutines.coroutineContext

/** What the Firmware section shows. */
data class FirmwareUi(
    val fileName: String? = null,
    val image: ByteArray? = null,
    val report: ImageReport? = null,
    /** Why the picked file was refused, or why the last flash failed. */
    val problem: String? = null,
    val progress: FlashProgress? = null,
    val doneMessage: String? = null,
    /** The latest CI builds from GitHub, newest first, as last fetched. */
    val builds: List<FwBuild> = emptyList(),
    val listing: Boolean = false,
    /** The id of the build being downloaded. */
    val downloading: Long? = null,
    /** Why the build list or a build download failed. */
    val buildsProblem: String? = null,
) {
    val running get() = progress != null
    val busy get() = running || listing || downloading != null
}

/**
 * Flashes a firmware image to the unit's ota_1 over USB-OTG. The work is in `cc700.sync.flash`; this class
 * finds the USB device, asks permission, and runs the flash off the main thread.
 */
class FirmwareModel(private val app: Application) : AndroidViewModel(app) {
    private val _ui = MutableStateFlow(FirmwareUi())
    val ui: StateFlow<FirmwareUi> = _ui.asStateFlow()
    private var job: Job? = null

    fun pick(uri: Uri) {
        if (_ui.value.running) return
        viewModelScope.launch {
            val name = withContext(Dispatchers.IO) { displayName(uri) }
            try {
                val bytes = withContext(Dispatchers.IO) {
                    // One byte more than ota_1 holds is enough to know it is too big without reading a huge file.
                    app.contentResolver.openInputStream(uri)?.use { readUpTo(it, OTA1_SIZE_BYTES + 1) }
                        ?: throw IOException("Could not open the file.")
                }
                loaded(name, bytes, ImageCheck.check(bytes), null)
            } catch (e: ImageRefused) {
                loaded(name, null, null, e.message)
            } catch (e: IOException) {
                loaded(name, null, null, "Could not read the file: ${e.message}")
            }
        }
    }

    /** Replaces whatever image was loaded; the build list stays. */
    private fun loaded(name: String, image: ByteArray?, report: ImageReport?, problem: String?) {
        _ui.update {
            it.copy(fileName = name, image = image, report = report, problem = problem, doneMessage = null, buildsProblem = null, downloading = null)
        }
    }

    /** Fetches the list of recent CI builds from GitHub. */
    fun refreshBuilds() {
        if (_ui.value.busy) return
        _ui.update { it.copy(listing = true, buildsProblem = null) }
        viewModelScope.launch {
            try {
                val g = app.graph
                val list = withContext(Dispatchers.IO) { GitHubBuilds(g.http, { g.githubKey.get() }).list(MAX_BUILDS) }
                _ui.update { it.copy(builds = list, listing = false) }
            } catch (e: GitHubException) {
                _ui.update { it.copy(builds = emptyList(), listing = false, buildsProblem = e.message) }
            }
        }
    }

    /** Downloads [build], checks it, and loads it as if it had been picked from a file. */
    fun fetchBuild(build: FwBuild) {
        if (_ui.value.busy) return
        _ui.update { it.copy(downloading = build.id, buildsProblem = null) }
        viewModelScope.launch {
            try {
                val g = app.graph
                val d = withContext(Dispatchers.IO) { GitHubBuilds(g.http, { g.githubKey.get() }).download(build, OTA1_SIZE_BYTES.toLong()) }
                loaded("GitHub · ${build.branch.ifEmpty { "?" }} · ${build.shortSha}", d.image, ImageCheck.check(d.image), null)
            } catch (e: GitHubException) {
                _ui.update { it.copy(downloading = null, buildsProblem = e.message) }
            } catch (e: ImageRefused) {
                _ui.update { it.copy(downloading = null, buildsProblem = e.message) }
            }
        }
    }

    /** The file's name as the picker shows it; the URI's last segment is only a document ID (msf:1000019675). */
    private fun displayName(uri: Uri): String =
        try {
            app.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                if (c.moveToFirst() && !c.isNull(0)) c.getString(0) else null
            }
        } catch (e: RuntimeException) {
            null
        } ?: uri.lastPathSegment?.substringAfterLast('/') ?: "app.bin"

    fun clear() {
        if (!_ui.value.running) _ui.update { it.copy(fileName = null, image = null, report = null, problem = null, doneMessage = null, buildsProblem = null) }
    }

    fun cancel() { job?.cancel() }

    fun flash() {
        val cur = _ui.value
        val image = cur.image ?: return
        if (cur.running) return
        _ui.value = cur.copy(problem = null, doneMessage = null, progress = FlashProgress(FlashProgress.Phase.CHECKING))
        job = viewModelScope.launch {
            try {
                val manager = app.getSystemService(Context.USB_SERVICE) as UsbManager
                val device = UsbCdcPort.find(manager)
                    ?: throw FlashException("The unit's USB port was not found. Connect the phone to the unit's USB-C socket with a USB-C to USB-C cable. Some phones need \"OTG connection\" turned on in Settings first.")
                set(FlashProgress(FlashProgress.Phase.CHECKING))
                if (!UsbPermission.ensure(app, manager, device)) throw FlashException("USB access was not allowed. Try again and choose Allow when Android asks.")
                val result = withContext(Dispatchers.IO) {
                    val ctx = coroutineContext
                    UsbCdcPort.open(manager, device).use { port ->
                        Flasher(port, cancelled = { !ctx.isActive }).flash(image) { p -> set(p) }
                    }
                }
                _ui.value = _ui.value.copy(
                    progress = null,
                    doneMessage = "Written to ota_1 and checked (${result.report.sizeBytes} bytes, MD5 ${result.md5.take(8)}). The unit is restarting. " +
                        "If it still starts the stock firmware, that is expected until otadata is switched on the PC (flash_app.ps1).",
                )
            } catch (e: FlashException) {
                _ui.value = _ui.value.copy(progress = null, problem = e.message)
            } catch (e: kotlinx.coroutines.CancellationException) {
                _ui.value = _ui.value.copy(progress = null, problem = "Stopped. ota_1 may be partly written; the unit does not start it unless it has been switched to ota_1.")
                throw e
            } catch (e: IOException) {
                _ui.value = _ui.value.copy(progress = null, problem = "The USB link to the unit failed: ${e.message}")
            } catch (e: SecurityException) {
                _ui.value = _ui.value.copy(progress = null, problem = "Android refused USB access: ${e.message}")
            }
        }
    }

    private fun set(p: FlashProgress) { _ui.update { it.copy(progress = p) } }

    private companion object { const val MAX_BUILDS = 5 }

    /** Reads at most [limit] bytes (InputStream.readNBytes needs Android 13). */
    private fun readUpTo(input: java.io.InputStream, limit: Int): ByteArray {
        val out = java.io.ByteArrayOutputStream()
        val buf = ByteArray(64 * 1024)
        while (out.size() < limit) {
            val n = input.read(buf, 0, minOf(buf.size, limit - out.size()))
            if (n < 0) break
            out.write(buf, 0, n)
        }
        return out.toByteArray()
    }
}

/** Unit tab, Firmware: pick app.bin, see what it is, confirm, flash. */
@Composable
fun FirmwareSection() {
    val model: FirmwareModel = viewModel()
    val ui by model.ui.collectAsState()
    var confirm by remember { mutableStateOf(false) }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri -> uri?.let { model.pick(it) } }

    CcCard(accentColor = if (ui.problem != null) Tok.bad else if (ui.doneMessage != null) Tok.ok else null) {
        Text("Flash firmware from this phone", style = MaterialTheme.typography.titleMedium, color = Tok.text)
        Spacer(Modifier.height(4.dp))
        Text(
            "Writes a custom firmware image (app.bin) to the unit's ota_1 slot over a USB-C to USB-C cable. It never touches the " +
                "stock firmware, the bootloader, the partition table or the unit's settings. If the unit is still set to start the stock " +
                "firmware, the new image is stored but not started; switching that is done on the PC with flash_app.ps1. " +
                "Some phones (Oppo, OnePlus, Realme) need \"OTG connection\" turned on in Settings first.",
            style = MaterialTheme.typography.bodySmall,
            color = Tok.muted,
        )
        Spacer(Modifier.height(10.dp))

        Text("Latest builds from GitHub", style = MaterialTheme.typography.titleSmall, color = Tok.text)
        Spacer(Modifier.height(4.dp))
        ui.builds.forEach { b ->
            Row(
                Modifier
                    .fillMaxWidth()
                    .clickable(enabled = !ui.busy) { model.fetchBuild(b) }
                    .padding(vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Text("${b.branch.ifEmpty { "?" }} · ${b.shortSha}", style = MaterialTheme.typography.bodyMedium, color = Tok.text)
                    Text("${ageText(b.created)} · ${sizeText(b.sizeInBytes)}", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                }
                if (ui.downloading == b.id) LinearProgressIndicator(modifier = Modifier.width(48.dp), color = Tok.route, trackColor = Tok.divider)
            }
        }
        if (ui.listing) {
            LinearProgressIndicator(modifier = Modifier.fillMaxWidth(), color = Tok.route, trackColor = Tok.divider)
            Spacer(Modifier.height(6.dp))
        }
        ui.buildsProblem?.let {
            Text(it, style = MaterialTheme.typography.bodySmall, color = Tok.bad)
            Spacer(Modifier.height(6.dp))
        }
        OutlinedButton(onClick = { model.refreshBuilds() }, enabled = !ui.busy, modifier = Modifier.fillMaxWidth()) {
            Text(if (ui.builds.isEmpty()) "Refresh" else "Refresh builds")
        }
        Spacer(Modifier.height(12.dp))

        ui.report?.let { r ->
            Text(ui.fileName ?: "app.bin", style = MaterialTheme.typography.titleSmall, color = Tok.text)
            Spacer(Modifier.height(4.dp))
            FwLine("Size", "${r.sizeBytes} bytes (${r.percentOfOta1} % of ota_1)")
            FwLine("Version", r.versionStamp.ifEmpty { "none" })
            FwLine("Built", r.builtAt)
            FwLine("SHA-256", "${r.sha256Prefix}…")
            if (r.dirty) {
                Spacer(Modifier.height(4.dp))
                Text("Built from uncommitted changes, so its version stamp will not identify the source.", style = MaterialTheme.typography.bodySmall, color = Tok.warn)
            }
            Spacer(Modifier.height(8.dp))
        }

        ui.problem?.let {
            Text(it, style = MaterialTheme.typography.bodySmall, color = Tok.bad)
            Spacer(Modifier.height(8.dp))
        }
        ui.doneMessage?.let {
            Text(it, style = MaterialTheme.typography.bodySmall, color = Tok.ok)
            Spacer(Modifier.height(8.dp))
        }

        ui.progress?.let { p ->
            val frac = if (p.phase == FlashProgress.Phase.WRITING && p.total > 0) p.done.toFloat() / p.total else null
            Text(
                if (frac != null) "${p.phase.text}: ${p.done} of ${p.total} blocks" else p.phase.text + "…",
                style = MaterialTheme.typography.bodySmall,
                color = Tok.text,
            )
            Spacer(Modifier.height(6.dp))
            if (frac != null) LinearProgressIndicator(progress = { frac }, modifier = Modifier.fillMaxWidth(), color = Tok.route, trackColor = Tok.divider)
            else LinearProgressIndicator(modifier = Modifier.fillMaxWidth(), color = Tok.route, trackColor = Tok.divider)
            Spacer(Modifier.height(10.dp))
            OutlinedButton(onClick = { model.cancel() }, modifier = Modifier.fillMaxWidth()) { Text("Stop") }
        }

        if (!ui.busy) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                OutlinedButton(onClick = { pick.launch(arrayOf("*/*")) }, modifier = Modifier.weight(1f)) {
                    Text(if (ui.image == null) "Choose file" else "Choose another file")
                }
                if (ui.image != null) {
                    Spacer(Modifier.width(8.dp))
                    Button(onClick = { confirm = true }, modifier = Modifier.weight(1f)) { Text("Flash to ota_1") }
                }
            }
        }
    }

    if (confirm) {
        var typed by remember { mutableStateOf("") }
        AlertDialog(
            onDismissRequest = { confirm = false },
            containerColor = Tok.panel,
            titleContentColor = Tok.text,
            textContentColor = Tok.muted,
            title = { Text("Flash to ota_1?", style = MaterialTheme.typography.titleLarge) },
            text = {
                Column {
                    Text(
                        "Connect the cable between the phone and the unit's USB-C socket. The unit's screen goes dark while it is in download " +
                            "mode and it restarts afterwards. Type yes to continue.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                    Spacer(Modifier.height(10.dp))
                    OutlinedTextField(
                        value = typed,
                        onValueChange = { typed = it.take(8) },
                        label = { Text("Type yes") },
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Text),
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            },
            confirmButton = {
                Button(onClick = { confirm = false; model.flash() }, enabled = typed.trim().equals("yes", ignoreCase = true)) { Text("Flash") }
            },
            dismissButton = { TextButton(onClick = { confirm = false }) { Text("Cancel") } },
        )
    }
}

@Composable
private fun FwLine(label: String, value: String) {
    Row(Modifier.fillMaxWidth()) {
        Text(label, style = MaterialTheme.typography.bodySmall, color = Tok.muted, modifier = Modifier.width(72.dp))
        Text(value, style = MaterialTheme.typography.bodySmall, color = Tok.text)
    }
}

/** "2 h ago" style age of [t]; empty when the time is unknown. */
private fun ageText(t: Instant?): String {
    if (t == null) return ""
    val m = Duration.between(t, Instant.now()).toMinutes().coerceAtLeast(0)
    return when {
        m < 60 -> "$m min ago"
        m < 48 * 60 -> "${m / 60} h ago"
        else -> "${m / (24 * 60)} d ago"
    }
}

private fun sizeText(bytes: Long): String = String.format(Locale.US, "%.2f MB", bytes / 1_000_000.0)
