package io.github.hyoolim.madi

import android.content.Intent
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SheetValue
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.adaptive.navigationsuite.NavigationSuiteScaffold
import androidx.compose.material3.rememberBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider

val LocalMadi = staticCompositionLocalOf<Madi> { error("There is no Madi") }

// What the form around a button does
val LocalForm = compositionLocalOf<String?> { null }

// The pictures that Material has for tabs, for one that's selected and for the others
private val icons = mapOf(
    "home" to (R.drawable.home to R.drawable.home_filled),
    "list" to (R.drawable.list to R.drawable.list),
    "today" to (R.drawable.check_circle to R.drawable.check_circle_filled),
    "calendar" to (R.drawable.calendar_month to R.drawable.calendar_month_filled),
    "chart" to (R.drawable.bar_chart to R.drawable.bar_chart_filled),
    "search" to (R.drawable.search to R.drawable.search),
    "person" to (R.drawable.person to R.drawable.person_filled),
    "settings" to (R.drawable.settings to R.drawable.settings_filled),
    "food" to (R.drawable.restaurant to R.drawable.restaurant),
    "cart" to (R.drawable.shopping_cart to R.drawable.shopping_cart_filled),
)

// Tabs are at the bottom of a phone, and at the side of a tablet
@Composable
fun AppView(madi: Madi) {
    CompositionLocalProvider(LocalMadi provides madi) {
        if (madi.screens.isEmpty()) {
            Surface(Modifier.fillMaxSize()) { Box(contentAlignment = Alignment.Center) { CircularProgressIndicator() } }
        } else if (madi.tabs.isEmpty()) {
            ScreensView()
        } else {
            NavigationSuiteScaffold(navigationSuiteItems = {
                madi.tabs.forEach { tab ->
                    val selected = tab.yes("selected")
                    val (icon, filled) = icons[tab.text("icon")] ?: icons.getValue("list")

                    item(
                        selected = selected,
                        onClick = { if (!selected) madi.press(tab.text("does")) },
                        icon = { Icon(painterResource(if (selected) filled else icon), null) },
                        label = { Text(tab.title) },
                    )
                }
            }) { ScreensView() }
        }

        SheetView()
    }
}

