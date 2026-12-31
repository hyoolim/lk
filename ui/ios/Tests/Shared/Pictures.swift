import XCTest

extension XCTestCase {
    func shoot(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIApplication().screenshot())

        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }
}
