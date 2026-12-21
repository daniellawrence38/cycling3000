package cc700.app.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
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
import androidx.compose.ui.unit.dp
import cc700.segment.CG1_MAX_NAME
import cc700.segment.validSegmentName
import cc700.sync.SegmentLibrary
import cc700.sync.SegmentRecord
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter

private val SEGMENT_DAY = DateTimeFormatter.ofPattern("d MMM yyyy")

/** The rider's own climbs and segments, reached from the Routes tab. */
@Composable
fun SegmentsScreen(m: AppModel, onBack: () -> Unit) {
    val segments by m.segments.collectAsState()
    val st by m.status.collectAsState()
    var renaming by remember { mutableStateOf<SegmentRecord?>(null) }
    var deleting by remember { mutableStateOf<SegmentRecord?>(null) }

    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(bottom = 24.dp)) {
        item {
            TextButton(onClick = onBack, modifier = Modifier.padding(start = 4.dp)) { Text("‹ Routes") }
        }
        sectionHeader("Climbs and segments", badge = "${segments.size}")
        if (st.connected && st.caps?.segments != true) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text(
                        "This unit's firmware does not take climbs and segments yet. They are kept on your phone.",
                        style = MaterialTheme.typography.bodySmall, color = Tok.muted,
                    )
                }
            }
        }
        if (segments.isEmpty()) {
            item {
                EmptyStateCard(
                    icon = CcIcons.Routes,
                    title = "No climbs or segments yet",
                    body = "Climbs appear here after rides are synced. You can also save a lap as a segment from the ride's details.",
                )
            }
        }
        items(segments, key = { it.key }) { s ->
            CcCard {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(s.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text(
                            "${km(s.lengthM.toLong())} · ${s.ascentM} m up · ${"%.1f".format(s.avgX10 / 10.0)}% avg",
                            style = MaterialTheme.typography.bodySmall, color = Tok.muted,
                        )
                    }
                    Chip(if (s.kind == 1) "CLIMB" else "SEGMENT", Tok.route)
                }
                Spacer(Modifier.height(6.dp))
                Text(bestText(s), style = MaterialTheme.typography.bodySmall, color = Tok.text)
                Text(
                    "Ridden ${s.timesRidden} ${if (s.timesRidden == 1) "time" else "times"}",
                    style = MaterialTheme.typography.bodySmall, color = Tok.muted,
                )
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text("On unit", style = MaterialTheme.typography.bodyMedium, color = Tok.text)
                    Spacer(Modifier.width(8.dp))
                    Switch(checked = s.keepOnUnit, onCheckedChange = { m.setSegmentOnUnit(s.key, it) })
                    Spacer(Modifier.weight(1f))
                    TextButton(onClick = { renaming = s }) { Text("Rename") }
                    TextButton(onClick = { deleting = s }) {
                        Icon(CcIcons.Delete, contentDescription = "Delete ${s.name}", tint = Tok.muted, modifier = Modifier.size(18.dp))
                    }
                }
            }
        }
    }

    renaming?.let { s ->
        SegmentNameDialog(
            title = "Rename",
            initial = s.name,
            confirmLabel = "Save",
            onConfirm = { m.renameSegment(s.key, it) },
            onDismiss = { renaming = null },
        )
    }
    deleting?.let { s ->
        ConfirmDialog(
            title = if (s.kind == 1) "Delete climb?" else "Delete segment?",
            text = "Deletes \"${s.name}\" and its best time from your phone, and from the unit at the next sync." +
                if (s.kind == 1) " It will not be found again in later rides." else "",
            confirmLabel = "Delete",
            onConfirm = { m.deleteSegment(s.key) },
            onDismiss = { deleting = null },
        )
    }
}

private fun bestText(s: SegmentRecord): String {
    if (s.bestDs == 0) return "No best time yet"
    val date = if (s.bestDate > 0) {
        " on " + SEGMENT_DAY.format(Instant.ofEpochSecond(s.bestDate).atZone(ZoneId.systemDefault()))
    } else ""
    return "Best ${hms((s.bestDs + 5L) / 10)}$date"
}

@Composable
fun SegmentNameDialog(
    title: String,
    initial: String,
    confirmLabel: String,
    onConfirm: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    var name by remember { mutableStateOf(initial) }
    val ok = validSegmentName(name.trim())
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Tok.panel,
        titleContentColor = Tok.text,
        textContentColor = Tok.muted,
        title = { Text(title, style = MaterialTheme.typography.titleLarge) },
        text = {
            OutlinedTextField(
                value = name,
                onValueChange = { name = it.take(CG1_MAX_NAME) },
                label = { Text("Name") },
                singleLine = true,
                isError = name.isNotEmpty() && !ok,
                supportingText = { Text(SegmentLibrary.NAME_RULE) },
                modifier = Modifier.fillMaxWidth(),
            )
        },
        confirmButton = {
            Button(enabled = ok, onClick = { onConfirm(name.trim()); onDismiss() }) { Text(confirmLabel) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel") } },
    )
}
