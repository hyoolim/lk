import SwiftUI

// One word of ui/languages/app.madi, with its settings and what's in it
struct Part: Decodable {
    let word: String
    var id, title, label, note, words, kind, box, does, press, open, remove, close, icon, confirm, day, address, image, more, drag, color, outline, align: String?
    var done, selected: Bool?
    var max, x, y, to_x, to_y, width, height, radius, size, thick, corner, grid: Double?
    var points: [[Double]]?
    var min, zone: Int?
    var options, marked: [String]?
    var parts: [Part]?
    var entry: Entry?
    var toast: Toast?

    // What's in a box is text, and what a chart shows is a number
    var value: String? { entry?.text }
    var amount: Double? { entry.flatMap { Double($0.text) } }

    // A short message about what was just done, which can have a button
    struct Toast: Decodable {
        let words: String
        var label, does: String?
    }

    struct Entry: Decodable {
        let text: String

        init(from decoder: Decoder) throws {
            let one = try decoder.singleValueContainer()

            text = try (try? one.decode(String.self)) ?? String(one.decode(Double.self))
        }
    }

    enum CodingKeys: String, CodingKey {
        case word = "is", entry = "value"
        case id, title, label, note, words, kind, box, does, press, open, remove, close, icon, confirm, day, address, image, more, toast,
             done, selected, max, min, zone, options, marked, parts, drag, color, outline, align, x, y, to_x, to_y, width, height, radius, size, thick, corner,
             grid, points
    }

    // The same part in the next screen, so that the device moves things instead of making them again
    func key(_ at: Int) -> String {
        "\(word) \(id ?? box ?? title ?? does ?? String(at))"
    }

    func all(_ word: String) -> [Part] {
        (parts ?? []).filter { $0.word == word }
    }
}

// What an app is made of, and the sites that it may use
struct Program: Decodable {
    let name, code: String
    let sites: [String]

    // The part of a recording that comes before what was done
    func beginning(seed: String) -> String {
        let lines = code.split(separator: "\n", omittingEmptySubsequences: false).map { "    \($0)\n" }.joined()
        let sites = sites.map { "web \($0)\n" }.joined()

        return "gibo 11\nprogram \(name)\nseed \(seed)\n\(sites)code\n\(lines)"
    }
}

// Whether someone listens to the screen instead of looking at it
@MainActor private var isListening: Bool {
    #if os(macOS)
    NSWorkspace.shared.isVoiceOverEnabled
    #else
    UIAccessibility.isVoiceOverRunning
    #endif
}

@MainActor @Observable
final class Madi {
    // The screens that are open, from the first one on. Each is in the one that it was opened from
    private(set) var screens: [Part] = []

    // A screen or a sheet still shows what was in it while it moves away
    private(set) var latest: [Part] = []
    private(set) var latestSheet: Part?
    var problem: String?
    private(set) var toast: Part.Toast?

    let web: Web
    let recording: URL
    private let runner: Runner
    private(set) var program: Program

    // Counts the recordings that were opened. A reply is only for the one that asked
    private var opened = 0
    private var toastEnds: Task<Void, Never>?

    // Goes on with what was saved, with the program as it is now. If that doesn't work anymore, it's the program from then
    init(_ program: Program, runner: Runner, recording: URL) {
        self.program = program
        self.runner = runner
        self.recording = recording
        web = Web(sites: program.sites)

        if !openSaved() {
            let why = problem

            if open(recording) { onlyOlder = why ?? "" } else { startOver() }
        }

        if !screens.isEmpty { problem = nil }
    }

    // Why it goes on with the program from back then
    private(set) var onlyOlder: String?

    var tabs: [Part] {
        screens.first?.all("tab") ?? []
    }

    var sheet: Part? {
        screens.flatMap { $0.all("sheet") }.last
    }

    // If the program shows today, it has to hear when that's another day, or a phone somewhere else
    private var told = ""

    func tellDay() {
        let zone = TimeZone.current.secondsFromGMT(), day = Day.text(of: .now), name = "\(day) \(zone)"

        guard let first = screens.first, let was = first.day, name != told, was != day || first.zone != zone else { return }

        told = name
        enter("zone", String(zone))
    }

    // Goes back until only that many screens are open
    func goBack(to count: Int) {
        while screens.count > max(count, 1) {
            let before = screens.count

            press(screens.last?.close)

            if screens.count >= before { return }
        }
    }

    private var now: String {
        String(format: "%.3f", locale: Locale(identifier: "en_US_POSIX"), Date.now.timeIntervalSince1970)
    }

    func press(_ does: String?) {
        if let does {
            withAnimation { _ = send("do \nclick \(now) \(does)\n") }
        }
    }

