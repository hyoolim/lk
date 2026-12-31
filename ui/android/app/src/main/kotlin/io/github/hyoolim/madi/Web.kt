package io.github.hyoolim.madi

import android.graphics.BitmapFactory
import android.util.LruCache
import androidx.annotation.VisibleForTesting
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.SocketTimeoutException
import java.net.URI
import java.net.UnknownHostException

// Carries the web requests of the program, and gets its pictures. Madi has checked what the program may ask for, and
// here each address is checked once more, also when a server says to look elsewhere
class Web(val sites: List<String>) {
    private class Refused(message: String) : Exception(message)

    private class Reply(val status: Int, val headers: List<String>, val body: ByteArray)

    private fun siteOf(address: URI) = "${address.scheme}://${address.rawAuthority}"

    private fun ask(address: String, method: String = "GET", headers: List<List<String>> = emptyList(), body: ByteArray? = null): Reply {
        var url = URI(address)

        repeat(5) {
            val site = siteOf(url)

            if (site !in sites) throw Refused("This app may not reach $site")

            val target = instead?.let { URI(it + url.toString().removePrefix(site)) } ?: url
            val connection = target.toURL().openConnection() as HttpURLConnection

            try {
                connection.requestMethod = method
                connection.instanceFollowRedirects = false
                connection.connectTimeout = 30_000
                connection.readTimeout = 30_000
                connection.useCaches = false
                headers.forEach { connection.setRequestProperty(it[0], it.getOrElse(1) { "" }) }

                if (body != null) {
                    connection.doOutput = true
                    connection.outputStream.use { it.write(body) }
                }

                val status = connection.responseCode
                val next = connection.getHeaderField("Location")

                if (status in listOf(301, 302, 303, 307, 308)) {
                    // Sending something twice could do it twice
                    if (method != "GET" || next == null) throw Refused("It says to look at $next")

                    url = url.resolve(next)
                    return@repeat
                }

                val lines = connection.headerFields.filterKeys { it != null }.toSortedMap(String.CASE_INSENSITIVE_ORDER)
                    .map { (name, values) -> "${name.lowercase()}: ${values.joinToString(", ")}" }
                val text = (if (status < 400) connection.inputStream else connection.errorStream)?.use { it.readBytes() }

                return Reply(status, lines, text ?: ByteArray(0))
            } finally {
                connection.disconnect()
            }
        }

        throw Refused("It says to look elsewhere too often")
    }

    // Takes a line that Madi printed: fetch, a number, the method, the address, and the headers and body. Gives what
    // comes after reply and the time
    suspend fun answer(line: String): String = withContext(Dispatchers.IO) {
        val parts = line.split("\t")
        val address = bytesOf(parts[3]).decodeToString()
        val block = bytesOf(parts.getOrElse(4) { "" }).decodeToString()

        // Headers up to the first empty line, and then the body
        val headers = block.split("\n").takeWhile { it.isNotEmpty() }
        val body = block.drop(headers.sumOf { it.length + 1 } + 1)

        "${parts[1]} " + try {
            val reply = ask(address, parts[2], headers.map { it.split(": ", limit = 2) }, if (body.isEmpty()) null else body.toByteArray())
            val lines = reply.headers + "" + reply.body.decodeToString().split("\n")

            // Madi gets it as a text of C, which would end there
            "${reply.status}\n" + lines.joinToString("") { "    $it\n" }.replace('\u0000', '\uFFFD')
        } catch (e: Exception) {
            val problem = when (e) {
                is Refused -> e.message
                is SocketTimeoutException -> "The server took too long"
                is UnknownHostException -> "The server could not be found"
                else -> "The server could not be reached"
            }

            "failed $problem\n"
        }
    }

    private val pictures = object : LruCache<String, ImageBitmap>(32 shl 20) {
        override fun sizeOf(key: String, value: ImageBitmap) = value.width * value.height * 4
    }

    // For a place with that many pixels, since a list of whole photos would fill the memory. One that can't be loaded is null
    suspend fun picture(address: String, width: Int, height: Int): ImageBitmap? {
        val key = "$width $height $address"

        return pictures.get(key) ?: withContext(Dispatchers.IO) {
            val bytes = runCatching { ask(address).takeIf { it.status == 200 }?.body }.getOrNull() ?: return@withContext null
            val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }

            BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
            options.inJustDecodeBounds = false
            options.inSampleSize = minOf(options.outWidth / width.coerceAtLeast(1), options.outHeight / height.coerceAtLeast(1)).coerceAtLeast(1)
            BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)?.asImageBitmap()?.also { pictures.put(key, it) }
        }
    }

    // Undoes what an address does with signs that it can't have
    private fun bytesOf(text: String): ByteArray {
        val out = ByteArrayOutputStream()
        var at = 0

        while (at < text.length) {
            if (text[at] == '%') {
                out.write(text.substring(at + 1, at + 3).toInt(16))
                at += 3
            } else {
                out.write(text[at].code)
                at++
            }
        }

        return out.toByteArray()
    }

    companion object {
        // A test has a server of its own. What's in the recording is still the real address
        @VisibleForTesting
        @Volatile
        var instead: String? = null
    }
}
