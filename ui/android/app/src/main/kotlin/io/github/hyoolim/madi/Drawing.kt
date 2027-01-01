package io.github.hyoolim.madi

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.customActions
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import java.util.Locale
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.round

// The colors with a name, in light and in dark mode. They're the ones of ui/web, except for those of the phone below
private val colors = mapOf(
    "gray" to (0xFF8A9692 to 0xFF7F8B87), "red" to (0xFFD93A2F to 0xFFFF6B61), "orange" to (0xFFE8820C to 0xFFFF9F3D),
    "yellow" to (0xFFF2C200 to 0xFFFFD83D), "green" to (0xFF2F9E44 to 0xFF4CC764), "teal" to (0xFF0F8F8F to 0xFF35C2C2),
    "blue" to (0xFF2474E5 to 0xFF5B9DFF), "purple" to (0xFF7D4CE0 to 0xFFA983FF), "pink" to (0xFFDD3F86 to 0xFFFF72AD),
    "brown" to (0xFF8F6340 to 0xFFBD8D66),
)

private val Part.isHeld get() = has("press") || has("drag")
private val Part.isLine get() = word == "line" || word == "path"
private val Part.words: String get() = (listOf(text("words") ?: "") + parts.map { it.words }).filter { it.isNotEmpty() }.joinToString(" ")
private fun Part.at(name: String): Float = (number(name) ?: 0.0).toFloat()

// The corners of what isn't round
private val Part.corners: List<Offset>
    get() = when (word) {
        "line" -> listOf(Offset(at("x"), at("y")), Offset(at("to_x"), at("to_y")))
        "rectangle" -> Rect(Offset(at("x"), at("y")), Size(at("width"), at("height"))).run { listOf(topLeft, topRight, bottomRight, bottomLeft) }
        else -> points.map { (x, y) -> Offset(x.toFloat(), y.toFloat()) }
    }

// A shape that can be pressed or moved, with the place that its own places start at
private class Hold(val part: Part, val from: Offset) {
    val name = part.text("label") ?: part.words
}

private fun holds(parts: List<Part>, from: Offset = Offset.Zero): List<Hold> = parts.flatMap {
    val own = if (it.isHeld) listOf(Hold(it, from)) else emptyList()

    if (it.word == "group") own + holds(it.parts, from + Offset(it.at("x"), it.at("y"))) else own
}

// A shape that's being moved is only ahead of the program until it's let go. Another shape can have its number by then,
// if a reply came in the meantime
private data class Moved(val number: Int, val name: String, val by: Offset)

