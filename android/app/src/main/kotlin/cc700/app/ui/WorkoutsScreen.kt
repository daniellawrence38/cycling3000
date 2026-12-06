package cc700.app.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.link.ObjInfo
import cc700.sync.LocalWorkout
import cc700.sync.PreviewStep
import cc700.sync.WorkoutImport
import cc700.sync.importWorkout
import cc700.sync.previewSteps
import cc700.workout.Workout
import cc700.workout.decodeCw1

/**
 * Paste or pick a workout, validate it, show the preview or the readable error (brief 7.3).
 * Kept standalone with its testTags so ImportErrorsTest can drive it directly.
 */
@Composable
fun WorkoutImportPane(ftp: Int, initial: String = "", onPickFile: () -> Unit = {}, onSave: (WorkoutImport.Ok) -> Unit) {
    var text by remember(initial) { mutableStateOf(initial) }
    var result by remember(initial) { mutableStateOf<WorkoutImport?>(if (initial.isBlank()) null else importWorkout(initial)) }
    val clipboard = LocalClipboardManager.current

    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp)) {
        OutlinedTextField(
            value = text,
            onValueChange = { text = it; result = null },
            label = { Text("Paste the workout JSON") },
            textStyle = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, color = Tok.text),
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 120.dp)
                .testTag("workout-text"),
            maxLines = 12,
        )
        Row(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            modifier = Modifier.fillMaxWidth().padding(vertical = 10.dp),
        ) {
            Button(
                onClick = { result = importWorkout(text) },
                enabled = text.isNotBlank(),
                modifier = Modifier.weight(1f).testTag("validate"),
            ) {
                Text("Validate")
            }
            OutlinedButton(
                onClick = {
                    val clip = clipboard.getText()?.text
                    if (!clip.isNullOrBlank()) {
                        text = clip
                        result = null
                    }
                },
            ) {
                Icon(CcIcons.Clipboard, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(6.dp))
                Text("Paste")
            }
            OutlinedButton(onClick = onPickFile) {
                Icon(CcIcons.Folder, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(6.dp))
                Text("File")
            }
        }

        when (val r = result) {
            is WorkoutImport.Invalid -> Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(Tok.bad.copy(alpha = 0.14f))
                    .border(1.dp, Tok.bad.copy(alpha = 0.5f), RoundedCornerShape(10.dp))
                    .padding(12.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Chip("ERROR", Tok.bad)
                Spacer(Modifier.width(10.dp))
                Text(r.message, color = Tok.text, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.testTag("import-error"))
            }
            is WorkoutImport.Ok -> Column(Modifier.fillMaxWidth().testTag("preview")) {
                val steps = previewSteps(r.workout, ftp)
                WorkoutPreviewHeader(
                    workout = r.workout,
                    steps = steps,
                    ftp = ftp,
                )
                Spacer(Modifier.height(10.dp))
                Button(
                    onClick = { onSave(r) },
                    modifier = Modifier.fillMaxWidth().padding(bottom = 10.dp).testTag("save"),
                ) {
                    Text("Save to library")
                }
                WorkoutStepsList(workout = r.workout, steps = steps)
            }
            null -> {}
        }
    }
}

@Composable
private fun WorkoutPreviewHeader(workout: Workout, steps: List<PreviewStep>, ftp: Int) {
    Text(workout.name, style = MaterialTheme.typography.titleLarge, color = Tok.text)
    Spacer(Modifier.height(8.dp))
    MetricStrip(
        listOf(
            MetricItem("Time", hms(workout.totalSecs.toLong())),
            MetricItem("Steps", "${workout.steps.size}"),
            MetricItem("FTP", "$ftp", "W"),
        )
    )
    Spacer(Modifier.height(10.dp))
    WorkoutChart(steps = steps, ftp = ftp, modifier = Modifier.fillMaxWidth())
    Spacer(Modifier.height(10.dp))
    ZoneDistributionBar(steps = steps)
}