// A phone shows one screen at a time. A tablet has room for the first one next to the last, if anything opens some
@Composable
fun ScreensView() {
    val madi = LocalMadi.current
    val holder = rememberSaveableStateHolder()
    val count = madi.screens.size
    val now = madi.tab
    val opensSome = count > 1 || madi.screens[0].all("section").any { part -> part.all("item").any { it.has("open") } }

    // Each screen keeps how far it was scrolled while another one is in front of it
    @Composable
    fun screen(tab: String, at: Int, isBeside: Boolean) {
        holder.SaveableStateProvider("$tab $at") { ScreenView(tab, at, isBeside) }
    }

    BackHandler(count > 1) { madi.goBack() }

    BoxWithConstraints {
        if (maxWidth >= 840.dp && opensSome) {
            Row {
                Box(Modifier.weight(2f)) { screen(now, 0, false) }
                Box(Modifier.weight(3f)) {
                    if (count > 1) {
                        screen(now, count - 1, true)
                    } else {
                        Box(Modifier.fillMaxSize(), Alignment.Center) {
                            Text("Nothing is open", color = MaterialTheme.colorScheme.onSurfaceVariant)
                        }
                    }
                }
            }
        } else {
            AnimatedContent(now to count, transitionSpec = {
                val by = targetState.second - initialState.second

                if (by == 0) {
                    fadeIn() togetherWith fadeOut()
                } else {
                    val way = if (by > 0) 1 else -1

                    slideInHorizontally { it * way } togetherWith slideOutHorizontally { -it * way / 3 } + fadeOut()
                }
            }, label = "screens") { (tab, shown) -> screen(tab, shown - 1, false) }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ScreenView(tab: String, at: Int, isBeside: Boolean) {
    val madi = LocalMadi.current
    val now = madi.screens.getOrNull(at).takeIf { tab == madi.tab }

    // A screen still shows what was in it while it moves away
    var latest by remember { mutableStateOf(now) }

    if (now != null) latest = now

    val screen = latest ?: return
    val buttons = screen.all("button")
    val main = buttons.firstOrNull { it.kind == "main" }
    val messages = remember { SnackbarHostState() }
    val problem = madi.problem

    val toast = madi.toast

    // Only the last one says something, and not while a sheet covers it. What went wrong comes first
    if (now != null && madi.sheet == null && at == madi.screens.size - 1) {
        if (problem != null) {
            LaunchedEffect(problem) {
                messages.showSnackbar(problem)
                madi.problem = null
            }
        } else if (toast != null) {
            LaunchedEffect(toast) {
                val time = if (toast.label == null) SnackbarDuration.Short else SnackbarDuration.Long
                val result = messages.showSnackbar(toast.words, toast.label, duration = time)

                if (madi.toast === toast) madi.toast = null
                if (result == SnackbarResult.ActionPerformed) madi.press(toast.does)
            }
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text(screen.all("tab").firstOrNull { it.yes("selected") }?.title ?: screen.title) },
                navigationIcon = {
                    if (at > 0 && !isBeside) {
                        IconButton({ madi.goBack() }) { Icon(painterResource(R.drawable.arrow_back), "Back") }
                    }
                },
                actions = {
                    buttons.filter { it !== main }.forEach { ButtonView(it) }
                    if (at == 0) RecordingMenu()
                },
            )
        },
        // The main thing to do is in the corner that a thumb can reach
        floatingActionButton = {
            if (main != null) {
                ExtendedFloatingActionButton(
                    text = { Text(main.label) },
                    // Android doesn't read out the text of this one, only what its icon says
                    icon = { Icon(painterResource(R.drawable.add), main.label) },
                    onClick = { madi.press(main.text("does")) },
                )
            }
        },
        snackbarHost = { SnackbarHost(messages) },
    ) { edges ->
        LazyColumn(
            Modifier.fillMaxSize().padding(edges).consumeWindowInsets(edges).imePadding(),
            contentPadding = PaddingValues(16.dp, 0.dp, 16.dp, if (main == null) 24.dp else 96.dp),
        ) {
            screen.keyed(screen.parts.filter { it.word == "section" || it.word == "form" }).forEach { (key, part) ->
                if (part.word == "form") {
                    item(key) { Box(Modifier.padding(top = 20.dp)) { FormView(part, null) } }
                } else {
                    sectionLines(key, part)
                }
            }
        }
    }
}

@Composable
fun RecordingMenu() {
    val madi = LocalMadi.current
    val context = LocalContext.current
    var isOpen by remember { mutableStateOf(false) }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { if (it != null) madi.open(it) }

    IconButton({ isOpen = true }) { Icon(painterResource(R.drawable.more_vert), "Recording") }

    DropdownMenu(isOpen, { isOpen = false }) {
        DropdownMenuItem({ Text("Share recording") }, {
            val file = FileProvider.getUriForFile(context, "${context.packageName}.files", madi.recording)
            val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, file)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)

            isOpen = false
            context.startActivity(Intent.createChooser(send, null))
        })
        DropdownMenuItem({ Text("Open recording") }, { isOpen = false; picker.launch(arrayOf("*/*")) })
        DropdownMenuItem({ Text("Start over") }, { isOpen = false; madi.startOver() })
    }
}

// A task of its own. Pulling it down is the same as its cancel button
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SheetView() {
    val madi = LocalMadi.current
    val state = rememberBottomSheetState(SheetValue.Hidden, setOf(SheetValue.Hidden, SheetValue.Expanded))
    var latest by remember { mutableStateOf(madi.sheet) }
    val now = madi.sheet

    if (now != null) latest = now

    val sheet = latest ?: return

    // When the program closes it, it moves away first
    LaunchedEffect(now == null) {
        if (now == null) {
            state.hide()
            latest = null
        }
    }

    ModalBottomSheet({ if (madi.sheet != null) madi.press(sheet.text("close")) }, sheetState = state) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).navigationBarsPadding()) {
            Text(
                sheet.title, Modifier.padding(start = 8.dp, bottom = 16.dp).semantics { heading() },
                style = MaterialTheme.typography.headlineSmall,
            )
            sheet.all("form").forEach { FormView(it, sheet.text("close")) }
        }
    }
}

