import AppKit

// What someone does in the window, and what they see. This reads what VoiceOver would read, and presses real keys
struct Element {
    let ax: AXUIElement

    func ask<T>(_ name: String) -> T? {
        var value: CFTypeRef?

        guard AXUIElementCopyAttributeValue(ax, name as CFString, &value) == .success, let value else { return nil }

        return value as? T
    }

    var role: String { ask(kAXRoleAttribute) ?? "" }
    var children: [Element] { ((ask(kAXChildrenAttribute) as [AXUIElement]?) ?? []).map(Element.init) }
    var value: String {
        let what: Any? = ask(kAXValueAttribute)

        return what.map { "\($0)" } ?? ""
    }

    var isEnabled: Bool { ask(kAXEnabledAttribute) ?? true }

    // A text is its own value, and everything else has a name
    var label: String {
        let names: [String] = [kAXTitleAttribute, kAXDescriptionAttribute, kAXPlaceholderValueAttribute].compactMap { ask($0) }

        return names.first { !$0.isEmpty } ?? (role == kAXStaticTextRole ? value : (titled?.value ?? ""))
    }

    private var titled: Element? {
        var value: CFTypeRef?

        guard AXUIElementCopyAttributeValue(ax, kAXTitleUIElementAttribute as CFString, &value) == .success, let value else { return nil }

        return Element(ax: value as! AXUIElement)
    }

    var all: [Element] { [self] + children.flatMap(\.all) }

    var frame: CGRect {
        var place = CGPoint.zero, size = CGSize.zero, value: CFTypeRef?

        if AXUIElementCopyAttributeValue(ax, kAXPositionAttribute as CFString, &value) == .success { AXValueGetValue(value as! AXValue, .cgPoint, &place) }

        if AXUIElementCopyAttributeValue(ax, kAXSizeAttribute as CFString, &value) == .success { AXValueGetValue(value as! AXValue, .cgSize, &size) }

        return CGRect(origin: place, size: size)
    }

    func act(_ name: String) { AXUIElementPerformAction(ax, name as CFString) }

    func set(_ name: String, _ value: CFTypeRef) { AXUIElementSetAttributeValue(ax, name as CFString, value) }

    func show(_ depth: Int = 0) -> String {
        let place = [frame.minX, frame.minY, frame.width, frame.height].map { String(format: "%.0f", $0) }.joined(separator: " ")

        return String(repeating: "  ", count: depth) + "\(role) '\(label)' = \(value.prefix(60)) (\(place))\n"
            + children.map { $0.show(depth + 1) }.joined()
    }
}

// The places of the keys, which are the same on every keyboard
enum Key {
    static let w: CGKeyCode = 13, n: CGKeyCode = 45, left: CGKeyCode = 33
    static let one: CGKeyCode = 18, two: CGKeyCode = 19, three: CGKeyCode = 20, four: CGKeyCode = 21
    static let enter: CGKeyCode = 36, escape: CGKeyCode = 53
}

final class Tapping {
    let app: Element, pid: pid_t, out: String

    // A Mac that's busy can take this long
    let patience = 20.0

    init(pid: pid_t, out: String) {
        self.pid = pid
        self.out = out
        app = Element(ax: AXUIElementCreateApplication(pid))
    }

    var window: Element { app.children.first { $0.role == kAXWindowRole } ?? app }

    func fail(_ why: String) -> Never {
        shoot("failed")
        print((app.children.first { $0.role == kAXWindowRole })?.show() ?? "no window")
        print("FAILED: \(why)")
        exit(1)
    }

    func wait(_ why: String, _ test: () -> Bool) {
        let end = Date.now + patience

        while !test() {
            if Date.now > end { fail(why) }

            usleep(100_000)
        }
    }

    func find(_ words: String, _ roles: [String] = []) -> Element? {
        let there = window.all.filter { roles.isEmpty || roles.contains($0.role) }

        return there.first { $0.label == words } ?? there.first { $0.label.hasPrefix(words) } ?? (roles.isEmpty ? there.first { $0.label.contains(words) } : nil)
    }

    @discardableResult
    func see(_ words: String, _ roles: [String] = []) -> Element {
        var found: Element?

        wait("There is no '\(words)'") { found = find(words, roles); return found != nil }
        return found!
    }

    func missing(_ words: String, _ roles: [String] = []) {
        wait("There still is '\(words)'") { find(words, roles) == nil }
    }

    func press(_ words: String, _ roles: [String] = [kAXButtonRole, kAXCheckBoxRole]) {
        let button = see(words, roles)

        reveal(button)
        button.act(kAXPressAction)
    }

    // Turns the wheel until it's on the screen. What's at the top and bottom can be below something else
    func reveal(_ what: Element) {
        for _ in 0..<60 {
            let place = what.frame, whole = window.frame

            if place.height == 0 { return }

            let by = place.maxY > whole.maxY - 20 ? -1 : place.minY < whole.minY + 55 ? 1 : 0

            if by == 0 { return }

            turn(at: CGPoint(x: place.midX, y: whole.midY), by: by * 120)
        }
    }

    func turn(at place: CGPoint, by pixels: Int) {
        CGEvent(mouseEventSource: nil, mouseType: .mouseMoved, mouseCursorPosition: place, mouseButton: .left)?.post(tap: .cghidEventTap)

        let wheel = CGEvent(scrollWheelEvent2Source: nil, units: .pixel, wheelCount: 1, wheel1: Int32(pixels), wheel2: 0, wheel3: 0)

        wheel?.location = place
        wheel?.post(tap: .cghidEventTap)
        usleep(80_000)
    }

