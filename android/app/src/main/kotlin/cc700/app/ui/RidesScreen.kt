package cc700.app.ui

import android.app.DatePickerDialog
import android.app.TimePickerDialog
import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import cc700.link.RideInfo
import cc700.sync.FitLap
import cc700.sync.FitRideDetail
import cc700.sync.RideRecord
import cc700.sync.RideState
import cc700.sync.parseFitRide
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.time.Instant
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter

private val DAY = DateTimeFormatter.ofPattern("EEE d MMM yyyy · HH:mm")
private const val STRAVA_UPLOAD_URL = "https://www.strava.com/upload/select"

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun RidesScreen(
    m: AppModel,
    onOpenSettings: () -> Unit = {},
    onOpenUnit: () -> Unit = {},
) {
    val st by m.status.collectAsState()
    val rides by m.rides.collectAsState()
    val hasKey by m.hasKey.collectAsState()
    val busy by m.busy.collectAsState()
    val ctx = LocalContext.current

    var selectedRide by remember { mutableStateOf<RideRecord?>(null) }
    var deleteLocalTarget by remember { mutableStateOf<RideRecord?>(null) }
    var deleteUnitTarget by remember { mutableStateOf<RideInfo?>(null) }
    var exportTarget by remember { mutableStateOf<RideRecord?>(null) }
    var fitReloadTick by remember { mutableIntStateOf(0) }

    val saveFitLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { uri ->
        val target = exportTarget
        exportTarget = null
        if (uri != null && target != null) m.exportRideFit(target, uri)
    }

    val onUnitOnly = st.rides.filter { u -> rides.none { it.rideId == u.rideId } }
    val orderedRides = rides.sortedWith(
        compareBy<RideRecord> { it.state != RideState.NEEDS_DATE }
            .thenByDescending { it.startUtc }
            .thenByDescending { it.rideId }
    )
    val uploadedCount = rides.count { it.state == RideState.UPLOADED }
    val pendingCount = rides.count { it.state != RideState.UPLOADED }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(bottom = 24.dp),
    ) {
        sectionHeader("Sync & upload")
        item {
            CcCard {
                MetricStrip(
                    listOf(
                        MetricItem("Rides", "${rides.size}"),
                        MetricItem("Pending", "$pendingCount", valueColor = if (pendingCount > 0) Tok.warn else Tok.text),
                        MetricItem("Uploaded", "$uploadedCount", valueColor = if (uploadedCount > 0) Tok.ok else Tok.text),
                    )
                )
                Spacer(Modifier.height(12.dp))
                Button(
                    onClick = { m.syncNow() },
                    enabled = busy == null,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Icon(CcIcons.Refresh, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Sync now")
                }
            }
        }

        if (!hasKey) {
            item {
                CcCard(accentColor = Tok.warn, containerColor = Tok.bar) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Icon(CcIcons.Key, contentDescription = null, tint = Tok.warn, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text("Intervals.icu API key needed", style = MaterialTheme.typography.titleSmall, color = Tok.text)
                            Text("Add your API key in Settings to upload rides automatically.", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                        TextButton(onClick = onOpenSettings) { Text("Settings") }
                    }
                }
            }
        }

        if (!st.connected) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Icon(CcIcons.Bluetooth, contentDescription = null, tint = Tok.muted, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text("Unit not connected", style = MaterialTheme.typography.titleSmall, color = Tok.text)
                            Text("Connect to fetch new rides. Rides already on your phone still upload.", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                        TextButton(onClick = onOpenUnit) { Text("Unit") }
                    }
                }
            }
        }

        sectionHeader("History", badge = "${orderedRides.size}")
        if (orderedRides.isEmpty() && onUnitOnly.isEmpty()) {
            item {
                EmptyStateCard(
                    icon = CcIcons.Rides,
                    title = "No rides recorded yet",
                    body = "Finish a ride on your CC700 and tap Sync now to fetch FIT files, view telemetry, or export to Strava.",
                )
            }
        }

        items(orderedRides, key = { it.rideId }) { r ->
            RideCard(
                r = r,
                onClick = { selectedRide = r },
                onDelete = { deleteLocalTarget = r },
                onRetry = { m.retry(r) },
                onOpenSettings = onOpenSettings,
                onDate = {
                    val now = LocalDateTime.now()
                    DatePickerDialog(ctx, { _, y, mo, d ->
                        TimePickerDialog(ctx, { _, h, mi ->
                            val t = LocalDateTime.of(y, mo + 1, d, h, mi).atZone(ZoneId.systemDefault()).toEpochSecond()
                            m.setStart(r, t)
                        }, 7, 0, true).show()
                    }, now.year, now.monthValue - 1, now.dayOfMonth).show()
                },
            )
        }

        if (onUnitOnly.isNotEmpty()) {
            sectionHeader("On the unit, not fetched", badge = "${onUnitOnly.size}")
            items(onUnitOnly, key = { it.rideId }) { u ->
                CcCard {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(
                                text = if (u.timeUnknown) "Date unknown" else DAY.format(Instant.ofEpochSecond(u.rideId).atZone(ZoneId.systemDefault())),
                                style = MaterialTheme.typography.titleMedium,
                                color = Tok.text,
                            )
                            Spacer(Modifier.height(2.dp))
                            Text(
                                text = "${hms(u.durationS)} · ${km(u.distanceM)} · ${speedKmh(u.distanceM, u.durationS)}",
                                style = MaterialTheme.typography.bodySmall,
                                color = Tok.muted,
                            )
                        }
                        if (u.uploaded) SolidStatusPill("UPLOADED", Tok.ok) else SolidStatusPill("ON UNIT", Tok.muted)
                        IconButton(onClick = { deleteUnitTarget = u }) {
                            Icon(CcIcons.Delete, contentDescription = "Delete from unit", tint = Tok.muted, modifier = Modifier.size(18.dp))
                        }
                    }
                }
            }
        }
    }

    selectedRide?.let { r ->
        val currentRecord = rides.firstOrNull { it.rideId == r.rideId } ?: r
        val onUnit = st.connected && st.rides.any { it.rideId == currentRecord.rideId }
        val detailState by produceState<FitDetailLoad>(
            initialValue = FitDetailLoad.Loading,
            key1 = currentRecord.rideId,
            key2 = currentRecord.timeOffsetS,
            key3 = fitReloadTick,
        ) {
            value = withContext(Dispatchers.Default) {
                val bytes = m.rideFitBytes(currentRecord)
                if (bytes == null) FitDetailLoad.Missing
                else runCatching { FitDetailLoad.Ready(parseFitRide(bytes)) }
                    .getOrElse { FitDetailLoad.Failed(it.message ?: "Could not parse FIT file") }
            }
        }

        ModalBottomSheet(
            onDismissRequest = { selectedRide = null },
            sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
            containerColor = Tok.panel,
            contentColor = Tok.text,
        ) {
            RideDetailSheetContent(
                r = currentRecord,
                load = detailState,
                ftp = st.ftp ?: 200,
                onUnit = onUnit,
                busy = busy != null,
                onSaveFit = {
                    exportTarget = currentRecord
                    saveFitLauncher.launch(m.rideExportName(currentRecord))
                },
                onShareFit = {
                    m.prepareShareFit(currentRecord) { uri, _ ->
                        val share = Intent(Intent.ACTION_SEND).apply {
                            type = "application/octet-stream"
                            putExtra(Intent.EXTRA_STREAM, uri)
                            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                        }
                        ctx.startActivity(Intent.createChooser(share, "Share FIT file"))
                    }
                },
                onOpenStrava = {
                    ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(STRAVA_UPLOAD_URL)))
                },
                onFetchFit = {
                    m.fetchRideFit(currentRecord) { fitReloadTick++ }
                },
                onSaveLap = { lap, name -> m.saveLap(currentRecord, lap, name) },
                onDelete = {
                    selectedRide = null
                    deleteLocalTarget = currentRecord
                },
            )
        }
    }

    deleteLocalTarget?.let { r ->
        val unitItem = st.rides.firstOrNull { it.rideId == r.rideId }
        val canAlsoDeleteUnit = st.connected && unitItem != null
        var alsoDeleteOnUnit by remember(r.rideId) { mutableStateOf(false) }

        AlertDialog(
            onDismissRequest = { deleteLocalTarget = null },
            containerColor = Tok.panel,
            titleContentColor = Tok.text,
            textContentColor = Tok.muted,
            title = { Text("Delete ride?", style = MaterialTheme.typography.titleLarge) },
            text = {
                Column {
                    Text(
                        text = "Removes this ride and its FIT file from your phone's history.",
                        style = MaterialTheme.typography.bodyMedium,
                        color = Tok.muted,
                    )
                    if (canAlsoDeleteUnit) {
                        Spacer(Modifier.height(10.dp))
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable { alsoDeleteOnUnit = !alsoDeleteOnUnit }
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Checkbox(checked = alsoDeleteOnUnit, onCheckedChange = { alsoDeleteOnUnit = it })
                            Spacer(Modifier.width(6.dp))
                            Text("Also delete from CC700 unit", style = MaterialTheme.typography.bodyMedium, color = Tok.text)
                        }
                        if (!alsoDeleteOnUnit && unitItem?.uploaded == false) {
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = "Note: this ride is still un-uploaded on the unit and will re-fetch on next sync unless also deleted from the unit.",
                                style = MaterialTheme.typography.bodySmall,
                                color = Tok.warn,
                            )
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        m.deleteLocalRide(r, alsoOnUnit = canAlsoDeleteUnit && alsoDeleteOnUnit)
                        if (selectedRide?.rideId == r.rideId) selectedRide = null
                        deleteLocalTarget = null
                    }
                ) {
                    Text("Delete", color = Tok.bad, fontWeight = FontWeight.SemiBold)
                }
            },
            dismissButton = {
                Button(onClick = { deleteLocalTarget = null }) { Text("Cancel") }
            },
        )
    }

    deleteUnitTarget?.let { u ->
        ConfirmDialog(
            title = "Delete ride from unit?",
            text = "Permanently deletes this un-fetched ride from the CC700 unit.",
            confirmLabel = "Delete",
            onConfirm = { m.deleteRideOnUnit(u.rideId) },
            onDismiss = { deleteUnitTarget = null },
        )
    }
}

