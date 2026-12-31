import XCTest

// Taps through the app like someone would. run.sh then takes the recording, and compares it with the other devices
final class GroceriesTests: XCTestCase {
    let app = XCUIApplication()

    override func setUp() {
        continueAfterFailure = false
        app.launch()
    }

    func add(_ what: String, _ shelf: String?) {
        app.buttons["Add"].tap()

        let field = app.textFields["What"]

        XCTAssert(field.waitForExistence(timeout: 20))
        field.tap()
        field.typeText(what)

        if let shelf {
            let menu = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Shelf'")).firstMatch
            let choice = app.buttons[shelf].firstMatch

            menu.tap()

            // The keyboard of a simulator can still move the sheet, and then the first tap gets lost
            if !choice.waitForExistence(timeout: 3) {
                menu.tap()
            }

            choice.tap()
        }
    }

    func testShopping() {
        // The app goes on where it was, which can be in a sheet if a test before this failed
        if app.buttons["Cancel"].exists {
            app.buttons["Cancel"].tap()
        }

        app.buttons["Recording"].tap()
        app.buttons["Start over"].tap()

        for (what, shelf) in [("Carrots", nil), ("Oat milk", "Dairy"), ("Rye bread", "Bakery"), ("Soap", "Household")] {
            add(what, shelf)

            if what == "Rye bread" {
                shoot("2-sheet")
            }

            app.buttons["Add to list"].tap()
            waitForSheet()
            XCTAssert(app.buttons[what].waitForExistence(timeout: 20))
        }

        app.buttons["Tick Carrots"].tap()
        XCTAssert(app.staticTexts["1 of 4"].waitForExistence(timeout: 20))
        shoot("1-list")

        // The rule of the program refuses this
        add("rye bread", nil)
        app.buttons["Add to list"].tap()
        XCTAssert(app.alerts["That is on the list already"].waitForExistence(timeout: 20))
        shoot("3-refused")
        app.alerts.buttons["OK"].tap()
        app.buttons["Cancel"].tap()
        waitForSheet()

        // The screen of one item, and back again in both ways
        app.buttons["Oat milk"].tap()

        let note = app.textFields["Note"]

        XCTAssert(note.waitForExistence(timeout: 20))
        note.tap()
        note.typeText("The one without sugar")
        shoot("6-item")
        app.buttons["Save"].tap()
        XCTAssert(note.waitForNonExistence(timeout: 20))
        app.buttons["Rye bread"].tap()
        XCTAssert(note.waitForExistence(timeout: 20))
        app.navigationBars["Rye bread"].buttons.firstMatch.tap()
        XCTAssert(note.waitForNonExistence(timeout: 20))
        XCTAssert(app.buttons["Soap"].waitForExistence(timeout: 20))
        app.buttons["Soap"].swipeLeft()

        // On a slow Mac, the first swipe can be lost while the screen before it still moves away
        if !app.buttons["Remove"].waitForExistence(timeout: 5) {
            app.buttons["Soap"].swipeLeft()
        }

        app.buttons["Remove"].tap()
        XCTAssert(app.staticTexts["1 of 3"].waitForExistence(timeout: 20))
        app.switches["Hide what I have"].switches.firstMatch.tap()
        XCTAssert(app.buttons["Carrots"].waitForNonExistence(timeout: 20))
        shoot("4-hidden")
    }

    // Starts with whatever recording run.sh gave the app
    func testRecordingFromElsewhere() {
        let name = app.textFields["Name"]

        XCTAssert(name.waitForExistence(timeout: 20))
        XCTAssertEqual(name.value as? String, "Oat milk")
        shoot("5-from-the-web")
    }

    func testRecordingFromAndroid() {
        XCTAssert(app.staticTexts["1 of 3"].waitForExistence(timeout: 20))
        XCTAssert(app.buttons["Oat milk"].exists)
        XCTAssertFalse(app.buttons["Carrots"].exists)
    }

    // An iPad shows the list next to what's open in it. Starts with the same recording
    func testBesideEachOther() {
        XCTAssert(app.textFields["Name"].waitForExistence(timeout: 20))
        XCTAssert(app.buttons["Rye bread"].isHittable)
        app.buttons["Rye bread"].tap()
        XCTAssert(app.navigationBars["Rye bread"].waitForExistence(timeout: 20))
        XCTAssertEqual(app.textFields["Name"].value as? String, "Rye bread")
        shoot("7-ipad")
    }
}
