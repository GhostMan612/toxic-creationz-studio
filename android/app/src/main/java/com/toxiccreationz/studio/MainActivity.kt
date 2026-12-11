package com.toxiccreationz.studio

import android.content.Context
import android.os.Bundle
import android.webkit.WebView
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import kotlinx.coroutines.delay
import org.json.JSONObject

private val Bg = Color(0xFF0E1117)
private val Panel = Color(0xFF151A23)
private val Line = Color(0xFF2B3342)
private val TextMain = Color(0xFFE6EDF3)
private val Muted = Color(0xFF8B949E)
private val Rec = Color(0xFFF25C3B)
private val Active = Color(0xFF2DD4BF)
private val Amber = Color(0xFFF5A524)
private val Purple = Color(0xFFA78BFA)

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme(
                colorScheme = darkColorScheme(
                    primary = Active,
                    background = Bg,
                    surface = Panel,
                    onPrimary = Color(0xFF04211D),
                    onSurface = TextMain,
                    onBackground = TextMain,
                )
            ) {
                Surface(Modifier.fillMaxSize(), color = Bg) { TcsApp() }
            }
        }
    }

    override fun onPause() {
        // Keep the Oboe stream warm, but never leave the sequencer running
        // while the activity is not in front.
        AudioBridge.nativeSetSequencerPlaying(false)
        super.onPause()
    }

    override fun onDestroy() {
        AudioBridge.nativeStop()
        super.onDestroy()
    }
}

private fun isPrivateLanHost(host: String): Boolean {
    val parts = host.trim().split(".")
    if (parts.size != 4) return false
    val octets = parts.map { it.toIntOrNull() ?: return false }
    if (octets.any { it !in 0..255 }) return false
    val (a, b) = octets
    return a == 10 || (a == 172 && b in 16..31) || (a == 192 && b == 168)
}

private fun stepColour(step: Int): Color = when {
    step < 4 -> Color(0xFFD93829)
    step < 8 -> Color(0xFFE87A24)
    step < 12 -> Color(0xFFE5C138)
    else -> Color(0xFFE8E4D8)
}

@Composable
private fun TcsApp() {
    var tab by remember { mutableIntStateOf(0) }
    var telemetry by remember { mutableStateOf("{}") }

    LaunchedEffect(Unit) {
        runCatching { AudioBridge.nativeStart() }
        while (true) {
            telemetry = runCatching { AudioBridge.nativeGetTelemetryJson() }.getOrDefault("{}")
            delay(500)
        }
    }

    Scaffold(
        containerColor = Bg,
        bottomBar = {
            NavigationBar(containerColor = Panel) {
                listOf("808", "LAN", "DEBUG").forEachIndexed { index, label ->
                    NavigationBarItem(
                        selected = tab == index,
                        onClick = { tab = index },
                        icon = { Text("\u25CF") },
                        label = { Text(label) },
                    )
                }
            }
        },
    ) { padding ->
        Column(Modifier.padding(padding).fillMaxSize().padding(12.dp)) {
            when (tab) {
                0 -> SequencerTab(telemetry)
                1 -> LanTab()
                else -> DiagnosticsTab(telemetry)
            }
        }
    }
}

@Composable
private fun SequencerTab(telemetry: String) {
    val voiceNames = listOf("BD", "SD", "LT", "MT", "HT", "RS", "CP", "CH")
    var selectedVoice by remember { mutableIntStateOf(0) }
    var stepMask by remember { mutableIntStateOf(0) }
    var playing by remember { mutableStateOf(false) }
    var bpm by remember { mutableFloatStateOf(120f) }
    var pulses by remember { mutableIntStateOf(5) }

    fun refreshSteps() {
        stepMask = runCatching { AudioBridge.nativeGetStepMask(0, selectedVoice) }.getOrDefault(0)
    }
    LaunchedEffect(selectedVoice) { refreshSteps() }

    val telemetryObject = remember(telemetry) { runCatching { JSONObject(telemetry) }.getOrNull() }
    val pill = "Oboe \u2022 ${telemetryObject?.optString("audioApi") ?: "?"} \u2022 " +
        "${telemetryObject?.optInt("sampleRate") ?: 0} Hz \u2022 " +
        "${telemetryObject?.optInt("framesPerBurst") ?: 0} frames"

    Text(pill, color = Muted, fontSize = 12.sp)
    Spacer(Modifier.height(8.dp))

    for (row in 0 until 2) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (col in 0 until 4) {
                val index = row * 4 + col
                Button(
                    onClick = {
                        selectedVoice = index
                        AudioBridge.nativeTriggerVoice(index, 1.0f)
                    },
                    modifier = Modifier.weight(1f).height(52.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (selectedVoice == index) Active.copy(alpha = 0.35f) else Panel,
                        contentColor = TextMain,
                    ),
                ) { Text(voiceNames[index], fontWeight = FontWeight.Bold) }
            }
        }
        Spacer(Modifier.height(6.dp))
    }

    Spacer(Modifier.height(4.dp))
    Text("16-STEP \u2014 ${voiceNames[selectedVoice]}", color = Muted, fontSize = 12.sp)
    Spacer(Modifier.height(4.dp))

    Row(Modifier.fillMaxWidth().height(40.dp), horizontalArrangement = Arrangement.spacedBy(2.dp)) {
        for (step in 0 until 16) {
            val on = (stepMask shr step) and 1 == 1
            Box(
                Modifier.weight(1f).fillMaxSize().padding(1.dp)
                    .background(if (on) stepColour(step) else Panel, RoundedCornerShape(3.dp))
                    .clickable {
                        AudioBridge.nativeToggleStep(0, selectedVoice, step)
                        refreshSteps()
                    }
            )
        }
    }

    Spacer(Modifier.height(10.dp))
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        Button(
            onClick = {
                playing = !playing
                AudioBridge.nativeSetSequencerPlaying(playing)
            },
            modifier = Modifier.weight(1f).height(52.dp),
            colors = ButtonDefaults.buttonColors(containerColor = if (playing) Rec else Panel),
        ) { Text(if (playing) "STOP" else "PLAY", fontWeight = FontWeight.Bold) }

        OutlinedButton(
            onClick = {
                AudioBridge.nativeApplyEuclidean(0, selectedVoice, pulses)
                refreshSteps()
            },
            modifier = Modifier.weight(1f).height(52.dp),
        ) { Text("EUCLID $pulses") }
    }

    Spacer(Modifier.height(8.dp))
    Text("BPM ${bpm.toInt()}  \u2022  swing ${(0.50f + 0.01f).toString().take(4)}", color = Muted, fontSize = 12.sp)
    Slider(
        value = bpm,
        onValueChange = {
            bpm = it
            AudioBridge.nativeSetBpm(it.toDouble())
        },
        valueRange = 60f..200f,
    )
    Slider(
        value = pulses.toFloat(),
        onValueChange = { pulses = it.toInt() },
        valueRange = 3f..13f,
        steps = 9,
    )
    Text("Tap a voice pad to select it for the step row.", color = Muted, fontSize = 11.sp)
}

