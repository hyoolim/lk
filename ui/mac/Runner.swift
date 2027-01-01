import CryptoKit
import Foundation

// Talks to ui/window.madi, which runs the app in a Madi of its own. The window has nothing of Madi in it
final class Runner {
    private let commands: FileHandle, answers: UnsafeMutablePointer<FILE>, file: URL
    private let process = Process()

    init(command: [String], folder: URL) {
        let to = Pipe(), from = Pipe()

        // It finds madi in the PATH too. What goes wrong in there is in the terminal
        process.executableURL = URL(filePath: "/usr/bin/env")
        process.arguments = command + [folder.path(percentEncoded: false)]
        process.standardInput = to
        process.standardOutput = from
        commands = to.fileHandleForWriting
        answers = fdopen(dup(from.fileHandleForReading.fileDescriptor), "r")
        file = folder.appending(path: "command")

        do { try process.run() } catch { stop("Cannot start Madi: \(error.localizedDescription)") }
    }

    // A step takes a few milliseconds, so waiting for it is simpler than showing something that's behind
    func send(_ text: String) -> String {
        do { try text.write(to: file, atomically: false, encoding: .utf8) } catch { stop("Cannot write to \(file.path)") }

        return ask("send \(file.path(percentEncoded: false))")
    }

    func look() -> String { ask("look") }

    func about() -> Program {
        let line = ask("about").split(separator: "\n").first { $0.hasPrefix("app\t") } ?? ""

        guard let program = try? JSONDecoder().decode(Program.self, from: Data(line.dropFirst(4).utf8)) else { stop("Madi did not say which app this is") }

        return program
    }

    private func ask(_ line: String) -> String {
        do { try commands.write(contentsOf: Data("\(line)\n".utf8)) } catch { end() }

        var answer = "", buffer: UnsafeMutablePointer<CChar>?, size = 0

        defer { free(buffer) }

        while getline(&buffer, &size, answers) > 0, let buffer {
            let line = String(cString: buffer)

            answer += line

            if line == "done\n" || line.hasPrefix("stopped\t") { return answer }
        }

        end()
    }

    // Madi has said why, and everything until then is in the recording
    private func end() -> Never {
        process.waitUntilExit()
        exit(process.terminationStatus == 0 ? 1 : process.terminationStatus)
    }
}

func tell(_ text: String) {
    FileHandle.standardError.write(Data("\(text)\n".utf8))
}

func stop(_ text: String) -> Never {
    tell(text)
    exit(1)
}

// Each app has a folder for its recording, which goes by where its program is
func folder(for program: URL) -> URL {
    let path = program.path(percentEncoded: false), hash = SHA256.hash(data: Data(path.utf8)).prefix(4)
    let name = program.deletingPathExtension().lastPathComponent + "-" + hash.map { String(format: "%02x", $0) }.joined()
    let folder = URL.applicationSupportDirectory.appending(path: "Madi/\(name)")

    do { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) } catch { stop("Cannot make the folder \(folder.path)") }

    return folder
}
