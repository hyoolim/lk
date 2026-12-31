package io.github.hyoolim.madi

import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasContentDescription
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.performClick
import org.junit.Test
import java.time.LocalDate
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle

// Taps through the habit tracker like someone would, see test.sh
class HabitsTests : Tapping() {
    private fun add(what: String) {
        tap("Add")
        write("What", what)
    }

    private fun pick(day: LocalDate) =
        see(hasContentDescription(day.format(DateTimeFormatter.ofLocalizedDate(FormatStyle.FULL)), substring = true)).performClick()

    @Test
    fun habits() {
        startOver()
        add("Read")
        tapPicture("More: Times a week")
        shoot("2-sheet")
        tap("Add habit")
        seeButton("Read")
        add("Run")
        tap("Add habit")
        seeButton("Run")
        tapPicture("Tick Read")
        see("1 of 6")
        shoot("1-today")

        // Another day of this month, and today again
        tap("Calendar")

        val today = LocalDate.now()

        pick(today.plusDays(if (today.dayOfMonth > 1) -1 else 1))
        see(if (today.dayOfMonth > 1) "You had no habits then" else "This day has not come yet")
        pick(today)
        tapPicture("Tick Run")
        shoot("3-calendar")
        tap("Progress")
        see("1 day")
        shoot("4-progress")

        // It asks before it removes one that has something in it
        tap("Today")
        tap("Run")
        checkField("Name", "Run")
        shoot("5-habit")
        scrollTo("Remove habit")
        tap("Remove habit")
        see("Remove habit?")
        shoot("6-asks")
        tap("Cancel")
        missing(hasText("Remove habit?"))
        tap("Remove habit")
        see("Remove habit?")
        rule.onAllNodes(hasText("Remove habit") and hasClickAction()).let { it[it.fetchSemanticsNodes().size - 1] }.performClick()
        seeButton("Read")
        missing(hasText("Run") and hasClickAction())
    }

    // Starts with whatever recording test.sh gave the app
    @Test
    fun recordingFromElsewhere() {
        see("28 days")
        shoot("7-from-elsewhere")
        tap("Calendar")
        see(hasContentDescription(", marked", substring = true))
        shoot("8-marked")
    }

    @Test
    fun recordingFromIphone() {
        // How many of them were this week depends on when this runs
        see(hasText(" of 6", substring = true))
        seeButton("Read")
        missing(hasText("Run") and hasClickAction())
        shoot("10-dark")
    }

    @Test
    fun besideEachOther() {
        tap("Today")
        tap("Read")
        checkField("Name", "Read")
        seeButton("Read").assertIsDisplayed()
        shoot("9-tablet")
    }
}
