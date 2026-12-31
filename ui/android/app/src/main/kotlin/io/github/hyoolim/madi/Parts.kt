package io.github.hyoolim.madi

import android.text.format.DateFormat
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.wrapContentWidth
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DatePicker
import androidx.compose.material3.DatePickerDialog
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExposedDropdownMenu
import androidx.compose.material3.ExposedDropdownMenuAnchorType
import androidx.compose.material3.ExposedDropdownMenuBox
import androidx.compose.material3.ExposedDropdownMenuDefaults
import androidx.compose.material3.FilledTonalIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderState
import androidx.compose.material3.SwipeToDismissBox
import androidx.compose.material3.SwipeToDismissBoxValue
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TimePicker
import androidx.compose.material3.rememberDatePickerState
import androidx.compose.material3.rememberSwipeToDismissBoxState
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.LocalSaveableStateRegistry
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.customActions
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import java.time.Instant
import java.time.LocalDate
import java.time.LocalTime
import java.time.YearMonth
import java.time.ZoneOffset
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle
import java.time.format.TextStyle
import java.time.temporal.WeekFields
import java.util.Locale
import kotlin.math.roundToInt

private fun plain(number: Double): String = if (number % 1.0 == 0.0) number.toLong().toString() else number.toString()

@Composable
fun TextView(part: Part, modifier: Modifier) {
    Text(
        part.text("words") ?: "", modifier,
        color = when (part.kind) {
            "problem" -> MaterialTheme.colorScheme.error
            "note" -> MaterialTheme.colorScheme.onSurfaceVariant
            else -> MaterialTheme.colorScheme.onSurface
        },
        fontWeight = if (part.kind == "strong") FontWeight.SemiBold else null,
        style = MaterialTheme.typography.bodyLarge,
    )
}

@Composable
fun ProblemText(words: String) {
    Text(words, Modifier.padding(horizontal = 16.dp), color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodyMedium)
}

@Composable
fun FieldView(part: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val form = LocalForm.current
    val enter = { value: String -> madi.enter(part.text("box"), value) }

    if (part.has("min")) {
        StepperView(part, modifier, enter)
    } else if (part.kind == "date") {
        DateView(part, modifier, enter)
    } else if (part.kind == "time") {
        TimeView(part, modifier, enter)
    } else {
        OutlinedTextField(
            part.value, enter, modifier,
            label = { Text(part.label) },
            leadingIcon = if (part.kind == "search") ({ Icon(painterResource(R.drawable.search), null) }) else null,
            singleLine = true,
            keyboardOptions = KeyboardOptions(
                keyboardType = if (part.kind == "number") KeyboardType.Decimal else KeyboardType.Text,
                imeAction = if (part.kind == "search") ImeAction.Search else ImeAction.Done,
            ),
            keyboardActions = KeyboardActions { if (form != null) madi.press(form) else defaultKeyboardAction(ImeAction.Done) },
        )
    }
}

