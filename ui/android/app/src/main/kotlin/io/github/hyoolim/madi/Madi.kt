package io.github.hyoolim.madi

import android.app.Application
import android.content.Context
import android.net.Uri
import android.os.Handler
import android.os.Looper
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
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

class Madi(private val context: Context) {
    // The screens that are open, from the first one on. Each is in the one that it was opened from. None until Madi
    // has started
    var screens by mutableStateOf(emptyList<Part>())
        private set
    var problem by mutableStateOf<String?>(null)

    val recording = File(context.filesDir, "saved.gibo")
    val tabs get() = screens.firstOrNull()?.all("tab") ?: emptyList()
    val tab get() = tabs.firstOrNull { it.yes("selected") }?.title ?: ""
    val sheet get() = screens.flatMap { it.all("sheet") }.lastOrNull()

    private val code get() = File(root, "ui/${BuildConfig.PROGRAM}").readText()
    private val root = File(context.filesDir, "madi")

    // The main thread of a phone has too little stack for deep calls
    private val runner = Executors.newSingleThreadExecutor { Thread(null, it, "madi", 16L shl 20) }

    init {
        runner.execute {
            unpack()
            Host.start(root.path.toByteArray(), context.filesDir.path.toByteArray())

            // What was done before is done again with the program of this app, since that may be a newer one
            val text = if (recording.exists()) recording.readText() else ""
            val start = text.indexOf("\nstart ")
            val opened = listOfNotNull(if (start < 0) null else beginning() + text.substring(start + 1), text.ifEmpty { null })
                .firstNotNullOfOrNull { again -> ask("open \n$again").takeIf { stopped(it) == null } }
            val lines = opened ?: ask(fresh())

            Handler(Looper.getMainLooper()).post { show(lines); tellDay() }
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

        show(runner.submit(Callable { ask(command) }).get())
        tellDay()
    }

    private fun ask(command: String): List<String> = Host.send(command.toByteArray()).decodeToString().split("\n")

    private fun stopped(lines: List<String>): String? =
        lines.firstOrNull { it.startsWith("stopped\t") }?.removePrefix("stopped\t")

    private fun show(lines: List<String>) {
        lines.lastOrNull { it.startsWith("screen\t") }?.let { last ->
            screens = generateSequence(Part(JSONObject(last.removePrefix("screen\t")))) { it.all("screen").firstOrNull() }.toList()
        }

        problem = stopped(lines)?.removePrefix("Refused: ")?.replaceFirstChar { it.uppercase() }
    }

    private fun now(): String = String.format(Locale.ROOT, "%.3f", System.currentTimeMillis() / 1000.0)
    private fun fresh(): String = "open \n${beginning()}start ${now()}\n"

    // The part of a recording that comes before what was done
    private fun beginning(): String =
        "gibo 11\nprogram ${BuildConfig.PROGRAM}\nseed 1\ncode\n" + code.split("\n").joinToString("") { "    $it\n" }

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
