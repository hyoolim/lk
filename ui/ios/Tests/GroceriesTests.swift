import XCTest

// Taps through the app like someone would. run.sh then takes the recording, and compares it with the other devices
final class GroceriesTests: XCTestCase {
    let app = XCUIApplication()

    override func setUp() {
        continueAfterFailure = false
        app.launch()
    }

    func shoot(_ name: String) {
        let shot = XCTAttachment(screenshot: app.screenshot())

        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }

    func add(_ what: String, _ shelf: String?) {
        app.buttons["Add"].tap()

        let field = app.textFields["What"]

        XCTAssert(field.waitForExistence(timeout: 5))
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
            XCTAssert(app.buttons[what].waitForExistence(timeout: 5))
        }

        app.buttons["Carrots"].tap()
        XCTAssert(app.staticTexts["1 of 4"].waitForExistence(timeout: 5))
        shoot("1-list")

        // The rule of the program refuses this
        add("rye bread", nil)
        app.buttons["Add to list"].tap()
        XCTAssert(app.alerts["That is on the list already"].waitForExistence(timeout: 5))
        shoot("3-refused")
        app.alerts.buttons["OK"].tap()
        app.buttons["Cancel"].tap()

        app.buttons["Soap"].swipeLeft()
        app.buttons["Remove"].tap()
        XCTAssert(app.staticTexts["1 of 3"].waitForExistence(timeout: 5))
        app.switches["Hide what I have"].switches.firstMatch.tap()
        XCTAssert(app.buttons["Carrots"].waitForNonExistence(timeout: 5))
        shoot("4-hidden")
    }

    // Starts with whatever recording run.sh gave the app
    func testRecordingFromElsewhere() {
        let field = app.textFields["What"]

        XCTAssert(field.waitForExistence(timeout: 10))
        XCTAssertEqual(field.value as? String, "carrots")
        shoot("5-from-the-web")
        app.buttons["Cancel"].tap()
        XCTAssert(app.buttons["Oat milk"].waitForExistence(timeout: 5))
        XCTAssert(app.staticTexts["1 of 3"].exists)
    }
}
