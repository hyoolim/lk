package io.github.hyoolim.madi

import android.graphics.Bitmap
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.SemanticsMatcher
import androidx.compose.ui.test.SemanticsNodeInteraction
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasContentDescription
import androidx.compose.ui.test.hasScrollToNodeAction
import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.junit4.v2.createAndroidComposeRule
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.test.performTextInput
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Rule
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

// What the tests of both apps need. They tap on what someone sees, and test.sh compares the recordings
abstract class Tapping {
    @get:Rule
    val rule = createAndroidComposeRule<MainActivity>()

    fun see(what: SemanticsMatcher): SemanticsNodeInteraction {
        try {
            rule.waitUntil("There is: ${what.description}", 10_000) { rule.onAllNodes(what).fetchSemanticsNodes().isNotEmpty() }
        } catch (e: Throwable) {
            shoot("failed")
            throw e
        }

        return rule.onAllNodes(what).onFirst()
    }

    fun see(words: String) = see(hasText(words))
    fun seeButton(words: String) = see((hasText(words) or hasContentDescription(words)) and hasClickAction())

    fun missing(what: SemanticsMatcher) {
        rule.waitUntil("Gone: ${what.description}", 5_000) { rule.onAllNodes(what).fetchSemanticsNodes().isEmpty() }
    }

    fun tap(words: String) = seeButton(words).performClick()
    fun tapPicture(words: String) = see(hasContentDescription(words)).performClick()
    fun write(field: String, words: String) = see(hasText(field) and hasSetTextAction()).performTextInput(words)
    fun scrollTo(words: String) = see(hasScrollToNodeAction()).performScrollToNode(hasText(words))

    // The value of a text field, without its label
    fun checkField(field: String, value: String) = see(hasText(field) and hasSetTextAction()).let {
        assertEquals(value, it.fetchSemanticsNode().config.getOrNull(SemanticsProperties.EditableText)?.text)
    }

    fun startOver() {
        see(hasContentDescription("Recording"))

        // The app goes on where it was, which can be in a sheet if a test before this failed
        if (rule.onAllNodes(hasText("Cancel")).fetchSemanticsNodes().isNotEmpty()) tap("Cancel")

        tapPicture("Recording")
        tap("Start over")
    }

    fun shoot(name: String) {
        val tests = InstrumentationRegistry.getInstrumentation()
        val folder = File(tests.targetContext.filesDir, "pictures")

        // What the tests see can be there before it's on the screen
        val drawn = CountDownLatch(1)

        rule.runOnIdle {
            rule.activity.window.decorView.run {
                viewTreeObserver.registerFrameCommitCallback { drawn.countDown() }
                invalidate()
            }
        }
        drawn.await(5, TimeUnit.SECONDS)

        // The keyboard moves by itself, and isn't something that the tests can wait for
        Thread.sleep(700)
        folder.mkdirs()
        File(folder, "$name.jpg").outputStream().use { tests.uiAutomation.takeScreenshot().compress(Bitmap.CompressFormat.JPEG, 85, it) }
    }
}
