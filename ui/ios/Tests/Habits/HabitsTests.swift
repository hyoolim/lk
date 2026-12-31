import XCTest

// Taps through the habit tracker like someone would, see test.sh
final class HabitsTests: XCTestCase {
    let app = XCUIApplication()

    override func setUp() {
        continueAfterFailure = false
        app.launch()
    }

    // An iPad has the tabs at the top, where they aren't in a tab bar for the tests
    func open(tab: String) {
        let button = app.tabBars.buttons[tab].firstMatch

        (button.waitForExistence(timeout: 20) ? button : app.buttons[tab].firstMatch).tap()
        XCTAssert(app.navigationBars[tab].waitForExistence(timeout: 20))
    }

    func anything(with text: String) -> XCUIElement {
        app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", text)).firstMatch
    }

    func add(_ what: String) {
        app.buttons["Add"].tap()

        let field = app.textFields["What"]

        XCTAssert(field.waitForExistence(timeout: 20))
        field.tap()
        field.typeText(what)
    }

    func testHabits() {
        if app.buttons["Cancel"].exists {
            app.buttons["Cancel"].tap()
        }

        app.buttons["Recording"].tap()
        app.buttons["Start over"].tap()

        add("Read")
        app.steppers.firstMatch.buttons.element(boundBy: 1).tap()
        shoot("2-sheet")
        app.buttons["Add habit"].tap()
        waitForSheet()
        XCTAssert(app.buttons["Read"].waitForExistence(timeout: 20))
        add("Run")
        app.buttons["Add habit"].tap()
        waitForSheet()
        XCTAssert(app.buttons["Run"].waitForExistence(timeout: 20))
        app.buttons["Tick Read"].tap()
        XCTAssert(anything(with: "1 of 6").waitForExistence(timeout: 20))
        shoot("1-today")

        // Another day of this month, and today again
        open(tab: "Calendar")

        let calendar = Calendar(identifier: .gregorian), today = calendar.component(.day, from: .now)
        let other = today > 1 ? today - 1 : today + 1, format = DateFormatter()

        format.dateFormat = "MMMM"
        format.locale = Locale(identifier: "en_US")

        let month = format.string(from: .now)

        pick(day: other, month)
        XCTAssert(app.staticTexts[today > 1 ? "You had no habits then" : "This day has not come yet"].waitForExistence(timeout: 20))
        pick(day: today, month)
        XCTAssert(app.buttons["Tick Run"].waitForExistence(timeout: 20))
        app.buttons["Tick Run"].tap()
        shoot("3-calendar")

        open(tab: "Progress")
        XCTAssert(app.staticTexts["1 day"].firstMatch.waitForExistence(timeout: 20))
        shoot("4-progress")

        // It asks before it removes one that has something in it
        open(tab: "Today")
        app.buttons["Run"].tap()
        XCTAssert(app.navigationBars["Run"].waitForExistence(timeout: 20))
        shoot("5-habit")
        app.swipeUp()
        app.buttons["Remove habit"].tap()
        XCTAssert(app.alerts["Remove habit?"].waitForExistence(timeout: 20))
        shoot("6-asks")
        app.alerts.buttons["Cancel"].tap()
        XCTAssert(app.navigationBars["Run"].exists)
        app.buttons["Remove habit"].tap()
        XCTAssert(app.alerts["Remove habit?"].waitForExistence(timeout: 20))
        app.alerts.buttons["Remove habit"].tap()
        XCTAssert(app.navigationBars["Today"].waitForExistence(timeout: 20))
        XCTAssert(app.buttons["Run"].waitForNonExistence(timeout: 20))
        XCTAssert(app.buttons["Read"].exists)
    }

    func pick(day: Int, _ month: String) {
        let button = app.buttons.matching(NSPredicate(format: "label CONTAINS %@ OR label CONTAINS %@", "\(month) \(day)", "\(day) \(month)")).firstMatch
        let text = app.staticTexts["\(day)"].firstMatch

        if button.waitForExistence(timeout: 20) {
            button.tap()
        } else if text.exists {
            text.tap()
        } else {
            XCTFail("There is no day \(day) of \(month) in \(app.debugDescription)")
        }
    }

    // Starts with whatever recording test.sh gave the app
    func testRecordingFromElsewhere() {
        XCTAssert(app.navigationBars["Progress"].waitForExistence(timeout: 20))
        XCTAssert(app.staticTexts["28 days"].exists)
        shoot("7-from-the-web")
        open(tab: "Calendar")
        shoot("8-marked")
    }

    func testRecordingFromAndroid() {
        XCTAssert(app.navigationBars["Today"].waitForExistence(timeout: 20))
        XCTAssert(app.buttons["Read"].waitForExistence(timeout: 20))
        XCTAssertFalse(app.buttons["Run"].exists)
    }

    func testBesideEachOther() {
        XCTAssert(app.buttons["Today"].firstMatch.waitForExistence(timeout: 20))
        open(tab: "Today")

        let habit = app.buttons.matching(NSPredicate(format: "label BEGINSWITH 'Read'")).firstMatch

        habit.tap()
        XCTAssert(app.navigationBars["Read"].waitForExistence(timeout: 20))
        XCTAssert(habit.isHittable)
        shoot("9-ipad")
    }
}