// Shapes that the program says, as wide as there is space for
@Composable
fun DrawingView(drawing: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val width = drawing.at("width")
    val height = drawing.at("height")
    val grid = drawing.at("grid")
    val theme = MaterialTheme.colorScheme
    val isDark = isSystemInDarkTheme()
    val measurer = rememberTextMeasurer(64)
    val density = LocalDensity.current
    val holds = remember(drawing) { holds(drawing.parts) }
    var moved by remember { mutableStateOf<Moved?>(null) }

    fun color(name: String): Color = when (name) {
        "ink" -> theme.onSurface
        "paper" -> theme.surfaceContainer
        "accent" -> theme.primary
        else -> colors[name]?.let { (light, dark) -> Color(if (isDark) dark else light) } ?: Color(0xFF000000 or name.drop(1).toLong(16))
    }

    fun near(by: Float): Float = round(by / grid) * grid

    // Only where it ends gets to the program, and into the recording
    fun drop(part: Part, by: Offset) {
        val (x, y) = part.points.firstOrNull() ?: ((part.number("x") ?: 0.0) to (part.number("y") ?: 0.0))

        madi.press(String.format(Locale.ROOT, "%s %.6f %.6f", part.text("drag"), x + by.x, y + by.y))
    }

    Box(modifier, Alignment.Center) {
        BoxWithConstraints(
            Modifier.heightIn(max = 560.dp).aspectRatio(width / height).clipToBounds().semantics {
                contentDescription = drawing.label
                if (holds.isEmpty()) role = Role.Image
            },
        ) {
            val scale = constraints.maxWidth / width

            // The size is in the places of the drawing, so the text size of the phone doesn't change it
            fun measure(part: Part): TextLayoutResult = measurer.measure(
                part.text("words") ?: "",
                TextStyle(
                    fontSize = with(density) { ((part.number("size") ?: 16.0).toFloat() * scale).toSp() },
                    fontWeight = if (part.kind == "strong") FontWeight.SemiBold else FontWeight.Normal,
                ),
                softWrap = false,
            )

            fun box(part: Part): Rect {
                val size = measure(part).size
                val left = when (part.text("align")) { "left" -> 0f; "right" -> 1f; else -> .5f }

                return Rect(Offset(part.at("x") - size.width / scale * left, part.at("y") - size.height / scale / 2), Size(size.width / scale, size.height / scale))
            }

            // How far a place is from a shape, which is nothing inside of it
            fun far(part: Part, to: Offset): Float = when (part.word) {
                "circle" -> max(0f, (to - Offset(part.at("x"), part.at("y"))).getDistance() - part.at("radius"))
                "text" -> far(box(part), to)
                "group" -> part.parts.minOfOrNull { far(it, to - Offset(part.at("x"), part.at("y"))) } ?: Float.MAX_VALUE
                "rectangle" -> far(Rect(Offset(part.at("x"), part.at("y")), Size(part.at("width"), part.at("height"))), to)
                "polygon" -> if (isInside(part.corners, to)) 0f else farFromLines(part.corners + part.corners.first(), to)
                else -> max(0f, farFromLines(part.corners, to) - part.at("thick") / 2)
            }

            fun bounds(part: Part): Rect = when (part.word) {
                "circle" -> Rect(Offset(part.at("x"), part.at("y")), part.at("radius"))
                "text" -> box(part)
                "group" -> around(part.parts.map { bounds(it) }).translate(part.at("x"), part.at("y"))
                else -> around(part.corners.map { Rect(it, it) })
            }

            // The one in front, or else the nearest one that a finger can have meant
            val enough = with(density) { 14.dp.toPx() } / scale
            val find by rememberUpdatedState { at: Offset ->
                val all = holds.withIndex().map { it to far(it.value.part, at - it.value.from) }

                (all.lastOrNull { it.second == 0f } ?: all.minByOrNull { it.second }?.takeIf { it.second <= enough })?.first
            }
            val current by rememberUpdatedState(drawing)
            val latest by rememberUpdatedState(holds)

            Canvas(
                Modifier.fillMaxSize().pointerInput(scale) {
                    awaitEachGesture {
                        val down = awaitFirstDown()
                        val start = down.position / scale
                        val found = find(start)

                        if (found?.value?.part?.has("drag") != true) {
                            val up = waitForUpOrCancellation() ?: return@awaitEachGesture
                            val does = found?.value?.part?.text("press")
                            val press = current.text("press")

                            if (found == null && press == null) return@awaitEachGesture

                            up.consume()
                            if (found != null) {
                                madi.press(does)
                            } else {
                                madi.press(String.format(Locale.ROOT, "%s %.6f %.6f", press, start.x, start.y))
                            }
                            return@awaitEachGesture
                        }

                        // From here on, the list around it doesn't scroll
                        var isMoving = false
                        val name = found.value.name

                        down.consume()
                        try {
                            while (true) {
                                val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                                val now = latest.getOrNull(found.index)?.takeIf { it.name == name && it.part.has("drag") } ?: break

                                if (!change.pressed) {
                                    val by = moved?.by ?: Offset.Zero

                                    if (change.isConsumed) break

                                    change.consume()
                                    if (!isMoving) madi.press(now.part.text("press")) else if (by != Offset.Zero) drop(now.part, by)
                                    break
                                }

                                if ((change.position - down.position).getDistance() >= viewConfiguration.touchSlop / 2) isMoving = true

                                change.consume()

                                // It stays below the finger, which can't take it out of the drawing
                                if (isMoving) {
                                    val to = change.position / scale
                                    val by = Offset(near(to.x.coerceIn(0f, width) - start.x), near(to.y.coerceIn(0f, height) - start.y))

                                    moved = Moved(found.index, name, by)
                                }
                            }
                        } finally {
                            moved = null
                        }
                    }
                },
            ) {
                // The one that's being moved is in front of the others
                val held = moved?.takeIf { it.name == holds.getOrNull(it.number)?.name }
                val front = held?.let { holds[it.number].part }

                fun draw(parts: List<Part>, from: Offset) {
                    for (part in parts.sortedBy { it === front }) {
                        val start = if (held != null && part === front) from + held.by else from

                        when (part.word) {
                            "group" -> draw(part.parts, start + Offset(part.at("x"), part.at("y")))
                            "text" -> {
                                val name = part.text("color") ?: when (part.kind) { "note" -> "gray"; "problem" -> "red"; else -> "ink" }

                                drawText(measure(part), color(name), (start + box(part).topLeft) * scale)
                            }
                            else -> drawShape(part, start, scale, ::color)
                        }
                    }
                }

                draw(drawing.parts, Offset.Zero)
            }

            // What TalkBack finds. A finger goes through to the drawing
            holds.forEachIndexed { number, hold ->
                val bounds = bounds(hold.part).translate(hold.from)
                val by = moved?.takeIf { it.number == number && it.name == hold.name }?.by ?: Offset.Zero
                val corner = (bounds.topLeft + by) * scale
                val one = max(grid, near(width / 20))

                Box(
                    Modifier.offset { IntOffset(corner.x.toInt(), corner.y.toInt()) }
                        .size(with(density) { (bounds.width * scale).toDp() }, with(density) { (bounds.height * scale).toDp() })
                        .semantics {
                            contentDescription = hold.name
                            role = Role.Button
                            hold.part.text("press")?.let { press -> onClick { madi.press(press); true } }
                            if (hold.part.has("drag")) {
                                customActions = listOf(
                                    "Move left" to Offset(-one, 0f), "Move right" to Offset(one, 0f), "Move up" to Offset(0f, -one), "Move down" to Offset(0f, one),
                                ).map { (words, way) ->
                                    CustomAccessibilityAction(words) {
                                        val isIn = Rect(0f, 0f, width, height).contains(bounds.center + way)

                                        if (isIn) drop(hold.part, way)
                                        isIn
                                    }
                                }
                            }
                        },
                )
            }
        }
    }
}