// Material has nothing for one less and one more, so these are its buttons
@Composable
private fun StepperView(part: Part, modifier: Modifier, enter: (String) -> Unit) {
    val now = part.value.toIntOrNull() ?: 0
    val range = (part.number("min") ?: 0.0).toInt()..(part.number("max") ?: 0.0).toInt()
    val step = { by: Int -> enter((now + by).coerceIn(range).toString()) }

    Row(modifier.heightIn(min = 56.dp), Arrangement.spacedBy(8.dp), Alignment.CenterVertically) {
        Text(part.label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
        FilledTonalIconButton({ step(-1) }, enabled = now > range.first) {
            Icon(painterResource(R.drawable.remove), "Less: ${part.label}")
        }
        Text(part.value, Modifier.widthIn(min = 32.dp), textAlign = TextAlign.Center, style = MaterialTheme.typography.titleMedium)
        FilledTonalIconButton({ step(1) }, enabled = now < range.last) {
            Icon(painterResource(R.drawable.add), "More: ${part.label}")
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun DateView(part: Part, modifier: Modifier, enter: (String) -> Unit) {
    val day = runCatching { LocalDate.parse(part.value) }.getOrDefault(LocalDate.now())
    var isOpen by remember { mutableStateOf(false) }

    PickedView(part.label, day.format(DateTimeFormatter.ofLocalizedDate(FormatStyle.MEDIUM)), R.drawable.calendar_today, modifier) { isOpen = true }

    if (isOpen) {
        val state = rememberDatePickerState(day.atStartOfDay(ZoneOffset.UTC).toInstant().toEpochMilli())

        DatePickerDialog(
            onDismissRequest = { isOpen = false },
            confirmButton = {
                TextButton({
                    isOpen = false
                    state.selectedDateMillis?.let { enter(Instant.ofEpochMilli(it).atZone(ZoneOffset.UTC).toLocalDate().toString()) }
                }) { Text("OK") }
            },
            dismissButton = { TextButton({ isOpen = false }) { Text("Cancel") } },
        ) { DatePicker(state) }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TimeView(part: Part, modifier: Modifier, enter: (String) -> Unit) {
    val time = runCatching { LocalTime.parse(part.value) }.getOrDefault(LocalTime.NOON)
    val has24 = DateFormat.is24HourFormat(LocalContext.current)
    var isOpen by remember { mutableStateOf(false) }

    PickedView(part.label, time.format(DateTimeFormatter.ofPattern(if (has24) "H:mm" else "h:mm a")), R.drawable.schedule, modifier) { isOpen = true }

    if (isOpen) {
        val state = rememberTimePickerState(time.hour, time.minute, has24)

        AlertDialog(
            onDismissRequest = { isOpen = false },
            confirmButton = {
                TextButton({
                    isOpen = false
                    enter("%02d:%02d".format(Locale.ROOT, state.hour, state.minute))
                }) { Text("OK") }
            },
            dismissButton = { TextButton({ isOpen = false }) { Text("Cancel") } },
            text = { TimePicker(state) },
        )
    }
}

// The field only shows what was picked, so everything on it opens the dialog
@Composable
private fun PickedView(label: String, words: String, icon: Int, modifier: Modifier, open: () -> Unit) {
    Box(modifier) {
        OutlinedTextField(
            words, {}, Modifier.fillMaxWidth().clearAndSetSemantics {},
            readOnly = true,
            label = { Text(label) },
            trailingIcon = { Icon(painterResource(icon), null) },
        )
        Box(Modifier.matchParentSize().clickable(role = Role.Button, onClick = open).semantics { contentDescription = "$label, $words" })
    }
}

// For when about right is enough. With few steps, it stops at each one
@Composable
fun SliderView(part: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val min = (part.number("min") ?: 0.0).toInt()
    val max = (part.number("max") ?: 100.0).toInt()
    val now = part.value.toDoubleOrNull()?.roundToInt() ?: min
    val state = remember(min, max) { SliderState(now.toFloat(), if (max - min > 10) 0 else max - min - 1, min.toFloat()..max.toFloat()) }

    // The thumb can be between two numbers while someone moves it
    LaunchedEffect(now) { if (state.value.roundToInt() != now) state.value = now.toFloat() }

    Column(modifier) {
        Row(Modifier.clearAndSetSemantics {}) {
            Text(part.label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            Text(part.value, style = MaterialTheme.typography.titleMedium)
        }
        Slider(
            state,
            {
                state.value = it
                if (it.roundToInt() != now) madi.enter(part.text("box"), it.roundToInt().toString())
            },
            Modifier.semantics { contentDescription = part.label },
        )
    }
}

// Something takes a while, and nobody knows how long
@Composable
fun WaitView(label: String, modifier: Modifier) {
    Row(modifier.heightIn(min = 40.dp).semantics(mergeDescendants = true) {}, Arrangement.spacedBy(16.dp), Alignment.CenterVertically) {
        CircularProgressIndicator(Modifier.size(24.dp), strokeWidth = 3.dp)
        Text(label, color = MaterialTheme.colorScheme.onSurfaceVariant, style = MaterialTheme.typography.bodyLarge)
    }
}

// Pictures aren't in a recording, and only come from the sites that the app may use
@Composable
fun PictureView(address: String, label: String?, modifier: Modifier) {
    val madi = LocalMadi.current

    BoxWithConstraints(
        modifier.background(MaterialTheme.colorScheme.surfaceVariant)
            .then(if (label == null) Modifier else Modifier.semantics { contentDescription = label; role = Role.Image }),
    ) {
        val width = constraints.maxWidth
        val height = constraints.maxHeight
        val picture by produceState<ImageBitmap?>(null, address, width, height) { value = madi.web.picture(address, width, height) }

        picture?.let { Image(it, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop) }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SelectView(part: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    var isOpen by remember { mutableStateOf(false) }

    ExposedDropdownMenuBox(isOpen, { isOpen = it }, modifier) {
        OutlinedTextField(
            part.value, {}, Modifier.fillMaxWidth().menuAnchor(ExposedDropdownMenuAnchorType.PrimaryNotEditable),
            readOnly = true,
            label = { Text(part.label) },
            trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(isOpen) },
        )
        ExposedDropdownMenu(isOpen, { isOpen = false }) {
            part.options.forEach { option ->
                DropdownMenuItem({ Text(option) }, {
                    isOpen = false
                    if (option != part.value) madi.enter(part.text("box"), option)
                })
            }
        }
    }
}

@Composable
fun SwitchView(part: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val isOn = part.value == "yes"

    Row(
        Modifier.toggleable(isOn, role = Role.Switch) { madi.enter(part.text("box"), if (it) "yes" else "") }.then(modifier),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(part.label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
        Switch(isOn, null)
    }
}

// The box ticks it off, and the rest of the line opens it. If there's nothing to open, the whole line does the same.
// Removing is a swipe, as in other lists on a phone
@Composable
fun ItemView(item: Part) {
    val remove = item.text("remove") ?: return LineView(item, Modifier)

    // A list keeps what's saved for each line that was in it. One that comes back would still be swiped away
    CompositionLocalProvider(LocalSaveableStateRegistry provides null) { SwipedView(item, remove) }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun SwipedView(item: Part, remove: String) {
    val state = rememberSwipeToDismissBoxState()
    val madi = LocalMadi.current
    val scope = rememberCoroutineScope()

    SwipeToDismissBox(
        state,
        backgroundContent = {
            Row(
                Modifier.fillMaxSize().background(MaterialTheme.colorScheme.errorContainer).padding(horizontal = 24.dp),
                if (state.dismissDirection == SwipeToDismissBoxValue.StartToEnd) Arrangement.Start else Arrangement.End,
                Alignment.CenterVertically,
            ) { Text("Remove", color = MaterialTheme.colorScheme.onErrorContainer) }
        },
        // A rule can refuse it, and then the line has to come back
        onDismiss = {
            madi.press(remove)
            scope.launch { state.reset() }
        },
    ) {
        LineView(item, Modifier.semantics {
            customActions = listOf(CustomAccessibilityAction("Remove") { madi.press(remove); true })
        })
    }
}

@Composable
private fun LineView(item: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val isDone = item.yes("done")
    val open = item.text("open")
    val note = item.text("note") ?: ""
    val image = item.text("image") ?: ""
    val press = { madi.press(item.text("press")) }
    val colors = MaterialTheme.colorScheme
    val line = if (open != null) {
        Modifier.clickable { madi.press(open) }
    } else if (item.has("done")) {
        Modifier.toggleable(isDone, role = Role.Checkbox) { press() }
    } else if (item.has("press")) {
        Modifier.clickable { press() }
    } else {
        Modifier
    }

    ListItem(
        modifier = modifier.then(line),
        supportingContent = if (note.isEmpty()) null else ({ Text(note) }),
        leadingContent = if (!item.has("done") && image.isEmpty()) null else ({
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                if (item.has("done")) {
                    Checkbox(
                        isDone, if (open == null) null else ({ press() }),
                        if (open == null) Modifier else Modifier.semantics { contentDescription = "Tick ${item.label}" },
                    )
                }

                if (image.isNotEmpty()) PictureView(image, null, Modifier.size(48.dp).clip(MaterialTheme.shapes.small))
            }
        }),
        colors = ListItemDefaults.colors(containerColor = if (item.yes("selected")) colors.secondaryContainer else colors.surfaceContainer),
    ) {
        Text(
            item.label, color = if (isDone) colors.onSurfaceVariant else colors.onSurface,
            textDecoration = if (isDone) TextDecoration.LineThrough else null,
        )
    }
}

@Composable
fun AmountView(part: Part, modifier: Modifier) {
    val amount = part.number("value") ?: 0.0
    val max = part.number("max") ?: 1.0

    Column(
        modifier.padding(vertical = 4.dp).semantics(mergeDescendants = true) {},
        Arrangement.spacedBy(8.dp),
    ) {
        Row {
            Text(part.label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            Text("${plain(amount)} of ${plain(max)}", color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        LinearProgressIndicator({ if (max > 0) (amount / max).toFloat().coerceIn(0f, 1f) else 0f }, Modifier.fillMaxWidth())
    }
}

// The date picker of Material can't mark days, so this is one that looks like it. Which month is there isn't in the
// recording, like how far someone scrolled
@Composable
fun CalendarView(part: Part, modifier: Modifier) {
    val madi = LocalMadi.current
    val chosen = runCatching { LocalDate.parse(part.value) }.getOrDefault(LocalDate.now())
    val locale = Locale.getDefault()
    val marked = part.marked.toSet()
    val first = WeekFields.of(locale).firstDayOfWeek
    var month by remember(part.value) { mutableStateOf(YearMonth.from(chosen)) }
    val before = Math.floorMod(month.atDay(1).dayOfWeek.value - first.value, 7)
    val days = List(before) { null } + (1..month.lengthOfMonth()).map { month.atDay(it) }

    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                month.format(DateTimeFormatter.ofPattern("LLLL yyyy", locale)), Modifier.weight(1f).padding(start = 8.dp),
                style = MaterialTheme.typography.titleMedium,
            )
            IconButton({ month = month.minusMonths(1) }) { Icon(painterResource(R.drawable.chevron_left), "Month before") }
            IconButton({ month = month.plusMonths(1) }) { Icon(painterResource(R.drawable.chevron_right), "Month after") }
        }
        Row {
            for (i in 0L..6L) {
                Text(
                    first.plus(i).getDisplayName(TextStyle.NARROW_STANDALONE, locale),
                    Modifier.weight(1f).padding(vertical = 8.dp).clearAndSetSemantics {},
                    textAlign = TextAlign.Center, style = MaterialTheme.typography.bodySmall,
                )
            }
        }
        days.chunked(7).forEach { week ->
            Row {
                week.forEach { day ->
                    Box(Modifier.weight(1f), Alignment.Center) {
                        if (day != null) DayView(day, day == chosen, day.toString() in marked) { madi.enter(part.text("box"), day.toString()) }
                    }
                }
                if (week.size < 7) Spacer(Modifier.weight(7f - week.size))
            }
        }
    }
}

@Composable
private fun DayView(day: LocalDate, isChosen: Boolean, isMarked: Boolean, choose: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    val isToday = day == LocalDate.now()
    val color = if (isChosen) colors.onPrimary else if (isToday) colors.primary else colors.onSurface
    val name = day.format(DateTimeFormatter.ofLocalizedDate(FormatStyle.FULL)) + if (isMarked) ", marked" else ""

    Box(
        Modifier.size(48.dp).padding(2.dp).clip(CircleShape).background(if (isChosen) colors.primary else Color.Transparent)
            .selectable(isChosen, role = Role.Button, onClick = choose).semantics { contentDescription = name },
        Alignment.Center,
    ) {
        Text(
            day.dayOfMonth.toString(), Modifier.clearAndSetSemantics {}, color = color,
            fontWeight = if (isToday) FontWeight.Bold else null, style = MaterialTheme.typography.bodyLarge,
        )

        if (isMarked) {
            Box(Modifier.align(Alignment.BottomCenter).padding(bottom = 5.dp).size(5.dp).background(if (isChosen) color else colors.primary, CircleShape))
        }
    }
}

// Compose has no charts, so this draws one. Each point says its number to a screen reader, and shows it when it's
// pressed. The last one always does
@Composable
fun ChartView(chart: Part, modifier: Modifier) {
    val points = chart.parts
    val colors = MaterialTheme.colorScheme
    val max = (chart.number("max") ?: points.maxOfOrNull { it.number("value") ?: 0.0 } ?: 0.0).coerceAtLeast(1.0)
    val share = points.map { ((it.number("value") ?: 0.0) / max).toFloat().coerceIn(0f, 1f) }
    var pressed by remember(points.size) { mutableStateOf(points.size - 1) }

    Column(modifier) {
        Text(chart.label, color = colors.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)

        Box(Modifier.fillMaxWidth().height(170.dp)) {
            // What the top line means, unless that's what the number above a point says already
            if ((share.getOrNull(pressed) ?: 0f) < .85f) {
                Text(plain(max), Modifier.clearAndSetSemantics {}, color = colors.onSurfaceVariant, style = MaterialTheme.typography.labelSmall)
            }

            Canvas(Modifier.fillMaxSize().padding(top = 20.dp)) {
                val each = size.width / points.size.coerceAtLeast(1)
                val spots = share.mapIndexed { i, part -> Offset(each * (i + .5f), size.height * (1 - part)) }

                for (y in listOf(0f, .5f)) drawLine(colors.outlineVariant, Offset(0f, size.height * y), Offset(size.width, size.height * y), 1.dp.toPx())

                if (chart.kind == "line") {
                    val line = Path().apply { spots.forEachIndexed { i, spot -> if (i == 0) moveTo(spot.x, spot.y) else lineTo(spot.x, spot.y) } }

                    drawPath(line, colors.primary, style = Stroke(2.dp.toPx()))
                    spots.forEach { drawCircle(colors.surfaceContainer, 7.dp.toPx(), it); drawCircle(colors.primary, 5.dp.toPx(), it) }
                } else {
                    val half = (each / 2 - 2.dp.toPx()).coerceAtMost(12.dp.toPx())
                    val round = CornerRadius(4.dp.toPx())

                    spots.forEach {
                        val bar = RoundRect(Rect(it.x - half, it.y, it.x + half, size.height), topLeft = round, topRight = round)

                        drawPath(Path().apply { addRoundRect(bar) }, colors.primary)
                    }
                }

                drawLine(colors.outline, Offset(0f, size.height), Offset(size.width, size.height), 1.dp.toPx())
            }

            Row(Modifier.fillMaxSize()) {
                points.forEachIndexed { i, point ->
                    val number = plain(point.number("value") ?: 0.0)

                    Box(
                        Modifier.weight(1f).fillMaxSize().clickable(null, null) { pressed = i }
                            .clearAndSetSemantics { contentDescription = "${point.label}: $number" },
                        Alignment.BottomCenter,
                    ) {
                        if (i == pressed) {
                            Text(
                                number, Modifier.padding(bottom = (150 * share[i]).dp + if (chart.kind == "line") 8.dp else 2.dp).background(colors.surfaceContainer).padding(horizontal = 4.dp),
                                fontWeight = FontWeight.SemiBold, style = MaterialTheme.typography.labelMedium,
                            )
                        }
                    }
                }
            }
        }

        // All of them don't fit on a phone, and the last one matters most
        Row(Modifier.padding(top = 6.dp).clearAndSetSemantics {}) {
            points.forEachIndexed { i, point ->
                Box(Modifier.weight(1f), Alignment.Center) {
                    if ((points.size - 1 - i) % 2 == 0) {
                        Text(
                            point.label, Modifier.wrapContentWidth(unbounded = true), color = colors.onSurfaceVariant, maxLines = 1, softWrap = false,
                            style = MaterialTheme.typography.labelSmall,
                        )
                    }
                }
            }
        }
    }
}
