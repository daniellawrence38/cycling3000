package cc700.app.ui

import android.Manifest
import androidx.activity.compose.BackHandler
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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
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
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import cc700.app.data.Here
import cc700.app.data.RouterChoice
import cc700.link.ObjInfo
import cc700.route.Climb
import cc700.route.Pt
import cc700.route.cr1HasProfile
import cc700.route.decodeCr1
import cc700.route.plan.BikeProfile
import cc700.route.plan.Scored
import cc700.sync.LocalRoute
import cc700.sync.RouteImport
import kotlin.math.roundToInt

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun RoutesScreen(m: AppModel, onOpenSettings: () -> Unit = {}) {
    val st by m.status.collectAsState()
    val local by m.routes.collectAsState()
    val imp by m.routeImport.collectAsState()
    val settings by m.settings.collectAsState()
    var deleteOnUnit by remember { mutableStateOf<ObjInfo?>(null) }
    var deleteLocal by remember { mutableStateOf<LocalRoute?>(null) }
    var selectedRoute by remember { mutableStateOf<LocalRoute?>(null) }
    var showSegments by rememberSaveable { mutableStateOf(false) }
    val segments by m.segments.collectAsState()
    if (showSegments) {
        BackHandler { showSegments = false }
        SegmentsScreen(m, onBack = { showSegments = false })
        return
    }

    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        uri?.let { m.importGpx(it, it.lastPathSegment?.substringAfterLast('/')?.substringBeforeLast('.') ?: "Route") }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(bottom = 24.dp),
    ) {
        if (imp == null) {
            item {
                CcCard(onClick = { showSegments = true }) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text("Climbs and segments", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                            Text(
                                text = if (segments.isEmpty()) "Found in your rides, with your best times"
                                else "${segments.size} saved, with your best times",
                                style = MaterialTheme.typography.bodySmall,
                                color = Tok.muted,
                            )
                        }
                        Icon(CcIcons.ChevronRight, contentDescription = null, tint = Tok.muted, modifier = Modifier.size(18.dp))
                    }
                }
            }
            planSection(m, onOpenSettings)
        }

        sectionHeader("Import GPX")
        when (val r = imp) {
            null -> item {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp),
                ) {
                    OutlinedButton(
                        onClick = { pick.launch(arrayOf("*/*")) },
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Icon(CcIcons.Folder, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(8.dp))
                        Text("Import GPX file")
                    }
                }
            }
            is RouteImport.Invalid -> item {
                CcCard(accentColor = Tok.bad) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Chip("ERROR", Tok.bad)
                        Spacer(Modifier.width(10.dp))
                        Text(r.message, style = MaterialTheme.typography.bodyMedium, color = Tok.text, modifier = Modifier.weight(1f))
                    }
                    Spacer(Modifier.height(10.dp))
                    OutlinedButton(onClick = { m.clearRouteImport() }, modifier = Modifier.fillMaxWidth()) {
                        Text("Dismiss")
                    }
                }
            }
            is RouteImport.Ok -> item {
                val b = r.route
                CcCard(accentColor = Tok.route) {
                    RoutePreviewBody(
                        name = r.name,
                        distM = b.obj.distM,
                        ascentM = b.obj.ascentM,
                        hasElevation = b.hasElevation,
                        turnsCount = b.turns.size,
                        points = b.points,
                        profileM = b.profileM,
                        step = b.step,
                        climbs = b.climbs,
                        elevationNote = when {
                            !b.hasElevation -> "Elevation: none found. ${settings.elevation.label} returned nothing and the file has no elevation, so this route has no profile and no climbs."
                            b.fromFile -> "Elevation: GPX file"
                            else -> "Elevation: ${settings.elevation.label}"
                        },
                        thresholdNote = if (b.hasElevation) {
                            "Climbs ≥ ${settings.thresholds.minLenM} m, ≥ ${settings.thresholds.minAscentM} m gain, ≥ ${settings.thresholds.minGradePct}% avg"
                        } else null,
                    )
                    Spacer(Modifier.height(14.dp))
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(onClick = { m.saveRoute(r) }, modifier = Modifier.weight(1f)) {
                            Text("Save to library")
                        }
                        OutlinedButton(onClick = { m.clearRouteImport() }) {
                            Text("Discard")
                        }
                    }
                }
            }
        }

        sectionHeader("On the unit", badge = if (st.connected) "${st.routes.size}" else null)
        if (!st.connected) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text(
                        text = "Connect to the CC700 on the Unit tab to view, send, or delete routes stored on the head unit.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        } else if (st.routes.isEmpty()) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text(
                        text = "No routes stored on the unit yet. Plan a loop above or send one from your phone library below.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        } else {
            items(st.routes) { o ->
                CcCard {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Icon(CcIcons.Routes, contentDescription = null, tint = Tok.path, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text(o.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                            Text("${km(o.a)} · ${o.b} m up · ${o.c} climbs", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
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
                    icon = CcIcons.Routes,
                    title = "No routes saved yet",
                    body = "Generate a loop with Plan a ride / Ask AI above, or import a GPX file.",
                    actionLabel = "Import GPX",
                    onAction = { pick.launch(arrayOf("*/*")) },
                )
            }
        }
        items(local, key = { it.idHex }) { r ->
            val onUnit = st.routes.any { it.id.contentEquals(r.cr1.copyOfRange(4, 12)) }
            val hasProf = cr1HasProfile(r.cr1)
            val decoded = remember(r.idHex) { runCatching { decodeCr1(r.cr1) }.getOrNull() }
            val profM = remember(r.idHex) { decoded?.profileDm?.map { it / 10.0 }?.toDoubleArray() ?: DoubleArray(0) }

            CcCard(
                accentColor = if (onUnit) Tok.ok else null,
                onClick = { selectedRoute = r },
            ) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(r.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = buildString {
                                append(km(r.distM))
                                if (hasProf) {
                                    append(" · ${r.ascentM} m up · ${r.climbs} ${if (r.climbs == 1) "climb" else "climbs"}")
                                    if (r.elevationFromFile) append(" · GPX elev")
                                } else {
                                    append(" · elevation unknown")
                                }
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = Tok.muted,
                        )
                    }
                    if (onUnit) SolidStatusPill("ON UNIT", Tok.ok)
                    Spacer(Modifier.width(6.dp))
                    Icon(CcIcons.ChevronRight, contentDescription = "View route details", tint = Tok.muted, modifier = Modifier.size(18.dp))
                }

                if (hasProf && decoded != null && profM.size >= 2) {
                    Spacer(Modifier.height(10.dp))
                    ProfileChart(
                        profile = profM,
                        step = decoded.profStep,
                        climbs = decoded.climbs,
                        compact = true,
                        modifier = Modifier.fillMaxWidth().height(54.dp),
                    )
                }

                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (st.connected && !onUnit) {
                        Button(
                            onClick = { m.send(2, r.cr1, r.name) },
                            modifier = Modifier.weight(1f),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                        ) {
                            Icon(CcIcons.Send, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Send to unit")
                        }
                    } else {
                        OutlinedButton(
                            onClick = { selectedRoute = r },
                            modifier = Modifier.weight(1f),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                        ) {
                            Text("Inspect")
                        }
                    }
                    OutlinedButton(
                        onClick = { deleteLocal = r },
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
                    ) {
                        Text("Remove", color = Tok.muted)
                    }
                }
            }
        }
    }

    selectedRoute?.let { r ->
        val decoded = remember(r.idHex) { runCatching { decodeCr1(r.cr1) }.getOrNull() }
        val hasProf = cr1HasProfile(r.cr1)
        val onUnit = st.routes.any { it.id.contentEquals(r.cr1.copyOfRange(4, 12)) }
        ModalBottomSheet(
            onDismissRequest = { selectedRoute = null },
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
                    val profM = remember(r.idHex) { decoded.profileDm.map { it / 10.0 }.toDoubleArray() }
                    RoutePreviewBody(
                        name = r.name,
                        distM = decoded.distM,
                        ascentM = decoded.ascentM,
                        hasElevation = hasProf,
                        turnsCount = decoded.turns.size,
                        points = decoded.points,
                        profileM = profM,
                        step = decoded.profStep,
                        climbs = decoded.climbs,
                        elevationNote = when {
                            !hasProf -> "Elevation: unknown (no DEM or GPX elevation data)"
                            r.elevationFromFile -> "Elevation: GPX file"
                            else -> "Elevation: DEM"
                        },
                        thresholdNote = null,
                    )
                } else {
                    Text(r.name, style = MaterialTheme.typography.titleLarge)
                    Text(
                        if (hasProf) "${km(r.distM)} · ${r.ascentM} m up · ${r.climbs} climbs"
                        else "${km(r.distM)} · elevation unknown",
                        color = Tok.muted,
                    )
                }
                Spacer(Modifier.height(16.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (st.connected && !onUnit) {
                        Button(
                            onClick = { m.send(2, r.cr1, r.name); selectedRoute = null },
                            modifier = Modifier.weight(1f),
                        ) {
                            Icon(CcIcons.Send, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Send to unit")
                        }
                    }
                    OutlinedButton(
                        onClick = { deleteLocal = r; selectedRoute = null },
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

    deleteLocal?.let { r ->
        ConfirmDialog(
            title = "Remove ${r.name}?",
            text = "Removes this route from the phone library. Any copy already on the CC700 stays.",
            confirmLabel = "Remove",
            onConfirm = { m.deleteLocalRoute(r) },
            onDismiss = { deleteLocal = null },
        )
    }
}

// ------------------------------------------------------------------ Plan a ride + Ask AI
private fun LazyListScope.planSection(m: AppModel, onOpenSettings: () -> Unit) {
    sectionHeader(
        title = "Plan a ride",
        action = { TextButton(onClick = onOpenSettings) { Text("Settings") } },
    )
    item { PlanFormCard(m, onOpenSettings) }
    item { PlanOptionsSection(m) }
}

@Composable
private fun PlanFormCard(m: AppModel, onOpenSettings: () -> Unit) {
    val ctx = LocalContext.current
    val s by m.settings.collectAsState()
    val hasKey by m.hasOrsKey.collectAsState()
    val hasAssist by m.hasAssistKey.collectAsState()
    val busy by m.busy.collectAsState()
    var minutes by remember(s.planMinutes) { mutableFloatStateOf(s.planMinutes.toFloat()) }
    var manual by remember { mutableStateOf("") }
    var ask by remember { mutableStateOf("") }

    val askPerm = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.any { it }) m.planRide(minutes.roundToInt(), null)
        else m.say("Location was not allowed. Type a start point instead.")
    }

    if (s.planRouter == RouterChoice.ORS && !hasKey) {
        CcCard(accentColor = Tok.warn, containerColor = Tok.bar) {
            Text("OpenRouteService key required", style = MaterialTheme.typography.titleMedium, color = Tok.text)
            Spacer(Modifier.height(4.dp))
            Text(
                text = "OpenRouteService is selected in Settings, but no API key is saved. Add a key or switch the router to BRouter (free, no key).",
                style = MaterialTheme.typography.bodySmall,
                color = Tok.muted,
            )
            Spacer(Modifier.height(10.dp))
            OutlinedButton(onClick = onOpenSettings, modifier = Modifier.fillMaxWidth()) {
                Text("Open Settings")
            }
        }
        return
    }

    val typed = Here.parse(manual)

    CcCard {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Ride duration", style = MaterialTheme.typography.titleMedium, color = Tok.text, modifier = Modifier.weight(1f))
            Text(
                text = "${minutes.roundToInt()} min · ~${"%.0f".format(minutes / 60 * m.prefs(s).speedKmh)} km",
                style = MaterialTheme.typography.titleMedium,
                color = Tok.route,
            )
        }
        Slider(
            value = minutes,
            onValueChange = { minutes = (it / 15).roundToInt() * 15f },
            valueRange = 30f..240f,
            steps = 13,
            colors = SliderDefaults.colors(
                thumbColor = Tok.route,
                activeTrackColor = Tok.route,
                inactiveTrackColor = Tok.divider,
            ),
        )

        Spacer(Modifier.height(4.dp))
        Text("BIKE PROFILE", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
        Spacer(Modifier.height(6.dp))
        val profiles = BikeProfile.entries
        SegmentedToggle(
            options = profiles.map { it.name.lowercase().replaceFirstChar { c -> c.uppercase() } },
            selectedIndex = profiles.indexOf(s.planProfile).coerceAtLeast(0),
            onSelect = { idx -> m.updateSettings { it.copy(planProfile = profiles[idx]) } },
        )

        Spacer(Modifier.height(10.dp))
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Favour cycle paths", style = MaterialTheme.typography.bodyLarge, color = Tok.text)
                Text("Prioritises traffic-free paths and quiet roads", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
            }
            Switch(
                checked = s.planFavourPaths,
                onCheckedChange = { v -> m.updateSettings { it.copy(planFavourPaths = v) } },
            )
        }

        Spacer(Modifier.height(10.dp))
        Button(
            onClick = {
                if (Here.permitted(ctx)) m.planRide(minutes.roundToInt(), null)
                else askPerm.launch(arrayOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION))
            },
            enabled = busy == null,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Icon(CcIcons.Location, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(8.dp))
            Text("Plan from here")
        }

        if (Here.approximateOnly(ctx)) {
            Spacer(Modifier.height(6.dp))
            Text(
                text = "Only approximate location is allowed, so the start may be a kilometre or more out.",
                style = MaterialTheme.typography.bodySmall,
                color = Tok.warn,
            )
        }

        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            OutlinedTextField(
                value = manual,
                onValueChange = { manual = it },
                label = { Text("Or start at (lat, lon)") },
                singleLine = true,
                modifier = Modifier.weight(1f),
            )
            OutlinedButton(
                onClick = { typed?.let { m.planRide(minutes.roundToInt(), it) } },
                enabled = typed != null && busy == null,
            ) {
                Text("Go")
            }
        }
        Spacer(Modifier.height(6.dp))
        Text(
            text = "Only your start point is sent to ${if (s.planRouter == RouterChoice.ORS) "OpenRouteService" else "BRouter (brouter.de)"} to generate loops.",
            style = MaterialTheme.typography.bodySmall,
            color = Tok.muted,
        )
    }

    Spacer(Modifier.height(4.dp))
    if (hasAssist) {
        CcCard(accentColor = Tok.path) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Icon(CcIcons.Sparkles, contentDescription = null, tint = Tok.path, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Text("Ask AI route planner", style = MaterialTheme.typography.titleMedium, color = Tok.text, modifier = Modifier.weight(1f))
                SolidStatusPill(s.assistModel.substringAfter('/'), Tok.path)
            }
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(
                value = ask,
                onValueChange = { ask = it.take(500) },
                label = { Text("Route instructions") },
                minLines = 2,
                placeholder = { Text("e.g. mostly cycle paths, a café stop halfway, avoid main roads") },
                modifier = Modifier.fillMaxWidth(),
            )
            Spacer(Modifier.height(10.dp))
            Button(
                onClick = {
                    when {
                        typed != null -> m.askAi(minutes.roundToInt(), typed, ask)
                        Here.permitted(ctx) -> m.askAi(minutes.roundToInt(), null, ask)
                        else -> m.say("Allow location with Plan from here first, or type a start point.")
                    }
                },
                enabled = busy == null,
                modifier = Modifier.fillMaxWidth(),
            ) {
                Icon(CcIcons.Sparkles, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(8.dp))
                Text(if (typed != null) "Ask AI (from typed start)" else "Ask AI")
            }
            Spacer(Modifier.height(6.dp))
            Text(
                text = "${s.assistModel} on OpenRouter sees your instructions and each candidate's distance, climbing and road types — never your location.",
                style = MaterialTheme.typography.bodySmall,
                color = Tok.muted,
            )
        }
    } else {
        CcCard(accentColor = Tok.path, containerColor = Tok.bar) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Icon(CcIcons.Sparkles, contentDescription = null, tint = Tok.path, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(10.dp))
                Column(Modifier.weight(1f)) {
                    Text("Ask AI route planner", style = MaterialTheme.typography.titleSmall, color = Tok.text)
                    Text(
                        text = "Add your OpenRouter API key (DeepSeek, Gemini Flash, etc.) in Settings to generate routes from text instructions.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
                TextButton(onClick = onOpenSettings) { Text("Set up") }
            }
        }
    }
}

