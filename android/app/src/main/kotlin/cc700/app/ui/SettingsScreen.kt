package cc700.app.ui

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
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.RadioButton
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
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import cc700.app.data.ConnectionMode
import cc700.app.data.RouterChoice
import cc700.route.assist.AssistPlanner
import cc700.route.plan.defaultSpeedKmh
import cc700.sync.ClimbThresholds
import cc700.sync.ElevationSource
import java.util.Locale
import kotlin.math.roundToInt

@Composable
fun SettingsScreen(m: AppModel) {
    val s by m.settings.collectAsState()
    val hasKey by m.hasKey.collectAsState()
    val hasAssist by m.hasAssistKey.collectAsState()
    val hasOrs by m.hasOrsKey.collectAsState()
    val hasGithub by m.hasGithubKey.collectAsState()
    var key by remember { mutableStateOf("") }
    var assistKey by remember { mutableStateOf("") }
    var orsKey by remember { mutableStateOf("") }
    var githubKey by remember { mutableStateOf("") }
    var confirmRemoveKey by remember { mutableStateOf(false) }
    var confirmRemoveAssist by remember { mutableStateOf(false) }
    var confirmRemoveOrs by remember { mutableStateOf(false) }
    var confirmRemoveGithub by remember { mutableStateOf(false) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(bottom = 28.dp),
    ) {
        sectionHeader("Intervals.icu")
        item {
            CcCard {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Icon(CcIcons.Key, contentDescription = null, tint = if (hasKey) Tok.ok else Tok.muted, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(10.dp))
                    Column(Modifier.weight(1f)) {
                        Text("Personal API key", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text("Intervals.icu → Settings → Developer Settings", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    }
                    if (hasKey) SolidStatusPill("CONFIGURED", Tok.ok) else SolidStatusPill("NOT SET", Tok.muted)
                }
                Spacer(Modifier.height(12.dp))
                OutlinedTextField(
                    value = key,
                    onValueChange = { key = it },
                    label = { Text(if (hasKey) "Replace API key" else "API key") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(
                        onClick = { m.saveKey(key); key = "" },
                        enabled = key.isNotBlank(),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Save key")
                    }
                    if (hasKey) {
                        OutlinedButton(onClick = { confirmRemoveKey = true }) {
                            Text("Remove", color = Tok.bad)
                        }
                    }
                }
                Spacer(Modifier.height(8.dp))
                Text(
                    text = "Stored encrypted on this phone only via Android Keystore.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }

        sectionHeader("Ask AI (OpenRouter)")
        item {
            CcCard(accentColor = Tok.path) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Icon(CcIcons.Sparkles, contentDescription = null, tint = if (hasAssist) Tok.path else Tok.muted, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(10.dp))
                    Column(Modifier.weight(1f)) {
                        Text("OpenRouter API key", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text("openrouter.ai → Keys (DeepSeek, Flash, etc.)", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    }
                    if (hasAssist) SolidStatusPill("CONFIGURED", Tok.ok) else SolidStatusPill("NOT SET", Tok.muted)
                }
                Spacer(Modifier.height(12.dp))
                OutlinedTextField(
                    value = assistKey,
                    onValueChange = { assistKey = it },
                    label = { Text(if (hasAssist) "Replace OpenRouter key" else "OpenRouter API key") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(
                        onClick = { m.saveAssistKey(assistKey); assistKey = "" },
                        enabled = assistKey.isNotBlank(),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Save key")
                    }
                    if (hasAssist) {
                        OutlinedButton(onClick = { confirmRemoveAssist = true }) {
                            Text("Remove", color = Tok.bad)
                        }
                    }
                }
                Spacer(Modifier.height(14.dp))
                HorizontalDivider(color = Tok.divider)
                Spacer(Modifier.height(12.dp))
                var model by remember(s.assistModel) { mutableStateOf(s.assistModel) }
                OutlinedTextField(
                    value = model,
                    onValueChange = { model = it.trim() },
                    label = { Text("Model ID") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(
                        onClick = { m.updateSettings { it.copy(assistModel = model) } },
                        enabled = model.contains('/') && model != s.assistModel,
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Set model")
                    }
                    if (s.assistModel != AssistPlanner.DEFAULT_MODEL) {
                        OutlinedButton(onClick = { m.updateSettings { it.copy(assistModel = AssistPlanner.DEFAULT_MODEL) } }) {
                            Text("Default")
                        }
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    text = "Any OpenRouter model ID that supports tool calling. Default: ${AssistPlanner.DEFAULT_MODEL}. Stored encrypted on this phone only.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }

        sectionHeader("Firmware builds (GitHub)")
        item {
            CcCard {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Icon(CcIcons.Key, contentDescription = null, tint = if (hasGithub) Tok.ok else Tok.muted, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(10.dp))
                    Column(Modifier.weight(1f)) {
                        Text("GitHub token", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text("GitHub → Settings → Developer settings → Fine-grained tokens", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    }
                    if (hasGithub) SolidStatusPill("CONFIGURED", Tok.ok) else SolidStatusPill("NOT SET", Tok.muted)
                }
                Spacer(Modifier.height(12.dp))
                OutlinedTextField(
                    value = githubKey,
                    onValueChange = { githubKey = it },
                    label = { Text(if (hasGithub) "Replace GitHub token" else "GitHub token") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(
                        onClick = { m.saveGithubKey(githubKey); githubKey = "" },
                        enabled = githubKey.isNotBlank(),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Save token")
                    }
                    if (hasGithub) {
                        OutlinedButton(onClick = { confirmRemoveGithub = true }) {
                            Text("Remove", color = Tok.bad)
                        }
                    }
                }
                Spacer(Modifier.height(8.dp))
                Text(
                    text = "Fine-grained token, repository cycling3000 only, permission Actions: read. Used only to download firmware builds. Stored encrypted on this phone only.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }

        sectionHeader("Route planner")
        item {
            CcCard {
                Text("ROUTING SERVICE", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                Spacer(Modifier.height(4.dp))
                RouterChoice.entries.forEachIndexed { idx, r ->
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { m.updateSettings { it.copy(planRouter = r) } }
                            .padding(vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        RadioButton(
                            selected = s.planRouter == r,
                            onClick = { m.updateSettings { it.copy(planRouter = r) } },
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(r.label, style = MaterialTheme.typography.bodyMedium, color = Tok.text, modifier = Modifier.weight(1f))
                    }
                    if (idx < RouterChoice.entries.lastIndex) HorizontalDivider(color = Tok.divider)
                }

                Spacer(Modifier.height(12.dp))
                HorizontalDivider(color = Tok.divider)
                Spacer(Modifier.height(12.dp))
                val speed = s.planSpeedKmh ?: defaultSpeedKmh(s.planProfile)
                IntThresholdField("Average planning speed (km/h)", speed.roundToInt()) { v ->
                    if (v in 5..50) m.updateSettings { it.copy(planSpeedKmh = v.toDouble()) }
                }
                Spacer(Modifier.height(4.dp))
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = if (s.planSpeedKmh == null) "Using default for ${s.planProfile.name.lowercase()} (5–50 km/h)."
                        else "Turns your ride duration into target distance.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                        modifier = Modifier.weight(1f),
                    )
                    if (s.planSpeedKmh != null) {
                        TextButton(onClick = { m.updateSettings { it.copy(planSpeedKmh = null) } }) {
                            Text("Use default")
                        }
                    }
                }

                Spacer(Modifier.height(12.dp))
                HorizontalDivider(color = Tok.divider)
                Spacer(Modifier.height(12.dp))
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("OpenRouteService key (optional)", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text("openrouteservice.org → Dashboard → Tokens", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    }
                    if (hasOrs) SolidStatusPill("CONFIGURED", Tok.ok) else SolidStatusPill("NOT SET", Tok.muted)
                }
                Spacer(Modifier.height(10.dp))
                OutlinedTextField(
                    value = orsKey,
                    onValueChange = { orsKey = it },
                    label = { Text(if (hasOrs) "Replace OpenRouteService key" else "OpenRouteService key") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(10.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(
                        onClick = { m.saveOrsKey(orsKey); orsKey = "" },
                        enabled = orsKey.isNotBlank(),
                        modifier = Modifier.weight(1f),
                    ) {
                        Text("Save key")
                    }
                    if (hasOrs) {
                        OutlinedButton(onClick = { confirmRemoveOrs = true }) {
                            Text("Remove", color = Tok.bad)
                        }
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text(
                    text = "Needed only when OpenRouteService is selected above, or for Ask AI to look up named places.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }

        sectionHeader(
            title = "Climb detection",
            action = {
                if (s.thresholds != ClimbThresholds()) {
                    TextButton(onClick = { m.updateSettings { it.copy(thresholds = ClimbThresholds()) } }) {
                        Text("Reset defaults")
                    }
                }
            },
        )
        item {
            CcCard {
                IntThresholdField("Minimum length (m)", s.thresholds.minLenM) { v ->
                    m.updateSettings { it.copy(thresholds = it.thresholds.copy(minLenM = v)) }
                }
                Spacer(Modifier.height(8.dp))
                IntThresholdField("Minimum ascent (m)", s.thresholds.minAscentM) { v ->
                    m.updateSettings { it.copy(thresholds = it.thresholds.copy(minAscentM = v)) }
                }
                Spacer(Modifier.height(8.dp))
                DecimalThresholdField("Minimum average grade (%)", s.thresholds.minGradePct) { v ->
                    m.updateSettings { it.copy(thresholds = it.thresholds.copy(minGradePct = v)) }
                }
                Spacer(Modifier.height(8.dp))
                Text(
                    text = "Applies to GPX routes imported from now on.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }

        sectionHeader("Elevation source")
        item {
            CcCard {
                ElevationSource.entries.forEachIndexed { idx, e ->
                    val (title, desc) = when (e) {
                        ElevationSource.AUTO -> "Auto (GA 5 m → SRTM → File)" to "Tries Geoscience Australia 5 m LiDAR first, then SRTM 30 m, then GPX elevation."
                        ElevationSource.SRTM -> "SRTM 30 m → File" to "Uses Open Topo Data 30 m global elevation, falling back to the GPX file."
                        ElevationSource.FILE -> "GPX file only" to "Uses elevations embedded directly in the imported GPX file."
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable { m.updateSettings { it.copy(elevation = e) } }
                            .padding(vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        RadioButton(
                            selected = s.elevation == e,
                            onClick = { m.updateSettings { it.copy(elevation = e) } },
                        )
                        Spacer(Modifier.width(8.dp))
                        Column(Modifier.weight(1f)) {
                            Text(title, style = MaterialTheme.typography.bodyLarge, color = Tok.text)
                            Text(desc, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                    }
                    if (idx < ElevationSource.entries.lastIndex) HorizontalDivider(color = Tok.divider)
                }
            }
        }

        sectionHeader("Connection mode")
        item {
            CcCard {
                SegmentedToggle(
                    options = listOf("Bluetooth", "Simulated (simunit)"),
                    selectedIndex = if (s.mode == ConnectionMode.BLE) 0 else 1,
                    onSelect = { idx ->
                        val next = if (idx == 0) ConnectionMode.BLE else ConnectionMode.SIMULATED
                        m.updateSettings { it.copy(mode = next) }
                    },
                )
                if (s.mode == ConnectionMode.SIMULATED) {
                    Spacer(Modifier.height(14.dp))
                    HorizontalDivider(color = Tok.divider)
                    Spacer(Modifier.height(12.dp))
                    Text("SIMULATOR / TEST SERVER", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                    Spacer(Modifier.height(8.dp))
                    var host by remember(s.simHost) { mutableStateOf(s.simHost) }
                    var base by remember(s.intervalsBase) { mutableStateOf(s.intervalsBase) }

                    OutlinedTextField(
                        value = host,
                        onValueChange = { host = it },
                        label = { Text("simunit host") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Spacer(Modifier.height(8.dp))
                    IntThresholdField("simunit port", s.simPort) { v ->
                        m.updateSettings { it.copy(simHost = host.trim(), simPort = v) }
                    }
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = base,
                        onValueChange = { base = it },
                        label = { Text("Intervals.icu server URL") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth(),
                    )
                    Spacer(Modifier.height(10.dp))
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(
                            onClick = { m.updateSettings { it.copy(simHost = host.trim(), intervalsBase = base.trim().trimEnd('/')) } },
                            modifier = Modifier.weight(1f),
                        ) {
                            Text("Apply")
                        }
                        OutlinedButton(
                            onClick = {
                                m.updateSettings { it.copy(intervalsBase = "https://intervals.icu") }
                                base = "https://intervals.icu"
                            },
                        ) {
                            Text("Real server")
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    Text(
                        text = "From an Android emulator, the host machine is 10.0.2.2. Forget the unit before switching between Bluetooth and Simulated.",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        }

        sectionHeader("About")
        item {
            CcCard(containerColor = Tok.bar) {
                Text("CC700 Companion", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                Spacer(Modifier.height(2.dp))
                Text(
                    text = "v0.1.0 · Coach v1 workouts, route planning & Ask AI, GPX routes with DEM climbs, and Intervals.icu FIT sync.",
                    style = MaterialTheme.typography.bodySmall,
                    color = Tok.muted,
                )
            }
        }
    }

    if (confirmRemoveKey) {
        ConfirmDialog(
            title = "Remove Intervals.icu key?",
            text = "Pending rides will pause uploading until a new Intervals.icu API key is saved.",
            confirmLabel = "Remove",
            onConfirm = { m.clearKey() },
            onDismiss = { confirmRemoveKey = false },
        )
    }

    if (confirmRemoveAssist) {
        ConfirmDialog(
            title = "Remove OpenRouter key?",
            text = "Ask AI route planning will be disabled until an OpenRouter API key is saved again.",
            confirmLabel = "Remove",
            onConfirm = { m.clearAssistKey() },
            onDismiss = { confirmRemoveAssist = false },
        )
    }

    if (confirmRemoveGithub) {
        ConfirmDialog(
            title = "Remove GitHub token?",
            text = "Downloading firmware builds from GitHub will stop working until a token is saved again. Choosing a file still works.",
            confirmLabel = "Remove",
            onConfirm = { m.clearGithubKey() },
            onDismiss = { confirmRemoveGithub = false },
        )
    }

    if (confirmRemoveOrs) {
        ConfirmDialog(
            title = "Remove OpenRouteService key?",
            text = "OpenRouteService routing and named-place lookups for Ask AI will stop working until a new key is saved.",
            confirmLabel = "Remove",
            onConfirm = { m.clearOrsKey() },
            onDismiss = { confirmRemoveOrs = false },
        )
    }
}

@Composable
private fun IntThresholdField(label: String, value: Int, onDone: (Int) -> Unit) {
    var t by remember(value) { mutableStateOf(value.toString()) }
    val parsed = t.toIntOrNull()
    Row(verticalAlignment = Alignment.CenterVertically) {
        OutlinedTextField(
            value = t,
            onValueChange = { t = it.filter(Char::isDigit).take(5) },
            label = { Text(label) },
            singleLine = true,
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
            modifier = Modifier.weight(1f),
        )
        Spacer(Modifier.width(6.dp))
        TextButton(
            onClick = { parsed?.let(onDone) },
            enabled = parsed != null && parsed != value,
        ) {
            Text("Set")
        }
    }
}

@Composable
private fun DecimalThresholdField(label: String, value: Double, onDone: (Double) -> Unit) {
    val formatted = remember(value) { String.format(Locale.US, "%.1f", value) }
    var t by remember(formatted) { mutableStateOf(formatted) }
    val parsed = t.toDoubleOrNull()?.let { Math.round(it * 10.0) / 10.0 }
    Row(verticalAlignment = Alignment.CenterVertically) {
        OutlinedTextField(
            value = t,
            onValueChange = { input ->
                val clean = buildString {
                    var dot = false
                    for (c in input) {
                        if (c.isDigit()) append(c)
                        else if (c == '.' && !dot) { append(c); dot = true }
                    }
                }.take(4)
                t = clean
            },
            label = { Text(label) },
            singleLine = true,
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal),
            modifier = Modifier.weight(1f),
        )
        Spacer(Modifier.width(6.dp))
        TextButton(
            onClick = { parsed?.let { onDone(it.coerceIn(0.5, 30.0)) } },
            enabled = parsed != null && parsed in 0.5..30.0 && Math.abs(parsed - value) > 0.05,
        ) {
            Text("Set")
        }
    }
}