    // With the pointer, as most people do
    func click(_ what: Element) {
        reveal(what)
        click(CGPoint(x: what.frame.midX, y: what.frame.midY))
    }

    func click(_ place: CGPoint) {
        for kind in [CGEventType.mouseMoved, .leftMouseDown, .leftMouseUp] {
            CGEvent(mouseEventSource: nil, mouseType: kind, mouseCursorPosition: place, mouseButton: .left)?.post(tap: .cghidEventTap)
            usleep(50_000)
        }
    }

    // Lets go a while after it got there, as a hand does
    func move(_ what: Element, to other: Element) {
        let from = CGPoint(x: what.frame.midX, y: what.frame.midY), to = CGPoint(x: other.frame.midX, y: other.frame.midY)
        let post = { (kind: CGEventType, place: CGPoint) in
            CGEvent(mouseEventSource: nil, mouseType: kind, mouseCursorPosition: place, mouseButton: .left)?.post(tap: .cghidEventTap)
            usleep(50_000)
        }

        post(.mouseMoved, from)
        post(.leftMouseDown, from)

        for step in 1...10 {
            let part = Double(step) / 10

            post(.leftMouseDragged, CGPoint(x: from.x + (to.x - from.x) * part, y: from.y + (to.y - from.y) * part))
        }

        post(.leftMouseUp, to)
    }

    func type(_ text: String) {
        for character in text {
            var codes = Array(String(character).utf16)

            for isDown in [true, false] {
                let event = CGEvent(keyboardEventSource: nil, virtualKey: 0, keyDown: isDown)

                event?.flags = []
                event?.keyboardSetUnicodeString(stringLength: codes.count, unicodeString: &codes)
                event?.post(tap: .cghidEventTap)
            }

            usleep(30_000)
        }
    }

    func key(_ code: CGKeyCode, _ flags: CGEventFlags = []) {
        for isDown in [true, false] {
            let event = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: isDown)

            event?.flags = flags
            event?.post(tap: .cghidEventTap)
        }

        usleep(200_000)
    }

    // The button for it is only there while the pointer is on the line, and only a move counts
    func remove(_ what: String) {
        var by = 60.0

        reveal(see(what, [kAXCheckBoxRole]))
        wait("There is no 'Remove \(what)'") {
            guard let line = find(what, [kAXCheckBoxRole])?.frame else { return false }

            by = by == 60 ? 64 : 60
            CGEvent(mouseEventSource: nil, mouseType: .mouseMoved, mouseCursorPosition: CGPoint(x: line.maxX + by, y: line.midY), mouseButton: .left)?
                .post(tap: .cghidEventTap)
            usleep(100_000)
            return find("Remove \(what)", [kAXButtonRole]) != nil
        }
        press("Remove \(what)")

        // A message at the bottom has the same words
        missing(what, [kAXCheckBoxRole])
    }

    // The button of the question, and not the one with the same name behind it
    func pressInAlert(_ words: String) {
        let sheets = window.all.filter { $0.role == kAXSheetRole }

        guard let button = sheets.last?.all.first(where: { $0.role == kAXButtonRole && $0.label == words }) else { fail("Nothing asks '\(words)'") }

        button.act(kAXPressAction)
    }

    // What's far away isn't there until it comes near
    func scroll(to words: String, up: Bool = false) {
        wait("There is no '\(words)' anywhere") {
            if let what = find(words, [kAXButtonRole]) {
                reveal(what)
                return true
            }

            turn(at: CGPoint(x: window.frame.midX, y: window.frame.midY), by: up ? 400 : -400)
            return false
        }
    }

    // The hour is the first part of the field, and is chosen when it's clicked there. It has AM and PM on some Macs, and
    // was 18:30 before
    func setHour(in field: String) {
        let place = see(field, ["AXDateTimeArea"]).frame
        let hasHalves = DateFormatter.dateFormat(fromTemplate: "j", options: 0, locale: .current)?.contains("a") == true

        click(CGPoint(x: place.minX + 10, y: place.midY))
        type(hasHalves ? "7" : "19")
    }

    func drag(_ slider: Element) {
        for _ in 0..<5 { slider.act(kAXIncrementAction) }
    }

    func choose(_ option: String, in menu: String) {
        see(menu, [kAXPopUpButtonRole]).act(kAXPressAction)
        see(option, [kAXMenuItemRole]).act(kAXPressAction)
    }

    func write(_ text: String, in field: String) {
        click(see(field, [kAXTextFieldRole]))
        usleep(200_000)
        type(text)
    }

    func shoot(_ name: String) {
        usleep(600_000)

        let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] ?? []
        let ours = list.filter { $0[kCGWindowOwnerPID as String] as? pid_t == pid && $0[kCGWindowLayer as String] as? Int == 0 }

        guard let id = ours.last?[kCGWindowNumber as String] as? Int else { return }

        let camera = Process()

        camera.executableURL = URL(filePath: "/usr/sbin/screencapture")
        camera.arguments = ["-x", "-o", "-l\(id)", "\(out)/\(name).png"]
        try? camera.run()
        camera.waitUntilExit()
    }
}
