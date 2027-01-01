import SwiftUI
import UniformTypeIdentifiers

// Shows a Madi app in a window, with the controls of the Mac. madi run starts it, with the path of the program, the
// folder with the logo, and how to run the app
@main
enum Main {
    @MainActor static var madi: Madi!
    @MainActor static var name = ""

    @MainActor static func main() {
        let words = CommandLine.arguments

        guard words.count > 3 else { stop("This shows apps for madi run, as in madi run meals.madi") }

        // A write to a Madi that's gone is an error, and not the end of this one
        signal(SIGPIPE, SIG_IGN)

        let program = URL(filePath: words[1]), folder = folder(for: program)
        let file = program.deletingPathExtension().lastPathComponent

        name = file.prefix(1).uppercased() + file.dropFirst()

        // Before the copy, which would replace the program of a window that's open. The copy takes the lock again
        lock(folder)
        takeName(in: folder)

        let runner = Runner(command: Array(words.dropFirst(3)), folder: folder)
        madi = Madi(runner.about(), runner: runner, recording: folder.appending(path: "saved.gibo"))

        guard !madi.screens.isEmpty else { stop("\(madi.program.name): \(madi.problem ?? "There is no screen")") }

        if let why = madi.onlyOlder {
            tell("What was done the last time doesn't work with \(madi.program.name) as it is now, so this is the older one. File > Start Over takes the new one. \(why)")
        }

        // The menu of the app has this name. Without it, it's the one of this program
        if let info = CFBundleGetInfoDictionary(CFBundleGetMainBundle()) {
            unsafeBitCast(info, to: NSMutableDictionary.self)["CFBundleName"] = name
        }

        ProcessInfo.processInfo.processName = name

        // The arguments aren't files to open. SwiftUI shows no window of its own if it starts with those
        UserDefaults.standard.register(defaults: ["NSTreatUnknownArgumentsAsOpen": false])

        // Before SwiftUI starts, since a program that isn't an app gets no window
        NSApplication.shared.setActivationPolicy(.regular)
        MacApp.main()
    }

    // The Dock shows the name of the file that runs, so this goes on in a copy of itself with the name of the app. It's
    // in the folder of the app, and still the same process
    @MainActor private static func takeName(in folder: URL) {
        guard let path = Bundle.main.executablePath, URL(filePath: path).lastPathComponent != name else { return }

        let copy = folder.appending(path: name).path(percentEncoded: false)

        try? FileManager.default.removeItem(atPath: copy)

        guard (try? FileManager.default.copyItem(atPath: path, toPath: copy)) != nil else { return }

        // If this doesn't work, it only has the wrong name
        let words = ([copy] + CommandLine.arguments.dropFirst()).map { strdup($0) } + [nil]

        execv(copy, words)
    }

    // Two windows would write over the recording of each other. The lock goes away with this process
    private static func lock(_ folder: URL) {
        let file = open(folder.appending(path: "lock").path(percentEncoded: false), O_CREAT | O_RDWR | O_CLOEXEC, 0o600)

        if file >= 0, flock(file, LOCK_EX | LOCK_NB) != 0 { stop("This app is open in another window already") }
    }

    // The logo with the corners and the space around it that icons on a Mac have
    @MainActor static func icon() -> NSImage? {
        guard let logo = NSImage(contentsOf: URL(filePath: CommandLine.arguments[2]).appending(path: "logo/app-icon.svg")) else { return nil }

        return NSImage(size: NSSize(width: 512, height: 512), flipped: false) { _ in
            let place = NSRect(x: 50, y: 50, width: 412, height: 412)

            NSBezierPath(roundedRect: place, xRadius: 92, yRadius: 92).addClip()
            logo.draw(in: place)
            return true
        }
    }
}

// What a program that isn't in an app of its own has to do by itself
final class Delegate: NSObject, NSApplicationDelegate {
    private var looking: Timer?

    func applicationWillFinishLaunching(_ notification: Notification) {
        NSWindow.allowsAutomaticWindowTabbing = false
        NSApp.applicationIconImage = Main.icon()
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.activate(ignoringOtherApps: true)
        NSApp.windows.first { $0.canBecomeMain }?.orderFrontRegardless()

        // Looking only asks whether the files of the program are newer, which is quick
        looking = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { _ in
            MainActor.assumeIsolated { if let words = Main.madi.look() { tell(words) } }
        }
    }

    func applicationDidBecomeActive(_ notification: Notification) { Main.madi.tellDay() }

    func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { true }
}

// The name is also what macOS remembers the size and place of the window by
struct MacApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @State private var isStartingOver = false

    var body: some Scene {
        Window(Main.name, id: Main.name) {
            AppView().environment(Main.madi)
                .frame(minWidth: 480, idealWidth: 1000, maxWidth: .infinity, minHeight: 360, idealHeight: 700, maxHeight: .infinity)
                .onReceive(NotificationCenter.default.publisher(for: .NSCalendarDayChanged).receive(on: RunLoop.main)) { _ in Main.madi.tellDay() }
                .alert("Start over?", isPresented: $isStartingOver) {
                    Button("Start Over", role: .destructive) { Main.madi.startOver() }
                    Button("Cancel", role: .cancel) {}
                } message: {
                    Text("This forgets everything that was done in \(Main.name).")
                }
        }
        .defaultSize(width: 1000, height: 700)
        .defaultLaunchBehavior(.presented)
        .commands { MenusView(madi: Main.madi, isStartingOver: $isStartingOver) }
    }
}

struct MenusView: Commands {
    let madi: Madi
    @Binding var isStartingOver: Bool

    // What's for most in the screen that's open last, such as adding something
    private var main: Part? {
        madi.screens.reversed().flatMap { $0.all("button") }.first { $0.kind == "main" && ($0.confirm ?? "").isEmpty }
    }

    var body: some Commands {
        SidebarCommands()

        CommandGroup(replacing: .newItem) {
            if let main {
                Button(main.label ?? "") { madi.press(main.does) }.keyboardShortcut("n").disabled(madi.sheet != nil)
                Divider()
            }

            Button("Open Recording…") { openRecording() }.keyboardShortcut("o")
            Button("Save Recording As…") { saveRecording() }.keyboardShortcut("s", modifiers: [.command, .shift])
            Divider()
            Button("Start Over…") { isStartingOver = true }
        }

        if !madi.tabs.isEmpty || madi.screens.count > 1 {
            CommandMenu("Go") {
                ForEach(Array(madi.tabs.prefix(9).enumerated()), id: \.offset) { at, tab in
                    Button(tab.title ?? "") { madi.press(tab.does) }
                        .keyboardShortcut(KeyEquivalent(Character(String(at + 1)))).disabled(madi.sheet != nil)
                }

                Divider()
                Button("Back") { madi.goBack(to: madi.screens.count - 1) }
                    .keyboardShortcut("[").disabled(madi.screens.count < 2 || madi.sheet != nil)
            }
        }
    }

    private func openRecording() {
        let panel = NSOpenPanel()

        panel.allowedContentTypes = [UTType(filenameExtension: "gibo") ?? .data]

        if panel.runModal() == .OK, let file = panel.url { madi.open(file) }
    }

    private func saveRecording() {
        let panel = NSSavePanel()

        panel.nameFieldStringValue = "\(Main.name).gibo"

        guard panel.runModal() == .OK, let file = panel.url else { return }

        do { try Data(contentsOf: madi.recording).write(to: file) } catch { madi.problem = error.localizedDescription }
    }
}