// One with only an outline is empty
private fun DrawScope.drawShape(part: Part, start: Offset, scale: Float, color: (String) -> Color) {
    val outline = if (part.isLine) part.text("color") ?: "ink" else part.text("outline")
    val fill = if (part.isLine) null else part.text("color") ?: if (outline == null) "ink" else null
    val line = Stroke(part.at("thick") * scale, cap = if (part.isLine) StrokeCap.Round else StrokeCap.Butt, join = StrokeJoin.Round)
    val at = (start + Offset(part.at("x"), part.at("y"))) * scale
    val styles = listOfNotNull(fill?.let { it to Fill }, outline?.takeIf { line.width > 0 }?.let { it to line })

    for ((name, style) in styles) {
        when (part.word) {
            "circle" -> drawCircle(color(name), part.at("radius") * scale, at, style = style)
            "rectangle" -> {
                val size = Size(part.at("width"), part.at("height")) * scale
                val round = min(part.at("corner") * scale, min(size.width, size.height) / 2)

                drawRoundRect(color(name), at, size, CornerRadius(round), style = style)
            }
            "line", "path", "polygon" -> {
                val path = Path()

                part.corners.map { (start + it) * scale }.forEachIndexed { i, it -> if (i == 0) path.moveTo(it.x, it.y) else path.lineTo(it.x, it.y) }
                if (part.word == "polygon") path.close()
                drawPath(path, color(name), style = style)
            }
        }
    }
}

private fun around(all: List<Rect>): Rect =
    if (all.isEmpty()) Rect.Zero else Rect(all.minOf { it.left }, all.minOf { it.top }, all.maxOf { it.right }, all.maxOf { it.bottom })

private fun far(box: Rect, to: Offset): Float =
    hypot(max(0f, max(box.left - to.x, to.x - box.right)), max(0f, max(box.top - to.y, to.y - box.bottom)))

private fun farFromLines(corners: List<Offset>, to: Offset): Float = corners.zipWithNext().minOf { (a, b) ->
    val line = b - a
    val length = line.getDistanceSquared()
    val share = if (length == 0f) 0f else (((to - a).x * line.x + (to - a).y * line.y) / length).coerceIn(0f, 1f)

    (to - a - line * share).getDistance()
}

// A line from there to the right crosses the edge an odd number of times
private fun isInside(corners: List<Offset>, to: Offset): Boolean = (corners + corners.first()).zipWithNext().count { (a, b) ->
    (a.y > to.y) != (b.y > to.y) && to.x < (b.x - a.x) * (to.y - a.y) / (b.y - a.y) + a.x
} % 2 == 1
