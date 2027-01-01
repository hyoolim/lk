import XCTest

// Taps through the app like someone would. test.sh then takes the recording, and compares it with the other devices.
// The recipes are from tests/ui/recipes.madi
final class MealsTests: Tapping {
    func testMeals() {
        start(isOnline: false)

        // The app goes on where it was, which can be in a sheet if a test before this failed
        if app.buttons["Cancel"].exists { tap("Cancel") }

        tap("Recording")
        tap("Start over")

        // Without a network it says so, and can try again, also after the app was closed
        see(app.buttons["Try again"])
        shoot("0-offline")
        start()
        tap("Try again")

        // Getting to the end of the list brings more
        see(button(startingWith: "Smoky beef stew"))
        shoot("1-recipes")
        scroll(to: button(startingWith: "Smoky dessert stew"))

        scroll(to: button(startingWith: "Quick beef soup"), up: true)
        button(startingWith: "Quick beef soup").tap()
        see(app.staticTexts["Olive oil"])
        shoot("2-recipe")
        tap("Plan it")

        // iOS has a wheel for the time, which goes to what's typed there
        see(app.buttons.matching(NSPredicate(format: "label CONTAINS '6:30' OR value CONTAINS '6:30'")).firstMatch).tap()
        see(app.pickerWheels.firstMatch).adjust(toPickerWheelValue: "7")
        shoot("3-sheet")

        // A tap beside the wheel closes that, and one beside the sheet would close both
        app.coordinate(withNormalizedOffset: CGVector(dx: 0.2, dy: 0.85)).tap()
        missing(app.pickerWheels.firstMatch)
        endSheet("Plan dinner")
        see(anything(with: "Planned for"))
        tap("Add to shopping list")
        see(anything(with: "5 things added to your list"))
        shoot("4-message")
        tap("Show")

        see(app.navigationBars["Shopping"])
        tap("2 Onions")
        remove("3 cloves Garlic")
        tap("Undo")
        see(app.buttons["3 cloves Garlic"])
        remove("3 cloves Garlic")
        see(anything(with: "1 of 4"))

        for what in ["Soap", "soap"] {
            tap("Add")
            write(what, in: "What")
            tap("Add to list")

            if what == "Soap" { missing(app.buttons["Cancel"]) }
        }

        // The rule of the program refuses this
        see(app.alerts["That is on the list already"])
        shoot("5-refused")
        app.alerts.buttons["OK"].tap()
        endSheet("Cancel")
        app.switches["Hide what I have"].switches.firstMatch.tap()
        missing(app.buttons["2 Onions"])
        shoot("6-shopping")

        open(tab: "Plan")
        see(anything(with: "At 19:30"))
        shoot("7-plan")

        // A guest sits down, and is moved to the other side of the table
        scroll(to: app.buttons["Seat 5"])
        tap("Seat 2")
        write("Ana", in: "Name")
        endSheet("Add guest")
        see(app.buttons["Ana"]).press(forDuration: 0.1, thenDragTo: app.buttons["Seat 5"])
        see(app.buttons["Seat 2"])
        missing(app.buttons["Seat 5"])
        XCTAssert(app.buttons["Ana"].frame.midY > app.buttons["Seat 2"].frame.midY + 50)
        shoot("7-table")
        for _ in 0..<3 { app.swipeDown() }

        // Another day of this month, and today again
        let calendar = Calendar(identifier: .gregorian), today = calendar.component(.day, from: .now)

        pick(day: today > 1 ? today - 1 : today + 1)
        see(app.staticTexts["Nothing planned. Open a recipe to plan it"])
        pick(day: today)
        tap("Tick Quick beef soup")
        see(app.sliders.firstMatch).adjust(toNormalizedSliderPosition: 1)
        shoot("8-stars")
        endSheet("Had it")
        see(anything(with: "★★★★★"))

        open(tab: "Cooked")
        app.steppers.firstMatch.buttons.element(boundBy: 1).tap()
        see(anything(with: "1 of 5"))
        shoot("9-cooked")

        // A recipe of one's own, which asks before it's removed
        open(tab: "Recipes")
        tap("Add")
        write("Toast", in: "Name")
        write("Bread, butter", in: "What it needs, with commas")
        endSheet("Add recipe")
        see(anything(with: "Toast is with your own recipes"))
        choose("My own")
        see(button(startingWith: "Toast")).tap()
        scroll(to: app.buttons["Remove recipe"])
        app.buttons["Remove recipe"].tap()
        see(app.alerts["Remove recipe?"])
        shoot("10-asks")
        app.alerts.buttons["Cancel"].tap()
        XCTAssert(app.navigationBars["Toast"].exists)
        tap("Remove recipe")
        see(app.alerts["Remove recipe?"]).buttons["Remove recipe"].tap()
        see(app.staticTexts["Nothing here yet"])

        // Going back with the button of iOS is a step like any other
        choose("All")
        write("golden seafood", in: "Search")
        tap("Search the web for 'golden seafood'")
        see(button(startingWith: "Golden seafood skewers")).tap()
        see(app.navigationBars["Golden seafood skewers"]).buttons.firstMatch.tap()
        see(app.navigationBars["Recipes"])
        see(button(startingWith: "Golden seafood skewers")).tap()
        scroll(to: app.staticTexts["Cook it slowly."])
    }

    func choose(_ kind: String) {
        see(button(startingWith: "Kind")).tap()
        see(app.buttons[kind].firstMatch).tap()
    }

    func remove(_ what: String) {
        see(app.buttons[what]).swipeLeft()

        // On a slow Mac, the first swipe can be lost while something still moves
        if !app.buttons["Remove"].waitForExistence(timeout: 5) { app.buttons[what].swipeLeft() }

        app.buttons["Remove"].tap()
        missing(app.buttons[what])
    }

    func pick(day: Int) {
        let format = DateFormatter()

        format.dateFormat = "MMMM"
        format.locale = Locale(identifier: "en_US")

        let month = format.string(from: .now)
        let there = NSPredicate(format: "label CONTAINS %@ OR label CONTAINS %@", "\(month) \(day)", "\(day) \(month)")

        see(app.buttons.matching(there).firstMatch).tap()
    }

    // Starts with whatever recording test.sh gave the app. Nothing is asked again, so it works without a network
    func testRecordingFromElsewhere() {
        start(isOnline: false)
        see(app.navigationBars.firstMatch)
        scroll(to: app.staticTexts["Cook it slowly."])
        shoot("11-from-elsewhere")
        open(tab: "Cooked")
        scroll(to: anything(with: "★★★★★"))
        open(tab: "Shopping")
        see(app.buttons["Soap"])
        XCTAssertFalse(app.buttons["2 Onions"].exists)
    }

    // An iPad shows the list next to what's open in it
    func testBesideEachOther() {
        start()

        // The list moves to the side when the first recipes come, and a tap before that can get lost
        see(anything(with: "Nothing is open"))
        see(button(startingWith: "Smoky beef stew")).tap()
        see(app.navigationBars["Smoky beef stew"])
        see(app.staticTexts["Olive oil"])
        XCTAssert(button(startingWith: "Smoky beef stew").isHittable)
        shoot("12-ipad")
    }
}
