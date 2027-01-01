package io.github.hyoolim.madi

import android.graphics.Bitmap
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
import androidx.compose.ui.test.performTouchInput
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Rule
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

// What someone does on the phone, and what they see
abstract class Tapping {
    @get:Rule
    val rule = createAndroidComposeRule<MainActivity>()

    // test.sh starts this server, and nothing listens on the other port
    fun goOnline(isOnline: Boolean = true) {
        Web.instead = if (isOnline) "http://localhost:8091" else "http://localhost:1"
    }

    init { goOnline() }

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

    // In small steps, like a finger
    fun drag(what: String, to: String) {
        val end = see(hasContentDescription(to)).fetchSemanticsNode().boundsInRoot.center
        val node = see(hasContentDescription(what))
        val by = end - node.fetchSemanticsNode().boundsInRoot.center

        node.performTouchInput {
            down(center)
            repeat(10) { moveBy(by / 10f) }
            up()
        }
    }

    fun write(field: String, words: String) = see(hasText(field) and hasSetTextAction()).performTextInput(words)
    fun seePart(words: String) = see(hasText(words, substring = true))

    // The end of a list can load more
    fun scrollTo(words: String) {
        for (i in 1..20) {
            if (runCatching { see(hasScrollToNodeAction()).performScrollToNode(hasText(words)) }.isSuccess) return

            Thread.sleep(300)
            rule.waitForIdle()
        }

        shoot("failed")
        throw AssertionError("There is no $words in the list")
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

        // Pictures and the keyboard come by themselves, and aren't something that the tests can wait for
        Thread.sleep(700)
        rule.waitForIdle()

        // What the tests see can be there before it's on the screen
        val drawn = CountDownLatch(1)

        rule.runOnIdle {
            rule.activity.window.decorView.run {
                viewTreeObserver.registerFrameCommitCallback { drawn.countDown() }
                invalidate()
            }
        }
        drawn.await(5, TimeUnit.SECONDS)

        Thread.sleep(200)
        folder.mkdirs()
        File(folder, "$name.jpg").outputStream().use { tests.uiAutomation.takeScreenshot().compress(Bitmap.CompressFormat.JPEG, 85, it) }
    }
}
