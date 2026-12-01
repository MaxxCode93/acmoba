package cu.maxwell.fluxcopy

import android.Manifest
import android.annotation.SuppressLint
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Bolt
import androidx.compose.material.icons.rounded.MonitorHeart
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import cu.maxwell.fluxcopy.service.FluxCopyTransferService
import cu.maxwell.fluxcopy.ui.FluxCopyViewModel
import cu.maxwell.fluxcopy.ui.screens.DashboardScreen
import cu.maxwell.fluxcopy.ui.screens.MonitorScreen
import cu.maxwell.fluxcopy.ui.screens.SettingsScreen
import cu.maxwell.fluxcopy.ui.theme.FluxCopyColors
import cu.maxwell.fluxcopy.ui.theme.FluxCopyTheme
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

class MainActivity : ComponentActivity() {

    private val viewModel: FluxCopyViewModel by viewModels()

    private val permissionLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) {
        viewModel.refreshSystemStatus()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val launchedByPc = handleRemoteLaunchIntent(intent)
        if (!launchedByPc) {
            requestStartupPermissionsIfNeeded()
        }

        setContent {
            FluxCopyTheme {
                FluxCopyRootShell(
                    viewModel = viewModel,
                    onRequestStoragePermission = { requestAllFilesPermission() },
                    onRequestBatteryExemption = { requestBatteryOptimizationExemption() }
                )
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        handleRemoteLaunchIntent(intent)
    }

    override fun onResume() {
        super.onResume()
        viewModel.refreshSystemStatus()
    }

    private fun handleRemoteLaunchIntent(intent: Intent?): Boolean {
        if (intent?.getBooleanExtra(EXTRA_REMOTE_START, false) == true) {
            intent.removeExtra(EXTRA_REMOTE_START)
            FluxCopyTransferService.startRemote(this)
            val tracker = (application as FluxCopyApplication).telemetryTracker
            lifecycleScope.launch {
                withTimeoutOrNull(2500L) {
                    tracker.state.first { it.isRunning }
                }
                delay(120L)
                moveTaskToBack(true)
            }
            return true
        }
        return false
    }

    companion object {
        const val EXTRA_REMOTE_START = "cu.maxwell.fluxcopy.EXTRA_REMOTE_START"
    }

    private fun requestStartupPermissionsIfNeeded() {
        val toRequest = mutableListOf<String>()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS)
                != PackageManager.PERMISSION_GRANTED
            ) {
                toRequest.add(Manifest.permission.POST_NOTIFICATIONS)
            }
        }
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.READ_EXTERNAL_STORAGE)
                != PackageManager.PERMISSION_GRANTED
            ) {
                toRequest.add(Manifest.permission.READ_EXTERNAL_STORAGE)
            }
            if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.Q &&
                ContextCompat.checkSelfPermission(this, Manifest.permission.WRITE_EXTERNAL_STORAGE)
                != PackageManager.PERMISSION_GRANTED
            ) {
                toRequest.add(Manifest.permission.WRITE_EXTERNAL_STORAGE)
            }
        }
        if (toRequest.isNotEmpty()) {
            permissionLauncher.launch(toRequest.toTypedArray())
        }
    }

    private fun requestAllFilesPermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                val intent = Intent(
                    Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:$packageName")
                )
                startActivity(intent)
            } catch (_: Throwable) {
                startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
            }
        } else {
            requestStartupPermissionsIfNeeded()
        }
    }

    @SuppressLint("BatteryLife")
    private fun requestBatteryOptimizationExemption() {
        try {
            val intent = Intent(
                Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                Uri.parse("package:$packageName")
            )
            startActivity(intent)
        } catch (_: Throwable) {
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun FluxCopyRootShell(
    viewModel: FluxCopyViewModel,
    onRequestStoragePermission: () -> Unit,
    onRequestBatteryExemption: () -> Unit
) {
    val settings by viewModel.settings.collectAsState()
    val telemetry by viewModel.telemetry.collectAsState()
    val systemStatus by viewModel.systemStatus.collectAsState()

    var selectedTab by rememberSaveable { mutableIntStateOf(0) }

    Scaffold(
        containerColor = FluxCopyColors.Background,
        topBar = {
            TopAppBar(
                title = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Image(
                            painter = painterResource(id = R.drawable.ic_launcher_foreground),
                            contentDescription = "FluxCopy",
                            modifier = Modifier.size(32.dp)
                        )
                        Spacer(Modifier.width(8.dp))
                        Text(
                            text = "FLUXCOPY",
                            fontWeight = FontWeight.ExtraBold,
                            color = FluxCopyColors.TextPrimary
                        )
                    }
                },
                colors = TopAppBarDefaults.topAppBarColors(
                    containerColor = FluxCopyColors.Background
                )
            )
        },
        bottomBar = {
            NavigationBar(containerColor = FluxCopyColors.Surface) {
                NavigationBarItem(
                    selected = selectedTab == 0,
                    onClick = { selectedTab = 0 },
                    icon = { Icon(Icons.Rounded.Bolt, contentDescription = null) },
                    label = { Text("Motor") }
                )
                NavigationBarItem(
                    selected = selectedTab == 1,
                    onClick = { selectedTab = 1 },
                    icon = { Icon(Icons.Rounded.MonitorHeart, contentDescription = null) },
                    label = { Text("Monitor") }
                )
                NavigationBarItem(
                    selected = selectedTab == 2,
                    onClick = { selectedTab = 2 },
                    icon = { Icon(Icons.Rounded.Tune, contentDescription = null) },
                    label = { Text("Ajustes") }
                )
            }
        }
    ) { padding ->
        Box(modifier = Modifier.padding(padding)) {
            when (selectedTab) {
                0 -> DashboardScreen(
                    settings = settings,
                    telemetry = telemetry,
                    systemStatus = systemStatus,
                    onToggleServer = { viewModel.toggleServer() },
                    onRotatePin = { viewModel.rotatePin() },
                    onRefreshEndpoints = { viewModel.refreshSystemStatus() },
                    onRequestStoragePermission = onRequestStoragePermission,
                    onRequestBatteryExemption = onRequestBatteryExemption
                )
                1 -> MonitorScreen(
                    telemetry = telemetry,
                    onResetCounters = { viewModel.resetTelemetryCounters() }
                )
                2 -> SettingsScreen(
                    settings = settings,
                    systemStatus = systemStatus,
                    isServerRunning = telemetry.isRunning,
                    onPortChange = { viewModel.updatePort(it) },
                    onBufferChange = { viewModel.setBufferProfile(it) },
                    onMaxWorkersChange = { viewModel.setMaxWorkers(it) },
                    onUpdateSettings = { viewModel.updateSettings(it) },
                    onRunBenchmark = { viewModel.runDiskBenchmark() }
                )
            }
        }
    }
}