private sealed interface FitDetailLoad {
    data object Loading : FitDetailLoad
    data object Missing : FitDetailLoad
    data class Failed(val msg: String) : FitDetailLoad
    data class Ready(val detail: FitRideDetail) : FitDetailLoad
}

@Composable
private fun RideCard(
    r: RideRecord,
    onClick: () -> Unit,
    onDelete: () -> Unit,
    onRetry: () -> Unit,
    onOpenSettings: () -> Unit,
    onDate: () -> Unit,
) {
    val accent = when (r.state) {
        RideState.UPLOADED -> Tok.ok
        RideState.NEEDS_DATE -> Tok.warn
        RideState.FAILED, RideState.NEEDS_KEY -> Tok.bad
        RideState.WAITING -> Tok.route
    }
    val title = if (r.undated) {
        "Date unknown"
    } else {
        DAY.format(Instant.ofEpochSecond(r.startUtc).atZone(ZoneId.systemDefault()))
    }

    CcCard(accentColor = accent, onClick = onClick) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                if (r.recovered) {
                    Spacer(Modifier.height(2.dp))
                    Text("Recovered after power loss", style = MaterialTheme.typography.bodySmall, color = Tok.warn)
                }
            }
            when (r.state) {
                RideState.NEEDS_DATE -> DashedStatusPill("NEEDS DATE", Tok.warn)
                RideState.WAITING -> DashedStatusPill("WAITING", Tok.route)
                RideState.UPLOADED -> SolidStatusPill("UPLOADED", Tok.ok)
                RideState.FAILED -> SolidStatusPill("FAILED", Tok.bad)
                RideState.NEEDS_KEY -> SolidStatusPill("NEEDS KEY", Tok.bad)
            }
            IconButton(onClick = onDelete, modifier = Modifier.size(36.dp)) {
                Icon(CcIcons.Delete, contentDescription = "Delete ride", tint = Tok.muted, modifier = Modifier.size(18.dp))
            }
            Icon(CcIcons.ChevronRight, contentDescription = "View ride details", tint = Tok.muted, modifier = Modifier.size(18.dp))
        }

        Spacer(Modifier.height(10.dp))
        MetricStrip(
            listOf(
                MetricItem("Time", hms(r.durationS)),
                MetricItem("Dist", "%.1f".format(r.distanceM / 1000.0), "km"),
                MetricItem(
                    "Avg",
                    if (r.durationS > 0) "%.1f".format((r.distanceM / 1000.0) / (r.durationS / 3600.0)) else "--",
                    if (r.durationS > 0) "km/h" else "",
                ),
            )
        )

        if (r.message.isNotEmpty()) {
            Spacer(Modifier.height(8.dp))
            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(Tok.bg)
                    .border(1.dp, Tok.divider, RoundedCornerShape(8.dp))
                    .padding(horizontal = 10.dp, vertical = 7.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Icon(CcIcons.Warning, contentDescription = null, tint = Tok.warn, modifier = Modifier.size(15.dp))
                Spacer(Modifier.width(8.dp))
                Text(r.message, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
            }
        }

        when (r.state) {
            RideState.NEEDS_DATE -> {
                Spacer(Modifier.height(10.dp))
                Button(onClick = onDate, modifier = Modifier.fillMaxWidth()) {
                    Icon(CcIcons.Clock, contentDescription = null, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Set date & time")
                }
            }
            RideState.FAILED -> {
                Spacer(Modifier.height(10.dp))
                OutlinedButton(onClick = onRetry, modifier = Modifier.fillMaxWidth()) {
                    Icon(CcIcons.Refresh, contentDescription = null, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(6.dp))
                    Text("Retry upload")
                }
            }
            RideState.NEEDS_KEY -> {
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = onOpenSettings, modifier = Modifier.weight(1f)) {
                        Text("Update API key")
                    }
                    OutlinedButton(onClick = onRetry) {
                        Text("Retry")
                    }
                }
            }
            else -> {}
        }
    }
}