@Composable
private fun WorkoutStepsList(workout: Workout, steps: List<PreviewStep>) {
    Spacer(Modifier.height(6.dp))
    Text("STEPS", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
    Spacer(Modifier.height(6.dp))
    steps.forEachIndexed { i, s ->
        val rpm = workout.steps.getOrNull(i)?.rpm ?: 0
        WorkoutStepRow(s, rpm)
        if (i < steps.lastIndex) HorizontalDivider(color = Tok.divider)
    }
}

@Composable
private fun WorkoutPreviewBody(workout: Workout, steps: List<PreviewStep>, ftp: Int) {
    WorkoutPreviewHeader(workout, steps, ftp)
    Spacer(Modifier.height(6.dp))
    WorkoutStepsList(workout, steps)
}

@Composable
private fun WorkoutStepRow(s: PreviewStep, rpm: Int) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Chip("Z${s.zone}", Tok.zone(s.zone))
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(
                text = s.label + if (s.rep.isNotEmpty()) " (${s.rep})" else "",
                color = Tok.text,
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.Medium,
            )
            if (rpm > 0) {
                Text("$rpm rpm target", color = Tok.muted, style = MaterialTheme.typography.bodySmall)
            }
        }
        Text(
            text = hms(s.secs.toLong()),
            color = Tok.muted,
            style = MaterialTheme.typography.bodyMedium.copy(fontFeatureSettings = "tnum"),
        )
        Spacer(Modifier.width(12.dp))
        Text(
            text = if (s.ramp) "${s.lowW}→${s.highW} W" else "${s.lowW}–${s.highW} W",
            color = Tok.text,
            style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum"),
        )
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun WorkoutsScreen(m: AppModel) {
    val st by m.status.collectAsState()
    val local by m.workouts.collectAsState()
    val incoming by m.incomingWorkout.collectAsState()
    val ctx = LocalContext.current
    var importing by remember { mutableStateOf(false) }
    var deleteOnUnit by remember { mutableStateOf<ObjInfo?>(null) }
    var deleteLocal by remember { mutableStateOf<LocalWorkout?>(null) }
    var selectedWorkout by remember { mutableStateOf<LocalWorkout?>(null) }
    val ftp = st.ftp ?: 200

    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        uri?.let {
            m.incomingWorkout.value = ctx.contentResolver.openInputStream(it)?.use { s -> s.readBytes().decodeToString() }
            importing = true
        }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(bottom = 24.dp),
    ) {
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Button(
                    onClick = { importing = !importing },
                    modifier = Modifier.weight(1f),
                ) {
                    Icon(CcIcons.Plus, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text(if (importing || incoming != null) "Close importer" else "Import JSON")
                }
                OutlinedButton(
                    onClick = { pick.launch(arrayOf("application/json", "text/*")) },
                ) {
                    Icon(CcIcons.Folder, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Open file")
                }
            }
        }

        if (importing || incoming != null) {
            sectionHeader(
                title = "Import workout (Coach v1)",
                action = {
                    TextButton(onClick = { importing = false; m.incomingWorkout.value = null }) {
                        Text("Close")
                    }
                },
            )
            item {
                WorkoutImportPane(
                    ftp = ftp,
                    initial = incoming ?: "",
                    onPickFile = { pick.launch(arrayOf("application/json", "text/*")) },
                ) {
                    m.saveWorkout(it)
                    importing = false
                    m.incomingWorkout.value = null
                }
            }
        }

        sectionHeader("On the unit", badge = if (st.connected) "${st.workouts.size}" else null)
        if (!st.connected) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text(
                        text = "Connect to the CC700 on the Unit tab to view, send, or remove workouts stored on the head unit.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        } else if (st.workouts.isEmpty()) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text(
                        text = "No workouts stored on the unit yet. Send one from your phone library below.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        } else {
            items(st.workouts) { o ->
                CcCard {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Icon(CcIcons.Workouts, contentDescription = null, tint = Tok.route, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text(o.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                            Text("${hms(o.a)} · ${o.b} steps", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                        IconButton(onClick = { deleteOnUnit = o }) {
                            Icon(CcIcons.Delete, contentDescription = "Delete from unit", tint = Tok.muted, modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }
        }

        sectionHeader("Library on phone", badge = "${local.size}")
        if (local.isEmpty()) {
            item {
                EmptyStateCard(
                    icon = CcIcons.Workouts,
                    title = "No workouts saved yet",
                    body = "Paste coach JSON or open a .workout.json file to preview zones and send workouts to your CC700.",
                    actionLabel = "Import workout",
                    onAction = { importing = true },
                )
            }
        }
        items(local, key = { it.idHex }) { w ->
            val onUnit = st.workouts.any { it.id.contentEquals(w.cw1.copyOfRange(4, 12)) }
            val decoded = remember(w.idHex) { runCatching { decodeCw1(w.cw1) }.getOrNull() }
            val steps = remember(w.idHex, ftp) { decoded?.let { previewSteps(it, ftp) } ?: emptyList() }

            CcCard(
                accentColor = if (onUnit) Tok.ok else null,
                onClick = { selectedWorkout = w },
            ) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(w.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Spacer(Modifier.height(2.dp))
                        Text("${hms(w.totalSecs.toLong())} · ${w.steps} steps", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    }
                    if (onUnit) {
                        SolidStatusPill("ON UNIT", Tok.ok)
                    }
                    Spacer(Modifier.width(6.dp))
                    Icon(CcIcons.ChevronRight, contentDescription = "View details", tint = Tok.muted, modifier = Modifier.size(18.dp))
                }

                if (steps.isNotEmpty()) {
                    Spacer(Modifier.height(10.dp))
                    WorkoutChart(steps = steps, compact = true, modifier = Modifier.fillMaxWidth().height(54.dp))
                }

                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (st.connected && !onUnit) {
                        Button(
                            onClick = { m.send(1, w.cw1, w.name) },
                            modifier = Modifier.weight(1f),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                        ) {
                            Icon(CcIcons.Send, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Send to unit")
                        }
                    } else {
                        OutlinedButton(
                            onClick = { selectedWorkout = w },
                            modifier = Modifier.weight(1f),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                        ) {
                            Text("Inspect")
                        }
                    }
                    OutlinedButton(
                        onClick = { deleteLocal = w },
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    ) {
                        Text("Remove", color = Tok.muted)
                    }
                }
            }
        }
    }

    selectedWorkout?.let { w ->
        val decoded = remember(w.idHex) { runCatching { decodeCw1(w.cw1) }.getOrNull() }
        val onUnit = st.workouts.any { it.id.contentEquals(w.cw1.copyOfRange(4, 12)) }
        ModalBottomSheet(
            onDismissRequest = { selectedWorkout = null },
            sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
            containerColor = Tok.panel,
            contentColor = Tok.text,
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 16.dp)
                    .padding(bottom = 28.dp),
            ) {
                if (decoded != null) {
                    val steps = remember(w.idHex, ftp) { previewSteps(decoded, ftp) }
                    WorkoutPreviewBody(decoded, steps, ftp)
                } else {
                    Text(w.name, style = MaterialTheme.typography.titleLarge)
                    Text("${hms(w.totalSecs.toLong())} · ${w.steps} steps", color = Tok.muted)
                }
                Spacer(Modifier.height(16.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (st.connected && !onUnit) {
                        Button(
                            onClick = { m.send(1, w.cw1, w.name); selectedWorkout = null },
                            modifier = Modifier.weight(1f),
                        ) {
                            Icon(CcIcons.Send, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Send to unit")
                        }
                    }
                    OutlinedButton(
                        onClick = { deleteLocal = w; selectedWorkout = null },
                        modifier = if (st.connected && !onUnit) Modifier else Modifier.weight(1f),
                    ) {
                        Text("Remove", color = Tok.bad)
                    }
                }
            }
        }
    }

    deleteOnUnit?.let { o ->
        ConfirmDialog(
            title = "Delete ${o.name}?",
            text = "It is removed from the unit. The phone's copy stays.",
            confirmLabel = "Delete",
            onConfirm = { m.deleteOnUnit(o) },
            onDismiss = { deleteOnUnit = null },
        )
    }

    deleteLocal?.let { w ->
        ConfirmDialog(
            title = "Remove ${w.name}?",
            text = "Removes this workout from the phone library. Any copy already on the CC700 stays.",
            confirmLabel = "Remove",
            onConfirm = { m.deleteLocalWorkout(w) },
            onDismiss = { deleteLocal = null },
        )
    }
}