    func enter(_ box: String?, _ value: String) {
        let line = value.replacing(#/\s/#, with: " ")

        _ = send("do \nenter \(now) \(box ?? "")=\(line)\n")
    }

    // Does everything in a recording again, from this device or from anywhere else
    @discardableResult
    func open(_ file: URL) -> Bool {
        let scoped = file.startAccessingSecurityScopedResource()

        defer { if scoped { file.stopAccessingSecurityScopedResource() } }

        guard let text = try? String(contentsOf: file, encoding: .utf8) else { return false }

        return send("open \n\(text)")
    }

    // What was done before is done again with the program of this app, since that may be a newer one
    private func openSaved() -> Bool {
        guard let text = try? String(contentsOf: recording, encoding: .utf8),
              let start = text.range(of: "\nstart "), let seed = text.firstMatch(of: #/\nseed (\d+)\n/#)?.1 else { return false }

        return send("open \n\(program.beginning(seed: String(seed)))\(text[start.lowerBound...].dropFirst())")
    }

    func startOver() {
        _ = send("open \n\(program.beginning(seed: String(Int.random(in: 1...999_999_999))))start \(now)\n")
        onlyOlder = nil
    }

    private func send(_ command: String) -> Bool {
        take(runner.send(command), isOpening: command.hasPrefix("open"), isStep: command.hasPrefix("do"))
    }

    #if os(macOS)
    // Goes on with the code in the file if that changed. Says what came of it, or gives nil if it's the same
    func look() -> String? {
        let answer = runner.look()

        guard let line = answer.split(separator: "\n").first(where: { $0.hasPrefix("app\t") }),
              let changed = try? JSONDecoder().decode(Program.self, from: Data(line.dropFirst(4).utf8)) else { return nil }

        let before = problem

        program = changed

        let isFine = take(answer, isOpening: false, isStep: false), why = problem ?? ""

        problem = before

        if isFine { onlyOlder = nil }

        return isFine ? "Going on with the changed \(program.name)"
            : "Going on with the old code, since the changed one does not work: \(why)"
    }
    #endif

    // Shows what Madi printed, and gives whether it did what it should
    private func take(_ answer: String, isOpening: Bool, isStep: Bool) -> Bool {
        let lines = answer.split(separator: "\n")
        let stopped = lines.first { $0.hasPrefix("stopped\t") }?.dropFirst(8)

        if let last = lines.last(where: { $0.hasPrefix("screen\t") }) {
            do {
                let first = try JSONDecoder().decode(Part.self, from: Data(last.dropFirst(7).utf8))

                screens = Array(sequence(first: first) { $0.all("screen").first })
                latest = screens + latest.dropFirst(screens.count)
                latestSheet = sheet ?? latestSheet

                if let toast = first.toast, stopped == nil, isStep { show(toast) }
            } catch {
                problem = "\(error)"
            }
        }

        if let stopped {
            let text = stopped.hasPrefix("Refused: ") ? stopped.dropFirst(9) : stopped

            problem = text.prefix(1).uppercased() + text.dropFirst()
        }

        if isOpening {
            told = ""

            if stopped == nil {
                opened += 1
                toast = nil
            }
        }

        // Only now is a request in the recording
        if stopped == nil {
            for line in lines where line.hasPrefix("fetch\t") { carry(String(line)) }
        }

        tellDay()

        return stopped == nil
    }

    private func carry(_ line: String) {
        let asked = opened

        Task {
            let reply = await web.answer(line)

            if asked == opened { _ = send("do \nreply \(now) \(reply)") }
        }
    }

    // It goes away by itself. Listening to it takes longer than reading it
    private func show(_ next: Part.Toast) {
        withAnimation { toast = next }

        // A simulator on a slow Mac takes longer than five seconds to find it, so a test can ask for more
        let asked = ProcessInfo.processInfo.environment["MADI_TOAST"].flatMap(Double.init)
        let seconds = asked ?? (isListening ? 15 : 5)

        AccessibilityNotification.Announcement(next.words).post()
        toastEnds?.cancel()
        toastEnds = Task {
            try? await Task.sleep(for: .seconds(seconds))

            if !Task.isCancelled { withAnimation { toast = nil } }
        }
    }

    func pressToast() {
        let does = toast?.does

        toastEnds?.cancel()
        withAnimation { toast = nil }
        press(does)
    }
}

// Dates are text like 2026-12-31 for the program, and here they're at noon, so no clock change gets in the way
enum Day {
    static let calendar = Calendar(identifier: .gregorian)

    static func parts(of text: String) -> DateComponents {
        let numbers = text.split(separator: "-").compactMap { Int($0) }

        guard numbers.count == 3 else { return parts(of: self.text(of: .now)) }

        return DateComponents(calendar: calendar, year: numbers[0], month: numbers[1], day: numbers[2], hour: 12)
    }

    static func text(of parts: DateComponents) -> String {
        String(format: "%04d-%02d-%02d", parts.year ?? 0, parts.month ?? 0, parts.day ?? 0)
    }

    static func text(of date: Date) -> String {
        text(of: calendar.dateComponents([.year, .month, .day], from: date))
    }

    static func date(of text: String) -> Date {
        calendar.date(from: parts(of: text)) ?? .now
    }

    // Times are text like 18:30, and only the clock of the date matters
    static func time(of text: String) -> Date {
        let numbers = text.split(separator: ":").compactMap { Int($0) }

        return calendar.date(bySettingHour: numbers.first ?? 12, minute: numbers.last ?? 0, second: 0, of: .now) ?? .now
    }

    static func clock(of date: Date) -> String {
        let parts = calendar.dateComponents([.hour, .minute], from: date)

        return String(format: "%02d:%02d", parts.hour ?? 0, parts.minute ?? 0)
    }
}
