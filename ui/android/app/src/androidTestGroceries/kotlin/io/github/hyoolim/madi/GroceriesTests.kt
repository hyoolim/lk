package io.github.hyoolim.madi

import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.swipeLeft
import org.junit.Test

// Taps through the app like someone would, see test.sh
class GroceriesTests : Tapping() {
    private fun add(what: String, shelf: String?) {
        tap("Add")
        write("What", what)

        if (shelf != null) {
            tap("Shelf")
            tap(shelf)
        }
    }

    @Test
    fun shopping() {
        startOver()

        for ((what, shelf) in listOf("Carrots" to null, "Oat milk" to "Dairy", "Rye bread" to "Bakery", "Soap" to "Household")) {
            add(what, shelf)

            if (what == "Rye bread") shoot("2-sheet")

            tap("Add to list")
            seeButton(what)
        }

        tapPicture("Tick Carrots")
        see("1 of 4")
        shoot("1-list")

        // The rule of the program refuses this
        add("rye bread", null)
        tap("Add to list")
        see("That is on the list already")
        shoot("3-refused")
        tap("Cancel")

        // The screen of one item, and back again in both ways
        tap("Oat milk")
        write("Note", "The one without sugar")
        shoot("6-item")
        tap("Save")
        missing(hasText("Note"))
        tap("Rye bread")
        see("Note")
        tapPicture("Back")
        missing(hasText("Note"))
        seeButton("Soap").performTouchInput { swipeLeft() }
        see("1 of 3")
        tap("Hide what I have")
        missing(hasText("Carrots") and hasClickAction())
        shoot("4-hidden")
    }

    // Starts with whatever recording test.sh gave the app
    @Test
    fun recordingFromElsewhere() {
        checkField("Name", "Oat milk")
        shoot("5-from-elsewhere")
    }

    @Test
    fun recordingFromIphone() {
        see("1 of 3")
        seeButton("Oat milk")
        missing(hasText("Carrots") and hasClickAction())
        shoot("8-dark")
    }

    // A tablet shows the list next to what's open in it. Starts with the same recording
    @Test
    fun besideEachOther() {
        checkField("Name", "Oat milk")
        seeButton("Rye bread").assertIsDisplayed()
        tap("Rye bread")
        checkField("Name", "Rye bread")
        shoot("7-tablet")
    }
}
