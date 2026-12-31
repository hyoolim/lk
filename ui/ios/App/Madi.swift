import SwiftUI

// One word of ui/languages/app.madi, with its settings and what's in it
struct Part: Decodable {
    let word: String
    var id, title, label, note, words, kind, box, does, press, open, remove, close, icon, confirm, day: String?
    var done, selected: Bool?
    var max: Double?
    var min, zone: Int?
    var options, marked: [String]?
    var parts: [Part]?
    var entry: Entry?

    // What's in a box is text, and what a chart shows is a number
    var value: String? { entry?.text }
    var amount: Double? { entry.flatMap { Double($0.text) } }

    struct Entry: Decodable {
        let text: String

        init(from decoder: Decoder) throws {
            let one = try decoder.singleValueContainer()

            text = try (try? one.decode(String.self)) ?? String(one.decode(Double.self))
        }
    }

    enum CodingKeys: String, CodingKey {
        case word = "is", entry = "value"
        case id, title, label, note, words, kind, box, does, press, open, remove, close, icon, confirm, day, done, selected,
             max, min, zone, options, marked, parts
    }

    // The same part in the next screen, so that iOS moves things instead of making them again
    func key(_ at: Int) -> String {
        "\(word) \(id ?? box ?? title ?? does ?? String(at))"
    }

    func all(_ word: String) -> [Part] {
        (parts ?? []).filter { $0.word == word }
    }
}

// Runs Madi on a thread of its own, since the main one of a phone has too little stack for deep calls
final class Runner: Thread {
    private let work = DispatchSemaphore(value: 0), answered = DispatchSemaphore(value: 0)
    private let root: String, folder: String
    private var command = "", answer = ""

    init(root: String, folder: String) {
        self.root = root
        self.folder = folder
        super.init()
        stackSize = 16 << 20
        qualityOfService = .userInteractive
        start()
    }

    override func main() {
        ui_start(root, folder)

        while true {
            work.wait()
            answer = String(cString: ui_send(command))
            answered.signal()
        }
    }

    // A step takes a few milliseconds, so waiting for it is simpler than showing something that's behind
    func send(_ text: String) -> String {
        command = text
        work.signal()
        answered.wait()
        return answer
    }
}

@MainActor @Observable
final class Madi {
    // The screens that are open, from the first one on. Each is in the one that it was opened from
    private(set) var screens: [Part] = []

    // A screen or a sheet still shows what was in it while it moves away
    private(set) var latest: [Part] = []
    private(set) var latestSheet: Part?
    var problem: String?

    let recording: URL
    private let runner: Runner, name: String, code: String

    init() {
        let root = Bundle.main.resourceURL!.appending(path: "madi")
        let folder = URL.applicationSupportDirectory

        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        name = Bundle.main.object(forInfoDictionaryKey: "MadiApp") as! String
        code = (try? String(contentsOf: root.appending(path: "ui/\(name)"), encoding: .utf8)) ?? ""
        recording = folder.appending(path: "saved.gibo")
        runner = Runner(root: root.path(percentEncoded: false), folder: folder.path(percentEncoded: false))

        let opened = openSaved() || open(recording)

        problem = nil

        if !opened {
            startOver()
        }
    }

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

    // Does everything in a recording again, from this phone or from anywhere else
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
              let start = text.range(of: "\nstart ") else { return false }

        return send("open \n\(beginning)\(text[start.lowerBound...].dropFirst())")
    }

    func startOver() {
        _ = send("open \n\(beginning)start \(now)\n")
    }

    // The part of a recording that comes before what was done
    private var beginning: String {
        let lines = code.split(separator: "\n", omittingEmptySubsequences: false).map { "    \($0)\n" }.joined()

        return "gibo 11\nprogram \(name)\nseed 1\ncode\n\(lines)"
    }

    private func send(_ command: String) -> Bool {
        let lines = runner.send(command).split(separator: "\n")
        let stopped = lines.first { $0.hasPrefix("stopped\t") }?.dropFirst(8)

        if let last = lines.last(where: { $0.hasPrefix("screen\t") }) {
            do {
                let first = try JSONDecoder().decode(Part.self, from: Data(last.dropFirst(7).utf8))

                screens = Array(sequence(first: first) { $0.all("screen").first })
                latest = screens + latest.dropFirst(screens.count)
                latestSheet = sheet ?? latestSheet
            } catch {
                problem = "\(error)"
            }
        }

        if let stopped {
            let text = stopped.hasPrefix("Refused: ") ? stopped.dropFirst(9) : stopped

            problem = text.prefix(1).uppercased() + text.dropFirst()
        }

        if command.hasPrefix("open") { told = "" }

        tellDay()

        return stopped == nil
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
}
