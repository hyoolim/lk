import Foundation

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

// The app that was built, which is in the bundle with what it needs
@MainActor func openMadi() -> Madi {
    let root = Bundle.main.resourceURL!.appending(path: "madi"), folder = URL.applicationSupportDirectory
    let name = Bundle.main.object(forInfoDictionaryKey: "MadiApp") as! String

    try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)

    func read(_ file: String) -> String { (try? String(contentsOf: root.appending(path: "ui/\(file)"), encoding: .utf8)) ?? "" }

    // The sites that the app may use are in a file next to it, if there are any
    let sites = read("\((name as NSString).deletingPathExtension).sites").split(whereSeparator: \.isWhitespace).map(String.init)

    return Madi(
        Program(name: name, code: read(name), sites: sites),
        runner: Runner(root: root.path(percentEncoded: false), folder: folder.path(percentEncoded: false)),
        recording: folder.appending(path: "saved.gibo"))
}
