package io.github.hyoolim.madi

import android.app.Application
import android.content.Context
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.accessibility.AccessibilityManager
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.util.Locale
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.zip.ZipInputStream

// One word of ui/languages/app.madi, with its settings and what's in it
class Part(private val data: JSONObject) {
    val word: String = data.getString("is")
    val parts: List<Part> = data.optJSONArray("parts").items { Part(getJSONObject(it)) }
    val options: List<String> = data.optJSONArray("options").items { getString(it) }
    val marked: List<String> = data.optJSONArray("marked").items { getString(it) }
    val points: List<Pair<Double, Double>> = data.optJSONArray("points").items { getJSONArray(it).run { getDouble(0) to getDouble(1) } }

    // What isn't there is null
    fun text(name: String): String? = if (data.isNull(name)) null else data.get(name).toString()
    fun number(name: String): Double? = if (data.isNull(name)) null else data.getDouble(name)
    fun yes(name: String): Boolean = data.optBoolean(name)
    fun has(name: String): Boolean = !data.isNull(name)
    fun all(word: String): List<Part> = parts.filter { it.word == word }

    val label get() = text("label") ?: ""
    val title get() = text("title") ?: ""
    val value get() = text("value") ?: ""
    val kind get() = text("kind") ?: ""

    // The same part in the next screen, so that Android moves things instead of making them again
    fun key(at: Int): String = "$word ${text("id") ?: text("box") ?: text("title") ?: text("does") ?: at}"

    // The parts with their keys. Two of them can't have the same one
    fun keyed(parts: List<Part> = this.parts): List<Pair<String, Part>> {
        val seen = mutableSetOf<String>()

        return parts.mapIndexed { i, part -> part.key(i).let { if (seen.add(it)) it else "$it $i" } to part }
    }

    private fun <T> JSONArray?.items(item: JSONArray.(Int) -> T): List<T> =
        if (this == null) emptyList() else List(length()) { item(it) }
}

// The two functions of ui/host.h, see host_java.c
object Host {
    init { System.loadLibrary("madi") }

    external fun start(root: ByteArray, folder: ByteArray)
    external fun send(command: ByteArray): ByteArray
}

// There is one for the whole app, so it stays when the phone is turned around
class App : Application() {
    val madi by lazy { Madi(this) }
}

// A short message about what was just done, which can have a button. Two with the same words are still two
class Toast(data: JSONObject) {
    val words: String = data.getString("words")
    val label: String? = data.optString("label").ifEmpty { null }
    val does: String? = data.optString("does").ifEmpty { null }
}

class Madi(private val context: Context) {
    // The screens that are open, from the first one on. Each is in the one that it was opened from. None until Madi
    // has started
    var screens by mutableStateOf(emptyList<Part>())
        private set
    var problem by mutableStateOf<String?>(null)
    var toast by mutableStateOf<Toast?>(null)

    val recording = File(context.filesDir, "saved.gibo")
    val tabs get() = screens.firstOrNull()?.all("tab") ?: emptyList()
    val tab get() = tabs.firstOrNull { it.yes("selected") }?.title ?: ""
    val sheet get() = screens.flatMap { it.all("sheet") }.lastOrNull()

    private val code get() = File(root, "ui/${BuildConfig.PROGRAM}").readText()
    private val root = File(context.filesDir, "madi")

    // The sites that the app may use are in a file next to it, if there are any
    val web by lazy {
        val file = File(root, "ui/${BuildConfig.PROGRAM.removeSuffix("madi")}sites")

        Web(if (file.exists()) file.readText().split(Regex("\\s+")).filter { it.isNotEmpty() } else emptyList())
    }

    // Counts the recordings that were opened. A reply is only for the one that asked
    private var opened = 0
    private val scope = MainScope()

    // The main thread of a phone has too little stack for deep calls
    private val runner = Executors.newSingleThreadExecutor { Thread(null, it, "madi", 16L shl 20) }

    init {
        runner.execute {
            unpack()
            Host.start(root.path.toByteArray(), context.filesDir.path.toByteArray())

            // What was done before is done again with the program of this app, since that may be a newer one
            val text = if (recording.exists()) recording.readText() else ""
            val start = text.indexOf("\nstart ")
            val again = listOfNotNull(if (start < 0) null else beginning() + text.substring(start + 1), text.ifEmpty { null })
                .firstNotNullOfOrNull { ask("open \n$it").takeIf { lines -> stopped(lines) == null } }
            val lines = again ?: ask(fresh())

            Handler(Looper.getMainLooper()).post { show(lines, true); tellDay() }
        }
    }