// What ends a form is below its fields, and in a sheet that's also where cancel is
@Composable
fun FormView(form: Part, close: String?) {
    val madi = LocalMadi.current

    CompositionLocalProvider(LocalForm provides form.text("does")) {
        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            form.keyed(form.parts.filter { it.word != "submit" }).forEach { (key, part) -> key(key) { PartView(part, true) } }

            if (close != null) madi.problem?.let { ProblemText(it) }

            Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), Arrangement.spacedBy(8.dp, Alignment.End)) {
                if (close != null) TextButton({ madi.press(close) }) { Text("Cancel") }

                Button({ madi.press(form.text("does")) }) { Text(form.all("submit").firstOrNull()?.label ?: "Done") }
            }
        }
    }
}

// Each line is one of the list, so that a long one only makes those that are on the screen. Together they look like a card
private fun LazyListScope.sectionLines(key: String, section: Part) {
    val lines = section.keyed()

    item(key) {
        Text(
            section.title, Modifier.padding(start = 16.dp, top = 20.dp, bottom = 8.dp).semantics { heading() },
            color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.titleSmall,
        )
    }
    itemsIndexed(lines, key = { _, line -> "$key/${line.first}" }, contentType = { _, line -> line.second.word }) { i, (name, part) ->
        val madi = LocalMadi.current
        val isLast = i == lines.size - 1
        val top = if (i == 0) 12.dp else 0.dp
        val bottom = if (isLast) 12.dp else 0.dp

        Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = RoundedCornerShape(top, top, bottom, bottom)) {
            Column(Modifier.fillMaxWidth()) {
                if (i > 0) HorizontalDivider(color = MaterialTheme.colorScheme.surface)

                PartView(part, false)
            }
        }

        // When the last line gets on the screen, there can be more. A new last line is another end
        if (isLast && section.has("more")) LaunchedEffect(i, name) { madi.press(section.text("more")) }
    }
}

// The fields of a form have a line around them. In a section, everything has the same space at the sides
@Composable
fun PartView(part: Part, isInForm: Boolean) {
    val inside = if (isInForm) Modifier.fillMaxWidth() else Modifier.fillMaxWidth().padding(16.dp, 8.dp)

    when (part.word) {
        "row" -> Row(inside.heightIn(min = 40.dp), Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
            part.parts.forEach { if (it.word == "spacer") Spacer(Modifier.weight(1f)) else PartView(it, true) }
        }
        "text" -> if (part.kind == "problem" && isInForm) ProblemText(part.text("words") ?: "") else TextView(part, if (isInForm) Modifier else inside)
        "button" -> if (isInForm) ButtonView(part) else ButtonView(part, Modifier.fillMaxWidth())
        "image" -> PictureView(part.text("address") ?: "", part.label, Modifier.fillMaxWidth().height(280.dp))
        "slider" -> SliderView(part, inside)
        "field" -> FieldView(part, inside)
        "select" -> SelectView(part, inside)
        "switch" -> SwitchView(part, inside)
        "item" -> ItemView(part)
        "calendar" -> CalendarView(part, inside)
        "progress" -> if (part.has("value")) AmountView(part, inside) else WaitView(part.label, inside)
        "chart" -> ChartView(part, inside)
        else -> Text("This app is too old to show ${part.word}", inside)
    }
}

// Some ask before they do it. Only a yes gets to the program, and into the recording
@Composable
fun ButtonView(button: Part, modifier: Modifier = Modifier) {
    val madi = LocalMadi.current
    val question = button.text("confirm") ?: ""
    val color = if (button.kind == "danger") MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary
    var isAsking by remember { mutableStateOf(false) }

    TextButton({ if (question.isEmpty()) madi.press(button.text("does")) else isAsking = true }, modifier) {
        Text(button.label, color = color)
    }

    if (isAsking) {
        AlertDialog(
            onDismissRequest = { isAsking = false },
            title = { Text("${button.label}?") },
            text = { Text(question) },
            confirmButton = {
                TextButton({ isAsking = false; madi.press(button.text("does")) }) { Text(button.label, color = color) }
            },
            dismissButton = { TextButton({ isAsking = false }) { Text("Cancel") } },
        )
    }
}
