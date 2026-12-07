package cc700.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.app.data.ConnectionMode
import cc700.sync.FoundUnit
import cc700.sync.LinkState

@Composable
fun UnitScreen(m: AppModel) {
    val st by m.status.collectAsState()
    val found by m.found.collectAsState()
    val settings by m.settings.collectAsState()
    var forget by remember { mutableStateOf(false) }
    var pairTarget by remember { mutableStateOf<FoundUnit?>(null) }
    var ftpText by remember(st.ftp) { mutableStateOf(st.ftp?.toString() ?: "") }
    var showZones by remember { mutableStateOf(true) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(bottom = 24.dp),
    ) {
        sectionHeader("Head unit")
        item {
            val accent = when (st.state) {
                LinkState.CONNECTED -> when (st.unitState) {
                    1 -> Tok.bad
                    2 -> Tok.warn
                    else -> Tok.ok
                }
                LinkState.CONNECTING -> Tok.warn
                LinkState.DISCONNECTED -> if (st.needsRepair) Tok.bad else null
                else -> null
            }
            CcCard(accentColor = accent) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        Modifier
                            .size(44.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(Tok.bg)
                            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp)),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(CcIcons.Unit, contentDescription = null, tint = accent ?: Tok.route, modifier = Modifier.size(22.dp))
                    }
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text(
                            text = st.unit?.name ?: "No unit paired",
                            style = MaterialTheme.typography.titleLarge,
                            color = Tok.text,
                        )
                        if (st.unit?.address != null) {
                            Text(st.unit!!.address, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                    }
                    when (st.state) {
                        LinkState.NOT_PAIRED -> SolidStatusPill("NOT PAIRED", Tok.muted)
                        LinkState.DISCONNECTED -> if (st.needsRepair) SolidStatusPill("NOT RECOGNISED", Tok.bad) else SolidStatusPill("OFFLINE", Tok.muted)
                        LinkState.CONNECTING -> DashedStatusPill("CONNECTING", Tok.warn)
                        LinkState.CONNECTED -> when (st.unitState) {
                            1 -> SolidStatusPill("RECORDING", Tok.bad)
                            2 -> SolidStatusPill("PAUSED", Tok.warn)
                            else -> SolidStatusPill("CONNECTED", Tok.ok)
                        }
                    }
                }

                if (st.error != null) {
                    Spacer(Modifier.height(10.dp))
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(8.dp))
                            .background(Tok.bad.copy(alpha = 0.14f))
                            .border(1.dp, Tok.bad.copy(alpha = 0.45f), RoundedCornerShape(8.dp))
                            .padding(horizontal = 10.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Icon(CcIcons.Warning, contentDescription = null, tint = Tok.bad, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(8.dp))
                        Text(st.error!!, color = Tok.text, style = MaterialTheme.typography.bodySmall)
                    }
                }

                st.hello?.let { h ->
                    Spacer(Modifier.height(12.dp))
                    val battColor = when {
                        h.battery <= 15 -> Tok.bad
                        h.battery <= 30 -> Tok.warn
                        else -> Tok.ok
                    }
                    MetricStrip(
                        listOf(
                            MetricItem("Battery", "${h.battery}", "%", battColor),
                            MetricItem("Firmware", "v${h.fw}"),
                            MetricItem("Rides", "${st.rides.size}"),
                        )
                    )
                    Spacer(Modifier.height(12.dp))
                    CapacityBar(
                        label = "Workouts on unit",
                        used = st.workouts.size,
                        total = (st.workouts.size + h.workoutFree).coerceAtLeast(1),
                        barColor = Tok.route,
                    )
                    Spacer(Modifier.height(8.dp))
                    CapacityBar(
                        label = "Routes on unit",
                        used = st.routes.size,
                        total = (st.routes.size + h.routeFree).coerceAtLeast(1),
                        barColor = Tok.path,
                    )
                }

                Spacer(Modifier.height(14.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    when (st.state) {
                        LinkState.NOT_PAIRED -> {
                            Button(onClick = { m.scan() }, modifier = Modifier.weight(1f)) {
                                Icon(CcIcons.Bluetooth, contentDescription = null, modifier = Modifier.size(18.dp))
                                Spacer(Modifier.width(8.dp))
                                Text("Add unit")
                            }
                        }
                        LinkState.DISCONNECTED -> {
                            if (!st.needsRepair) {
                                Button(onClick = { m.connect() }, modifier = Modifier.weight(1f)) {
                                    Text("Connect")
                                }
                            }
                            OutlinedButton(
                                onClick = { forget = true },
                                modifier = if (st.needsRepair) Modifier.fillMaxWidth() else Modifier,
                            ) {
                                Text("Forget unit")
                            }
                        }
                        LinkState.CONNECTED -> {
                            Button(
                                onClick = { m.refresh() },
                                modifier = Modifier.weight(1f),
                                colors = ButtonDefaults.buttonColors(containerColor = Tok.panelAlt, contentColor = Tok.text),
                            ) {
                                Icon(CcIcons.Refresh, contentDescription = null, modifier = Modifier.size(16.dp))
                                Spacer(Modifier.width(6.dp))
                                Text("Refresh")
                            }
                            OutlinedButton(onClick = { m.disconnect() }) {
                                Text("Disconnect")
                            }
                            IconButton(onClick = { forget = true }) {
                                Icon(CcIcons.LinkOff, contentDescription = "Forget unit", tint = Tok.muted)
                            }
                        }
                        LinkState.CONNECTING -> {
                            OutlinedButton(onClick = { m.disconnect() }, modifier = Modifier.fillMaxWidth()) {
                                Text("Cancel")
                            }
                        }
                    }
                }
            }
        }

        if (st.needsRepair) {
            item {
                CcCard(accentColor = Tok.bad, containerColor = Tok.bar) {
                    Text("RE-PAIR REQUIRED", style = MaterialTheme.typography.labelMedium, color = Tok.bad)
                    Spacer(Modifier.height(6.dp))
                    Text(
                        text = "To pair again: tap Forget unit above, then on the unit open Menu → Phone → PAIR and choose Add unit within 60 s. (If the unit still lists this phone, forget it there too: Phone → menu → Forget phone.)",
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        }

        if (st.state == LinkState.NOT_PAIRED && found == null) {
            item {
                CcCard(containerColor = Tok.bar) {
                    Text("HOW TO PAIR", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                    Spacer(Modifier.height(6.dp))
                    Text(
                        text = if (settings.mode == ConnectionMode.SIMULATED) {
                            "Simulated unit configured at ${settings.simHost}:${settings.simPort} (Settings). Tap Add unit and enter passkey 123456."
                        } else {
                            "On the CC700 unit: open Menu → Phone → Pair. Then tap Add unit above and enter the 6-digit passkey shown on screen within 60 s."
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = Tok.muted,
                    )
                }
            }
        }

        found?.let { list ->
            sectionHeader(
                title = "Units found",
                badge = "${list.size}",
                action = { TextButton(onClick = { m.clearScan() }) { Text("Clear") } },
            )
            if (list.isEmpty()) {
                item {
                    EmptyStateCard(
                        icon = CcIcons.Bluetooth,
                        title = "No unit found",
                        body = "Ensure the 60 s pairing window is open on the CC700 (Menu → Phone → Pair), then scan again.",
                        actionLabel = "Scan again",
                        onAction = { m.scan() },
                    )
                }
            }
            items(list) { u ->
                CcCard(
                    onClick = { if (settings.mode == ConnectionMode.SIMULATED) pairTarget = u else m.pair(u, null) },
                ) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Icon(CcIcons.Bluetooth, contentDescription = null, tint = Tok.route, modifier = Modifier.size(20.dp))
                        Spacer(Modifier.width(12.dp))
                        Column(Modifier.weight(1f)) {
                            Text(u.name, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                            Text(u.address, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                        }
                        Chip("PAIR", Tok.route)
                        Spacer(Modifier.width(6.dp))
                        Icon(CcIcons.ChevronRight, contentDescription = null, tint = Tok.muted, modifier = Modifier.size(18.dp))
                    }
                }
            }
        }

        // Integrated FTP & Power Zones card (replaces the old single-field Profile tab)
        sectionHeader(
            title = "FTP & Power zones",
            action = {
                TextButton(onClick = { showZones = !showZones }) {
                    Text(if (showZones) "Hide zones" else "Show zones")
                }
            },
        )
        item {
            val parsedFtp = ftpText.toIntOrNull()
            val canEditFtp = st.connected && !st.recording
            val validFtp = parsedFtp != null && parsedFtp in 50..600
            val previewFtp = parsedFtp?.takeIf { it in 50..600 } ?: st.ftp ?: 200

            CcCard {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("Functional Threshold Power", style = MaterialTheme.typography.titleMedium, color = Tok.text)
                        Text(
                            text = when {
                                !st.connected -> "Connect to sync or change unit FTP"
                                st.recording -> "Locked while recording a ride"
                                else -> "50 to 600 W · Unit updates the loaded workout"
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = Tok.muted,
                        )
                    }
                    when {
                        st.connected && st.ftp != null && parsedFtp == st.ftp -> SolidStatusPill("${st.ftp} W", Tok.ok)
                        st.connected && st.recording -> SolidStatusPill("RECORDING", Tok.warn)
                        !st.connected -> SolidStatusPill("PREVIEW", Tok.muted)
                    }
                }

                Spacer(Modifier.height(12.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    OutlinedButton(
                        onClick = {
                            val cur = parsedFtp ?: st.ftp ?: 200
                            ftpText = (cur - 5).coerceIn(50, 600).toString()
                        },
                        enabled = canEditFtp,
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp),
                    ) {
                        Icon(CcIcons.Minus, contentDescription = "Decrease FTP by 5 W", modifier = Modifier.size(16.dp))
                    }

                    OutlinedTextField(
                        value = ftpText,
                        onValueChange = { ftpText = it.filter(Char::isDigit).take(3) },
                        label = { Text("FTP (W)") },
                        enabled = canEditFtp,
                        singleLine = true,
                        textStyle = MaterialTheme.typography.titleLarge.copy(textAlign = TextAlign.Center),
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                        modifier = Modifier.weight(1f),
                    )

                    OutlinedButton(
                        onClick = {
                            val cur = parsedFtp ?: st.ftp ?: 200
                            ftpText = (cur + 5).coerceIn(50, 600).toString()
                        },
                        enabled = canEditFtp,
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp),
                    ) {
                        Icon(CcIcons.Plus, contentDescription = "Increase FTP by 5 W", modifier = Modifier.size(16.dp))
                    }
                }

                Spacer(Modifier.height(10.dp))
                Button(
                    onClick = { parsedFtp?.let { m.setFtp(it) } },
                    enabled = canEditFtp && validFtp && parsedFtp != st.ftp,
                    modifier = Modifier.fillMaxWidth(),
                ) {
                    Text(if (st.ftp == null) "Save FTP to unit" else "Save to unit")
                }

                if (showZones) {
                    Spacer(Modifier.height(14.dp))
                    HorizontalDivider(color = Tok.divider)
                    Spacer(Modifier.height(10.dp))
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text("POWER ZONES", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                        Text("Based on $previewFtp W", style = MaterialTheme.typography.labelMedium, color = Tok.muted)
                    }
                    Spacer(Modifier.height(8.dp))
                    for (zr in zoneRanges(previewFtp)) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Chip("Z${zr.zone}", Tok.zone(zr.zone))
                            Spacer(Modifier.width(10.dp))
                            Text(zr.name, color = Tok.text, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
                            Text(zr.pctLabel, color = Tok.muted, style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(68.dp), textAlign = TextAlign.End)
                            Spacer(Modifier.width(10.dp))
                            Text(
                                text = zr.wattsLabel,
                                color = Tok.text,
                                style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum"),
                                modifier = Modifier.width(86.dp),
                                textAlign = TextAlign.End,
                            )
                        }
                    }
                }
            }
        }

        sectionHeader("Firmware")
        item { FirmwareSection() }
    }

    if (forget) {
        ConfirmDialog(
            title = "Forget unit?",
            text = "The phone drops its pairing. To pair again, also forget the phone on the unit (Menu → Phone → Forget).",
            confirmLabel = "Forget",
            onConfirm = { m.forget() },
            onDismiss = { forget = false },
        )
    }

    pairTarget?.let { u ->
        var key by remember { mutableStateOf("") }
        AlertDialog(
            onDismissRequest = { pairTarget = null },
            containerColor = Tok.panel,
            titleContentColor = Tok.text,
            textContentColor = Tok.muted,
            title = { Text("Enter passkey", style = MaterialTheme.typography.titleLarge) },
            text = {
                Column {
                    Text("Type the 6-digit passkey shown on ${u.name}.", style = MaterialTheme.typography.bodySmall, color = Tok.muted)
                    Spacer(Modifier.height(10.dp))
                    OutlinedTextField(
                        value = key,
                        onValueChange = { key = it.filter(Char::isDigit).take(6) },
                        label = { Text("6 digits shown on the unit") },
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.NumberPassword),
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth().testTag("passkey"),
                    )
                }
            },
            confirmButton = {
                Button(onClick = { m.pair(u, key); pairTarget = null }, enabled = key.length == 6) { Text("Pair") }
            },
            dismissButton = {
                TextButton(onClick = { pairTarget = null }) { Text("Cancel") }
            },
        )
    }
}