    // Goes back from the last screen
    fun goBack() = press(screens.last().text("close"))

    fun press(does: String?) {
        if (does != null) send("do \nclick ${now()} $does\n")
    }

    fun enter(box: String?, value: String) {
        send("do \nenter ${now()} $box=${value.replace(Regex("\\s"), " ")}\n")
    }

    // Does everything in a recording again, from this phone or from anywhere else
    fun open(file: Uri) {
        val text = runCatching { context.contentResolver.openInputStream(file)!!.use { it.readBytes().decodeToString() } }

        text.fold({ told = ""; send("open \n$it") }, { problem = "This file can't be read" })
    }

    fun startOver() {
        told = ""
        send(fresh())
    }

    // If the program shows today, it has to hear when that's another day, or a phone somewhere else
    private var told = ""

    fun tellDay() {
        val first = screens.firstOrNull() ?: return
        val was = first.text("day") ?: return
        val zone = ZoneId.systemDefault().rules.getOffset(Instant.now()).totalSeconds
        val day = LocalDate.now().toString()

        if (told == "$day $zone" || (was == day && first.text("zone") == "$zone")) return

        told = "$day $zone"
        enter("zone", "$zone")
    }

    // A step takes a few milliseconds, so waiting for it is simpler than showing something that's behind
    private fun send(command: String) {
        if (screens.isEmpty()) return

        show(runner.submit(Callable { ask(command) }).get(), command.startsWith("open"))
        tellDay()
    }

    private fun ask(command: String): List<String> = Host.send(command.toByteArray()).decodeToString().split("\n")

    private fun stopped(lines: List<String>): String? =
        lines.firstOrNull { it.startsWith("stopped\t") }?.removePrefix("stopped\t")

    private fun show(lines: List<String>, isOpening: Boolean) {
        val stopped = stopped(lines)

        if (isOpening && stopped == null) {
            opened++
            toast = null
        }

        lines.lastOrNull { it.startsWith("screen\t") }?.let { last ->
            val first = JSONObject(last.removePrefix("screen\t"))

            screens = generateSequence(Part(first)) { it.all("screen").firstOrNull() }.toList()

            if (stopped == null && !isOpening) first.optJSONObject("toast")?.let { show(Toast(it)) }
        }

        // Only now is a request in the recording
        if (stopped == null) lines.filter { it.startsWith("fetch\t") }.forEach { carry(it) }

        problem = stopped?.removePrefix("Refused: ")?.replaceFirstChar { it.uppercase() }
    }

    // It goes away by itself, also when another screen shows it by then. Some people need more time, which Android knows
    private fun show(next: Toast) {
        val time = if (Build.VERSION.SDK_INT < 29) {
            5000
        } else {
            val what = AccessibilityManager.FLAG_CONTENT_TEXT or if (next.label == null) 0 else AccessibilityManager.FLAG_CONTENT_CONTROLS

            context.getSystemService(AccessibilityManager::class.java).getRecommendedTimeoutMillis(5000, what)
        }

        toast = next
        scope.launch {
            delay(time.toLong())

            if (toast === next) toast = null
        }
    }

    private fun carry(line: String) {
        val asked = opened

        scope.launch {
            val reply = web.answer(line)

            if (asked == opened) send("do \nreply ${now()} $reply")
        }
    }

    private fun now(): String = String.format(Locale.ROOT, "%.3f", System.currentTimeMillis() / 1000.0)
    private fun fresh(): String = "open \n${beginning()}start ${now()}\n"

    // The part of a recording that comes before what was done
    private fun beginning(): String =
        "gibo 16\nprogram ${BuildConfig.PROGRAM}\nseed 1\n" + web.sites.joinToString("") { "web $it\n" } +
            "code\n" + code.split("\n").joinToString("") { "    $it\n" }

    // Madi reads files, so what's packed in the app has to be some. Once is enough, until there's a newer app
    private fun unpack() {
        val version = context.packageManager.getPackageInfo(context.packageName, 0).lastUpdateTime.toString()
        val done = File(context.filesDir, "unpacked")

        if (done.exists() && done.readText() == version) return

        root.deleteRecursively()
        ZipInputStream(context.assets.open("madi.zip")).use { zip ->
            generateSequence { zip.nextEntry }.filter { !it.isDirectory }.forEach { entry ->
                val file = File(root, entry.name)

                file.parentFile!!.mkdirs()
                file.outputStream().use { zip.copyTo(it) }
            }
        }
        done.writeText(version)
    }
}