@Composable
private fun LanTab() {
    val context = LocalContext.current
    val prefs = remember { context.getSharedPreferences("tcs_lan", Context.MODE_PRIVATE) }
    var host by remember { mutableStateOf(prefs.getString("host", "192.168.1.10") ?: "192.168.1.10") }
    var port by remember { mutableStateOf(prefs.getString("port", "9460") ?: "9460") }
    var pin by remember { mutableStateOf("") }
    var url by remember { mutableStateOf<String?>(null) }
    var pinForLoad by remember { mutableStateOf("") }
    var error by remember { mutableStateOf<String?>(null) }

    Column(Modifier.fillMaxSize()) {
        OutlinedTextField(host, { host = it }, label = { Text("DAW LAN IP") }, singleLine = true)
        Spacer(Modifier.height(6.dp))
        OutlinedTextField(port, { port = it }, label = { Text("Port") }, singleLine = true)
        Spacer(Modifier.height(6.dp))
        OutlinedTextField(pin, { pin = it.filter(Char::isDigit).take(6) },
            label = { Text("6-digit PIN (optional pre-fill)") }, singleLine = true)
        Spacer(Modifier.height(6.dp))
        Button(
            onClick = {
                if (!isPrivateLanHost(host)) {
                    error = "Use a private LAN address (10.x, 172.16-31.x, 192.168.x)."
                    url = null
                } else {
                    prefs.edit().putString("host", host).putString("port", port).apply()
                    error = null
                    pinForLoad = pin
                    url = "http://$host:${port.toIntOrNull() ?: 9460}"
                }
            },
            modifier = Modifier.fillMaxWidth().height(48.dp),
        ) { Text("OPEN COMPANION") }

        error?.let {
            Spacer(Modifier.height(4.dp))
            Text(it, color = Rec, fontSize = 12.sp)
        }

        Spacer(Modifier.height(8.dp))
        url?.let { target ->
            AndroidView(
                modifier = Modifier.fillMaxWidth().weight(1f),
                factory = { ctx ->
                    WebView(ctx).apply {
                        settings.javaScriptEnabled = true
                        settings.domStorageEnabled = true
                    }
                },
                update = { view ->
                    if (view.url != target) {
                        if (pinForLoad.isNotEmpty()) view.loadUrl(target, mapOf("X-TCS-PIN" to pinForLoad))
                        else view.loadUrl(target)
                    }
                },
            )
        } ?: Text("The companion's own PIN keypad also asks for the PIN after the page opens.",
            color = Muted, fontSize = 12.sp)
    }
}

@Composable
private fun DiagnosticsTab(telemetry: String) {
    val obj = remember(telemetry) { runCatching { JSONObject(telemetry) }.getOrNull() }
    val peak = obj?.optDouble("peakDb", -120.0) ?: -120.0
    val normalised = ((peak + 60.0) / 60.0).coerceIn(0.0, 1.0).toFloat()

    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
        Text("ENGINE DIAGNOSTICS", fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(8.dp))
        Text("Audio API: ${obj?.optString("audioApi") ?: "?"}", color = Muted)
        Text("Running: ${obj?.optBoolean("running") ?: false}", color = Muted)
        Text("Sample rate: ${obj?.optInt("sampleRate") ?: 0} Hz", color = Muted)
        Text("Frames per burst: ${obj?.optInt("framesPerBurst") ?: 0}", color = Muted)
        Text("Current step: ${obj?.optInt("currentStep") ?: -1}", color = Muted)
        Text("Peak: %.1f dB".format(peak), color = Muted)
        Spacer(Modifier.height(6.dp))
        LinearProgressIndicator(progress = { normalised }, modifier = Modifier.fillMaxWidth())
        Spacer(Modifier.height(14.dp))
        Button(
            onClick = {
                AudioBridge.nativeStop()
                AudioBridge.nativeStart()
            },
            modifier = Modifier.fillMaxWidth().height(48.dp),
        ) { Text("RESTART AUDIO ENGINE") }
        Spacer(Modifier.height(14.dp))
        Text("Raw telemetry", color = Muted, fontSize = 11.sp)
        Text(telemetry, color = Muted, fontSize = 11.sp)
    }
}
