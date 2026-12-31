import XCTest

extension XCTestCase {
    // Its fields are still there while it moves away, and would get what's typed next
    func waitForSheet() {
        XCTAssert(XCUIApplication().textFields["What"].waitForNonExistence(timeout: 20))
    }

    func shoot(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIApplication().screenshot())

        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }
}
