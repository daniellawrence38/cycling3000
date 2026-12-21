package cc700.app.ui

import android.Manifest
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Snackbar
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.app.data.ConnectionMode

private data class NavTab(val label: String, val icon: ImageVector)

private val TABS = listOf(
    NavTab("Unit", CcIcons.Unit),
    NavTab("Workouts", CcIcons.Workouts),
    NavTab("Routes", CcIcons.Routes),
    NavTab("Rides", CcIcons.Rides),
)

class MainActivity : ComponentActivity() {
    private val model: AppModel by viewModels()
    private val tabRequest = mutableIntStateOf(-1)

    private val permissions = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.any { !it }) model.say("Bluetooth permission is needed to reach the unit.")
        else model.connect()
    }

    @OptIn(ExperimentalMaterial3Api::class)
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Only on a fresh start: a recreated activity (rotation) still holds the same share intent.
        if (savedInstanceState == null) handle(intent)
        setContent {
            CcTheme {
                var tab by rememberSaveable { mutableIntStateOf(0) }
                var showSettings by rememberSaveable { mutableStateOf(false) }
                val req by tabRequest
                LaunchedEffect(req) {
                    if (req >= 0) {
                        tab = req
                        showSettings = false
                        tabRequest.intValue = -1
                    }
                }
                BackHandler(enabled = showSettings) { showSettings = false }

                val snack = remember { SnackbarHostState() }
                val msg by model.message.collectAsState()
                val busy by model.busy.collectAsState()
                val status by model.status.collectAsState()
                LaunchedEffect(msg) { msg?.let { snack.showSnackbar(it); model.messageShown() } }

                Scaffold(
                    containerColor = Tok.bg,
                    snackbarHost = {
                        SnackbarHost(snack) { data ->
                            Snackbar(
                                snackbarData = data,
                                containerColor = Tok.panelAlt,
                                contentColor = Tok.text,
                                actionColor = Tok.route,
                            )
                        }
                    },
                    topBar = {
                        Column(Modifier.background(Tok.bar)) {
                            TopAppBar(
                                colors = TopAppBarDefaults.topAppBarColors(
                                    containerColor = Tok.bar,
                                    titleContentColor = Tok.text,
                                    navigationIconContentColor = Tok.text,
                                    actionIconContentColor = Tok.muted,
                                ),
                                navigationIcon = {
                                    if (showSettings) {
                                        IconButton(onClick = { showSettings = false }) {
                                            Icon(CcIcons.Back, contentDescription = "Back", modifier = Modifier.size(22.dp))
                                        }
                                    }
                                },
                                title = {
                                    Text(
                                        text = if (showSettings) "Settings" else if (tab == 0) "CC700" else TABS[tab].label,
                                        style = MaterialTheme.typography.titleLarge,
                                    )
                                },
                                actions = {
                                    if (!showSettings) {
                                        TopConnectionPill(status = status, onClick = { tab = 0 })
                                        Spacer(Modifier.width(4.dp))
                                        IconButton(onClick = { showSettings = true }) {
                                            Icon(CcIcons.Settings, contentDescription = "Settings", modifier = Modifier.size(21.dp))
                                        }
                                    }
                                },
                            )
                            HorizontalDivider(color = Tok.divider)
                        }
                    },
                    bottomBar = {
                        if (!showSettings) {
                            Column {
                                HorizontalDivider(color = Tok.divider)
                                NavigationBar(containerColor = Tok.bar, tonalElevation = 0.dp) {
                                    TABS.forEachIndexed { i, item ->
                                        NavigationBarItem(
                                            selected = tab == i,
                                            onClick = { tab = i },
                                            icon = {
                                                Icon(
                                                    imageVector = item.icon,
                                                    contentDescription = item.label,
                                                    modifier = Modifier.size(22.dp),
                                                )
                                            },
                                            label = { Text(item.label, fontSize = 11.sp, maxLines = 1) },
                                            colors = NavigationBarItemDefaults.colors(
                                                selectedIconColor = Tok.route,
                                                selectedTextColor = Tok.text,
                                                indicatorColor = Tok.panelAlt,
                                                unselectedIconColor = Tok.muted,
                                                unselectedTextColor = Tok.muted,
                                            ),
                                        )
                                    }
                                }
                            }
                        }
                    },
                ) { pad ->
                    Column(Modifier.fillMaxSize().padding(pad)) {
                        busy?.let {
                            Column(Modifier.fillMaxWidth().background(Tok.bar)) {
                                LinearProgressIndicator(
                                    modifier = Modifier.fillMaxWidth(),
                                    color = Tok.route,
                                    trackColor = Tok.divider,
                                )
                                Row(
                                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 6.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Text("$it…", fontSize = 12.sp, color = Tok.muted)
                                }
                                HorizontalDivider(color = Tok.divider)
                            }
                        }
                        Box(Modifier.fillMaxSize()) {
                            if (showSettings) {
                                SettingsScreen(model)
                            } else {
                                when (tab) {
                                    0 -> UnitScreen(model)
                                    1 -> WorkoutsScreen(model)
                                    2 -> RoutesScreen(model, onOpenSettings = { showSettings = true })
                                    else -> RidesScreen(
                                        m = model,
                                        onOpenSettings = { showSettings = true },
                                        onOpenUnit = { tab = 0 },
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    override fun onStart() {
        super.onStart()
        // Reconnect to the bonded unit whenever the app comes to the front. Over BLE the permissions come
        // first (granted ones return at once); they are also what Add unit's scan needs.
        if (model.settings.value.mode == ConnectionMode.SIMULATED) model.connect() else askBle()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handle(intent)
    }

    private fun askBle() {
        val need = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S)
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        permissions.launch(need)
    }

    /** Share target: text is a workout; a shared file is a workout (JSON) or a route (GPX). */
    private fun handle(intent: Intent?) {
        if (intent?.action != Intent.ACTION_SEND) return
        val text = intent.getStringExtra(Intent.EXTRA_TEXT)
        @Suppress("DEPRECATION")
        val uri: Uri? = if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri::class.java)
        else intent.getParcelableExtra(Intent.EXTRA_STREAM)
        when {
            text != null -> { model.incomingWorkout.value = text; tabRequest.intValue = 1 }
            uri != null -> {
                val isGpx = intent.type?.contains("gpx") == true || uri.lastPathSegment?.endsWith(".gpx", true) == true
                if (isGpx) {
                    model.importGpx(uri, uri.lastPathSegment?.substringAfterLast('/')?.substringBeforeLast('.') ?: "Route")
                    tabRequest.intValue = 2
                } else {
                    // The sender's permission on the URI may be gone by now.
                    val shared = runCatching {
                        contentResolver.openInputStream(uri)?.use { it.readBytes().decodeToString() }
                    }.getOrNull()
                    if (shared == null) {
                        model.say("Could not read the shared file.")
                    } else {
                        model.incomingWorkout.value = shared
                        tabRequest.intValue = 1
                    }
                }
            }
        }
    }
}
