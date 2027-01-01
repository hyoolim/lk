import XCTest

// What someone does on the phone, and what they see
class Tapping: XCTestCase {
    let app = XCUIApplication()

    // A Mac that's busy can take this long
    let patience = 20.0

    func start(isOnline: Bool = true) {
        continueAfterFailure = false

        // test.sh starts this server, and nothing listens on the other port
        app.launchEnvironment["MADI_WEB"] = isOnline ? "http://localhost:8091" : "http://localhost:1"
        app.launchEnvironment["MADI_TOAST"] = "20"
        app.launch()
    }

    func anything(with words: String) -> XCUIElement {
        app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", words)).firstMatch
    }

    func button(startingWith words: String) -> XCUIElement {
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", words)).firstMatch
    }

    @discardableResult
    func see(_ what: XCUIElement) -> XCUIElement {
        let isThere = what.waitForExistence(timeout: patience)

        if !isThere { shoot("failed") }

        XCTAssert(isThere, "There is no \(what)")
        return what
    }

    func missing(_ what: XCUIElement) {
        XCTAssert(what.waitForNonExistence(timeout: patience), "There still is \(what)")
    }

    func tap(_ words: String) {
        see(app.buttons[words].firstMatch).tap()
    }

    func write(_ words: String, in field: String) {
        see(app.textFields[field]).tap()
        app.textFields[field].typeText(words)
    }

    // An iPad has the tabs at the top, where they aren't in a tab bar for the tests
    func open(tab: String) {
        let button = app.tabBars.buttons[tab].firstMatch

        (button.waitForExistence(timeout: 5) ? button : see(app.buttons[tab].firstMatch)).tap()
        see(app.navigationBars[tab])
    }

    // Its fields are still there while it moves away, and would get what's typed next
    func endSheet(_ words: String) {
        tap(words)
        missing(app.buttons["Cancel"])
    }

    func scroll(to what: XCUIElement, up: Bool = false) {
        for _ in 0..<12 where !(what.exists && what.isHittable) {
            if up { app.swipeDown() } else { app.swipeUp() }
        }

        see(what)
    }

    func shoot(_ name: String) {
        let shot = XCTAttachment(screenshot: app.screenshot())

        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }
}
