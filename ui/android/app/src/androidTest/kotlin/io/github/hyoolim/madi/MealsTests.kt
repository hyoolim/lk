package io.github.hyoolim.madi

import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasContentDescription
import androidx.compose.ui.test.hasScrollToNodeAction
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.test.performSemanticsAction
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.swipeLeft
import org.junit.Test
import java.time.LocalDate
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle

// Taps through the app like someone would, see test.sh. The recipes are from tests/ui/recipes.madi
class MealsTests : Tapping() {
    private fun choose(kind: String) {
        tap("Kind")
        tap(kind)
    }

    private fun remove(what: String) {
        seeButton(what).performTouchInput { swipeLeft() }
        missing(hasText(what) and hasClickAction())
    }

    private fun pick(day: LocalDate) =
        see(hasContentDescription(day.format(DateTimeFormatter.ofLocalizedDate(FormatStyle.FULL)), substring = true)).performClick()

    @Test
    fun meals() {
        // Without a network it says so, and can try again
        goOnline(false)
        startOver()
        seeButton("Try again")
        shoot("0-offline")
        goOnline()
        tap("Try again")

        // Getting to the end of the list brings more
        seeButton("Smoky beef stew")
        shoot("1-recipes")
        scrollTo("Smoky dessert stew")
        scrollTo("Quick beef soup")
        tap("Quick beef soup")
        see("Olive oil")
        shoot("2-recipe")
        tap("Plan it")
        see(hasContentDescription("Time, ", substring = true)).performClick()
        see(hasContentDescription("7 o'clock")).performClick()
        see(hasContentDescription("15 minutes")).performClick()
        shoot("3-time")
        tap("OK")
        see(hasContentDescription("7:15", substring = true))
        shoot("4-sheet")
        tap("Plan dinner")
        seePart("Planned for")
        tap("Add to shopping list")
        see("5 things added to your list")
        shoot("5-message")
        tap("Show")

        tap("2 Onions")
        remove("3 cloves Garlic")
        tap("Undo")
        remove("3 cloves Garlic")
        see("1 of 4")

        for (what in listOf("Soap", "soap")) {
            tap("Add")
            write("What", what)
            tap("Add to list")
        }

        // The rule of the program refuses this
        see("That is on the list already")
        shoot("6-refused")
        tap("Cancel")
        missing(hasText("Cancel"))
        scrollTo("Hide what I have")
        tap("Hide what I have")
        missing(hasText("2 Onions"))
        shoot("7-shopping")

        // Another day of this month, and today again
        tap("Plan")
        scrollTo("At 19:15")
        shoot("8-plan")

        // A guest sits down, and is moved to the other side of the table
        see(hasScrollToNodeAction()).performScrollToNode(hasContentDescription("Who sits where"))
        tapPicture("Seat 2")
        write("Name", "Ana")
        tap("Add guest")
        drag("Ana", "Seat 5")
        see(hasContentDescription("Seat 2"))
        missing(hasContentDescription("Seat 5"))
        shoot("8-table")
        scrollTo("Dinners")

        val today = LocalDate.now()

        pick(today.plusDays(if (today.dayOfMonth > 1) -1 else 1))
        scrollTo("Nothing planned. Open a recipe to plan it")
        scrollTo("Dinners")
        pick(today)
        scrollTo("At 19:15")
        tapPicture("Tick Quick beef soup")
        see(hasContentDescription("Stars")).performSemanticsAction(SemanticsActions.SetProgress) { set -> check(set(5f)) }
        shoot("9-stars")
        tap("Had it")
        see("★★★★★")

        tap("Cooked")
        tapPicture("More: Goal for a week")
        see("1 of 5")
        shoot("10-cooked")

        // A recipe of one's own, which asks before it's removed
        tap("Recipes")
        tap("Add")
        write("Name", "Toast")
        write("What it needs, with commas", "Bread, butter")
        tap("Add recipe")
        see("Toast is with your own recipes")
        choose("My own")
        tap("Toast")
        scrollTo("Remove recipe")
        tap("Remove recipe")
        see("Remove recipe?")
        shoot("11-asks")
        tap("Cancel")
        missing(hasText("Remove recipe?"))
        tap("Remove recipe")
        see("Remove recipe?")
        rule.onAllNodes(hasText("Remove recipe") and hasClickAction()).let { it[it.fetchSemanticsNodes().size - 1] }.performClick()
        see("Nothing here yet")

        // Going back is a step like any other
        choose("All")
        write("Search", "golden seafood")
        tap("Search the web for 'golden seafood'")
        tap("Golden seafood skewers")
        tapPicture("Back")
        missing(hasContentDescription("Back"))
        tap("Golden seafood skewers")
        see(hasContentDescription("Back"))
        scrollTo("Cook it slowly.")
    }

    // Starts with whatever recording test.sh gave the app. Nothing is asked again
    @Test
    fun recordingFromElsewhere() {
        scrollTo("Cook it slowly.")
        shoot("from-elsewhere")
        tap("Cooked")
        scrollTo("★★★★★")
        tap("Shopping")
        scrollTo("Soap")
        missing(hasText("2 Onions"))
    }

    // A tablet shows the list next to what's open in it
    @Test
    fun besideEachOther() {
        startOver()
        tap("Smoky beef stew")
        see("Olive oil")
        seeButton("Smoky beef stew").assertIsDisplayed()
        shoot("tablet")
    }
}