@Composable
private fun PlanOptionsSection(m: AppModel) {
    val plan by m.plan.collectAsState()
    val reasons by m.reasons.collectAsState()
    val p = plan ?: return
    var exporting by remember { mutableStateOf<Pair<Scored, Int>?>(null) }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/gpx+xml")) { uri ->
        val e = exporting
        if (uri != null && e != null) m.exportPlanned(e.first, e.second, uri)
        exporting = null
    }
    val speed = m.prefs().speedKmh

    Column {
        Spacer(Modifier.height(4.dp))
        SectionHeader(
            title = "Planned options",
            badge = "${p.options.size}",
            action = { TextButton(onClick = { m.clearPlan() }) { Text("Clear") } },
        )
        for ((i, o) in p.options.withIndex()) {
            val n = i + 1
            val c = o.candidate
            val b = o.breakdown
            val mins = (c.distanceM / 1000 / speed * 60).roundToInt()
            val reason = reasons[c.id]?.takeIf { it.isNotBlank() }

            CcCard(accentColor = if (reason != null) Tok.path else Tok.route) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text("Option $n", style = MaterialTheme.typography.titleLarge, color = Tok.text, modifier = Modifier.weight(1f))
                    OutlinedButton(
                        onClick = { exporting = o to n; save.launch(m.suggestedGpxName(o, n)) },
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
                    ) {
                        Text("GPX")
                    }
                    Spacer(Modifier.width(8.dp))
                    Button(
                        onClick = { m.usePlanned(o, n) },
                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 6.dp),
                    ) {
                        Text("Use")
                    }
                }
                Spacer(Modifier.height(10.dp))
                RouteMap(
                    points = c.points,
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .border(1.dp, Tok.divider, RoundedCornerShape(10.dp)),
                    height = 190.dp,
                )
                Spacer(Modifier.height(10.dp))
                MetricStrip(
                    listOf(
                        MetricItem("Dist", "%.1f".format(c.distanceM / 1000.0), "km"),
                        MetricItem("Ascent", "${c.ascentM.roundToInt()}", "m"),
                        MetricItem("Est. time", hms(mins * 60L)),
                    )
                )
                Spacer(Modifier.height(8.dp))
                Text(
                    text = buildString {
                        append("${pct(b.cyclePath)} traffic-free · ${pct(b.quietRoad)} quiet · ${pct(b.busyRoad)} main road")
                        if (b.unpaved >= 0.05) append(" · ${pct(b.unpaved)} unpaved")
                        if (b.backtrack >= 0.1) append(" · ${pct(b.backtrack)} out-and-back")
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
                if (reason != null) {
                    Spacer(Modifier.height(8.dp))
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(8.dp))
                            .background(Tok.path.copy(alpha = 0.12f))
                            .border(1.dp, Tok.path.copy(alpha = 0.4f), RoundedCornerShape(8.dp))
                            .padding(horizontal = 10.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.Top,
                    ) {
                        Icon(CcIcons.Sparkles, contentDescription = null, tint = Tok.path, modifier = Modifier.size(15.dp).padding(top = 2.dp))
                        Spacer(Modifier.width(8.dp))
                        Text(reason, style = MaterialTheme.typography.bodySmall, color = Tok.text)
                    }
                }
            }
        }
        if (p.failedTries > 0) {
            Text(
                text = "${p.failedTries} of the tries returned no loop.",
                style = MaterialTheme.typography.bodySmall,
                color = Tok.muted,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 6.dp),
            )
        }
    }
}