/** A time-unknown ride with no date entered: its start time is only the unit's placeholder. */
private val RideRecord.undated get() = state == RideState.NEEDS_DATE || (timeUnknown && timeOffsetS == 0L)

@Composable
private fun RideDetailSheetContent(
    r: RideRecord,
    load: FitDetailLoad,
    ftp: Int,
    onUnit: Boolean,
    busy: Boolean,
    onSaveFit: () -> Unit,
    onShareFit: () -> Unit,
    onOpenStrava: () -> Unit,
    onFetchFit: () -> Unit,
    onSaveLap: (Int, String) -> Unit,
    onDelete: () -> Unit,
) {
    val title = if (r.undated) "Date unknown"
    else DAY.format(Instant.ofEpochSecond(r.startUtc).atZone(ZoneId.systemDefault()))

    var segmentLap by remember(r.rideId) { mutableStateOf<Int?>(null) }
    segmentLap?.let { lap ->
        SegmentNameDialog(
            title = "Save lap ${lap + 1} as segment",
            initial = "",
            confirmLabel = "Save",
            onConfirm = { onSaveLap(lap, it) },
            onDismiss = { segmentLap = null },
        )
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp)
            .padding(bottom = 28.dp),
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleLarge, color = Tok.text)
                if (r.recovered) {
                    Text("Recovered after power loss", style = MaterialTheme.typography.bodySmall, color = Tok.warn)
                }
            }
            when (r.state) {
                RideState.NEEDS_DATE -> DashedStatusPill("NEEDS DATE", Tok.warn)
                RideState.WAITING -> DashedStatusPill("WAITING", Tok.route)
                RideState.UPLOADED -> SolidStatusPill("UPLOADED", Tok.ok)
                RideState.FAILED -> SolidStatusPill("FAILED", Tok.bad)
                RideState.NEEDS_KEY -> SolidStatusPill("NEEDS KEY", Tok.bad)
            }
        }

        Spacer(Modifier.height(12.dp))
        when (load) {
            FitDetailLoad.Loading -> {
                MetricStrip(
                    listOf(
                        MetricItem("Time", hms(r.durationS)),
                        MetricItem("Dist", "%.1f".format(r.distanceM / 1000.0), "km"),
                        MetricItem("Avg", speedKmh(r.distanceM, r.durationS).removeSuffix(" km/h"), if (r.durationS > 0) "km/h" else ""),
                    )
                )
                Spacer(Modifier.height(12.dp))
                Text("Reading FIT telemetry…", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
            }
            FitDetailLoad.Missing -> {
                MetricStrip(
                    listOf(
                        MetricItem("Time", hms(r.durationS)),
                        MetricItem("Dist", "%.1f".format(r.distanceM / 1000.0), "km"),
                        MetricItem("Avg", speedKmh(r.distanceM, r.durationS).removeSuffix(" km/h"), if (r.durationS > 0) "km/h" else ""),
                    )
                )
                Spacer(Modifier.height(12.dp))
                Column(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(Tok.bg)
                        .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
                        .padding(12.dp),
                ) {
                    Text("FIT file not stored on phone", style = MaterialTheme.typography.titleSmall, color = Tok.text)
                    Spacer(Modifier.height(4.dp))
                    Text(
                        text = "Earlier uploaded rides cleared their local FIT copy. Fetch it from your CC700 unit to view charts, map, and export to Strava.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                    if (onUnit) {
                        Spacer(Modifier.height(10.dp))
                        Button(onClick = onFetchFit, enabled = !busy, modifier = Modifier.fillMaxWidth()) {
                            Text("Fetch FIT from unit")
                        }
                    }
                }
            }
            is FitDetailLoad.Failed -> {
                Text(load.msg, style = MaterialTheme.typography.bodySmall, color = Tok.bad)
            }
            is FitDetailLoad.Ready -> {
                val d = load.detail
                val primaryMetrics = buildList {
                    add(MetricItem("Time", hms(d.timerS)))
                    add(MetricItem("Dist", "%.1f".format(d.distanceM / 1000.0), "km"))
                    val spd = d.avgSpeedKmh?.let { "%.1f".format(it) } ?: "--"
                    add(MetricItem("Avg Spd", spd, if (d.avgSpeedKmh != null) "km/h" else ""))
                    if (d.ascentM != null) add(MetricItem("Ascent", "${d.ascentM}", "m"))
                }
                MetricStrip(primaryMetrics)

                val sensorMetrics = buildList {
                    if (d.avgPowerW != null) add(MetricItem("Avg Pwr", "${d.avgPowerW}", "W"))
                    if (d.maxPowerW != null) add(MetricItem("Max Pwr", "${d.maxPowerW}", "W"))
                    if (d.avgHr != null) add(MetricItem("Avg HR", "${d.avgHr}", "bpm"))
                    if (d.avgCadence != null) add(MetricItem("Cadence", "${d.avgCadence}", "rpm"))
                }
                if (sensorMetrics.isNotEmpty()) {
                    Spacer(Modifier.height(8.dp))
                    MetricStrip(sensorMetrics)
                }

                // Export to Strava section
                Spacer(Modifier.height(12.dp))
                Column(
                    Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(Tok.bg)
                        .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
                        .padding(12.dp),
                ) {
                    Text("EXPORT FIT / UPLOAD TO STRAVA", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                    Spacer(Modifier.height(8.dp))
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(onClick = onSaveFit, modifier = Modifier.weight(1f)) {
                            Icon(CcIcons.Download, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Save FIT")
                        }
                        OutlinedButton(onClick = onShareFit, modifier = Modifier.weight(1f)) {
                            Icon(CcIcons.Share, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Share FIT")
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    OutlinedButton(onClick = onOpenStrava, modifier = Modifier.fillMaxWidth()) {
                        Icon(CcIcons.ExternalLink, contentDescription = null, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(8.dp))
                        Text("Open Strava upload page")
                    }
                    Spacer(Modifier.height(6.dp))
                    Text(
                        text = "Tap Save FIT first, then pick the file on Strava's upload page (free, keeps power, HR, cadence & GPS).",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }

                if (d.points.size >= 2) {
                    Spacer(Modifier.height(12.dp))
                    RouteMap(
                        points = d.points,
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(10.dp))
                            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp)),
                        height = 210.dp,
                    )
                }

                if (d.powerSeries.any { it != null }) {
                    Spacer(Modifier.height(10.dp))
                    RideStreamChart(
                        title = "Power",
                        values = d.powerSeries.map { it?.toDouble() },
                        unit = "W",
                        color = Tok.warn,
                        referenceValue = ftp.toDouble(),
                        referenceLabel = "Dashed line: FTP $ftp W",
                        zoneFtp = ftp,
                    )
                }

                if (d.hrSeries.any { it != null }) {
                    Spacer(Modifier.height(10.dp))
                    RideStreamChart(
                        title = "Heart rate",
                        values = d.hrSeries.map { it?.toDouble() },
                        unit = "bpm",
                        color = Tok.bad,
                    )
                }

                if (d.altitudeSeries.any { it != null }) {
                    Spacer(Modifier.height(10.dp))
                    RideStreamChart(
                        title = "Elevation",
                        values = d.altitudeSeries,
                        unit = "m",
                        color = Tok.route,
                    )
                }

                if (d.laps.size > 1) {
                    Spacer(Modifier.height(12.dp))
                    Text("LAPS (${d.laps.size})", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                    Spacer(Modifier.height(6.dp))
                    d.laps.forEachIndexed { idx, lap ->
                        FitLapRow(idx + 1, lap)
                        TextButton(onClick = { segmentLap = idx }) { Text("Save as segment") }
                        if (idx < d.laps.lastIndex) HorizontalDivider(color = Tok.divider)
                    }
                }
            }
        }

        Spacer(Modifier.height(16.dp))
        OutlinedButton(onClick = onDelete, modifier = Modifier.fillMaxWidth()) {
            Icon(CcIcons.Delete, contentDescription = null, tint = Tok.bad, modifier = Modifier.size(16.dp))
            Spacer(Modifier.width(8.dp))
            Text("Delete from history", color = Tok.bad)
        }
    }
}

@Composable
private fun FitLapRow(num: Int, lap: FitLap) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Chip("L$num", Tok.panelAlt.let { Tok.route })
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(
                text = "${hms(lap.timerS)} · ${km(lap.distanceM)}",
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.SemiBold,
                color = Tok.text,
            )
        }
        val extra = buildList {
            lap.avgPowerW?.let { add("$it W") }
            lap.avgHr?.let { add("$it bpm") }
            lap.avgCadence?.let { add("$it rpm") }
        }.joinToString(" · ")
        if (extra.isNotEmpty()) {
            Text(extra, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
        }
    }
}