private fun pct(f: Double) = "${(f * 100).roundToInt()}%"

@Composable
private fun RoutePreviewBody(
    name: String,
    distM: Long,
    ascentM: Int,
    hasElevation: Boolean,
    turnsCount: Int,
    points: List<Pt>,
    profileM: DoubleArray,
    step: Int,
    climbs: List<Climb>,
    elevationNote: String,
    thresholdNote: String?,
) {
    Text(name, style = MaterialTheme.typography.titleLarge, color = Tok.text)
    Spacer(Modifier.height(2.dp))
    Text(
        text = "$turnsCount turn cues · $elevationNote",
        style = MaterialTheme.typography.bodySmall,
        color = if (hasElevation) Tok.muted else Tok.warn,
    )
    Spacer(Modifier.height(10.dp))
    MetricStrip(
        listOf(
            MetricItem("Dist", "%.1f".format(distM / 1000.0), "km"),
            MetricItem("Ascent", if (hasElevation) "$ascentM" else "--", if (hasElevation) "m" else ""),
            MetricItem("Climbs", if (hasElevation) "${climbs.size}" else "--"),
        )
    )
    Spacer(Modifier.height(10.dp))
    RouteMap(
        points = points,
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp)),
        height = 220.dp,
    )
    if (hasElevation && profileM.size >= 2) {
        Spacer(Modifier.height(10.dp))
        ProfileChart(profile = profileM, step = step, climbs = climbs, modifier = Modifier.fillMaxWidth())
    }

    if (thresholdNote != null) {
        Spacer(Modifier.height(8.dp))
        Text(thresholdNote, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
    }

    if (hasElevation && climbs.isNotEmpty()) {
        Spacer(Modifier.height(12.dp))
        Text("CLIMBS (${climbs.size})", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
        Spacer(Modifier.height(6.dp))
        climbs.forEachIndexed { idx, c ->
            ClimbRow(idx + 1, c)
            if (idx < climbs.lastIndex) HorizontalDivider(color = Tok.divider)
        }
    }
}

@Composable
private fun ClimbRow(index: Int, c: Climb) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Chip("C$index", climbColor(c.avgX10))
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(
                text = "${km(c.lengthM.toLong())} · ${c.ascentM} m up",
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.SemiBold,
                color = Tok.text,
            )
            Text("Starts at ${km(c.startM)}", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
        }
        Column(horizontalAlignment = Alignment.End) {
            Text(
                text = "%.1f%% avg".format(c.avgX10 / 10.0),
                style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.SemiBold,
                color = climbColor(c.avgX10),
            )
            Text(
                text = "%.1f%% max".format(c.maxX10 / 10.0),
                style = MaterialTheme.typography.bodySmall,
                color = Tok.muted,
            )
        }
    }
}
