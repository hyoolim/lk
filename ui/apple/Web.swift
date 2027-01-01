import Foundation
import ImageIO

// Carries the web requests of the program, and gets its pictures. Madi has checked what the program may ask for, and
// here each address is checked once more, also when a server says to look elsewhere
final class Web: NSObject, URLSessionTaskDelegate, @unchecked Sendable {
    let sites: [String]

    init(sites: [String]) { self.sites = sites }

    // A test has a server of its own. What's in the recording is still the real address. On a Mac, whoever starts the
    // app can say so too
    #if DEBUG || os(macOS)
    private let instead = ProcessInfo.processInfo.environment["MADI_WEB"]
    #else
    private let instead: String? = nil
    #endif

    private static func site(of url: URL) -> String {
        "\(url.scheme ?? "")://\(url.host() ?? "")\(url.port.map { ":\($0)" } ?? "")"
    }

    private func isFine(_ url: URL) -> Bool {
        sites.contains(Self.site(of: url)) || Self.site(of: url) == instead
    }

    private func request(for address: String) throws(Problem) -> URLRequest {
        guard let url = URL(string: address), sites.contains(Self.site(of: url)) else {
            throw Problem(text: "This app may not reach \(address)")
        }

        let site = Self.site(of: url), target = instead.flatMap { URL(string: $0 + address.dropFirst(site.count)) } ?? url
        return URLRequest(url: target, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
    }

    private struct Problem: Error { let text: String }

    // Without cookies, since those aren't in a recording
    private let session = URLSession(configuration: .ephemeral)

    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest: URLRequest) async -> URLRequest? {
        newRequest.url.map(isFine) == true ? newRequest : nil
    }

    // Takes a line that Madi printed: fetch, a number, the method, the address, and the headers and body. Gives what
    // comes after reply and the time
    func answer(_ line: String) async -> String {
        let parts = line.components(separatedBy: "\t"), number = parts[1]

        do {
            var ask = try request(for: String(decoding: Self.bytes(of: parts[3]), as: UTF8.self))
            let block = Self.bytes(of: parts.count > 4 ? parts[4] : ""), lines = Self.lines(of: block)

            ask.httpMethod = parts[2]

            // Headers up to the first empty line, and then the body
            let headers = lines.prefix { !$0.isEmpty }

            for header in headers {
                let pair = header.split(separator: ": ", maxSplits: 1, omittingEmptySubsequences: false)

                ask.setValue(pair.count > 1 ? String(pair[1]) : "", forHTTPHeaderField: String(pair[0]))
            }

            if lines.count > headers.count + 1 {
                ask.httpBody = block.dropFirst(headers.reduce(1) { $0 + $1.utf8.count + 1 })
            }

            let (data, response) = try await session.data(for: ask, delegate: self)
            let reply = response as! HTTPURLResponse

            // This is what's left of a redirect that wasn't followed
            if (300..<400).contains(reply.statusCode), let to = reply.value(forHTTPHeaderField: "Location") {
                throw Problem(text: "It redirects to \(to), which this app may not reach")
            }

            let fields = reply.allHeaderFields.map { "\("\($0)".lowercased()): \($1)" }.sorted()
            let text = (fields + [""] + Self.lines(of: data)).map { "    \($0)\n" }.joined()

            // Madi gets it as a text of C, which would end there
            return "\(number) \(reply.statusCode)\n\(text.replacingOccurrences(of: "\0", with: "\u{FFFD}"))"
        } catch let problem as Problem {
            return "\(number) failed \(problem.text)\n"
        } catch {
            return "\(number) failed \(error.localizedDescription.replacingOccurrences(of: "\n", with: " "))\n"
        }
    }

    private let pictures = NSCache<NSString, CGImage>()

    // For a place of that size, since a list of whole photos would fill the memory
    func picture(at address: String, for place: CGSize, scale: CGFloat) async -> CGImage? {
        let key = "\(Int(place.width)) \(Int(place.height)) \(address)" as NSString

        if let there = pictures.object(forKey: key) { return there }

        guard let ask = try? request(for: address), let (data, _) = try? await session.data(for: ask, delegate: self),
              let source = CGImageSourceCreateWithData(data as CFData, nil),
              let about = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
              let width = about[kCGImagePropertyPixelWidth] as? Double, let height = about[kCGImagePropertyPixelHeight] as? Double,
              width > 0, height > 0 else { return nil }

        // It fills the place, and is never made bigger. One that was taken sideways has the two the other way around
        let isTurned = (about[kCGImagePropertyOrientation] as? Int ?? 1) > 4, size = isTurned ? (height, width) : (width, height)
        let by = min(max(place.width * scale / size.0, place.height * scale / size.1), 1)
        let options = [
            kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceShouldCacheImmediately: true, kCGImageSourceThumbnailMaxPixelSize: max(width, height) * by,
        ] as CFDictionary

        guard let picture = CGImageSourceCreateThumbnailAtIndex(source, 0, options) else { return nil }

        pictures.setObject(picture, forKey: key)
        return picture
    }

    // Undoes what an address does with signs that it can't have
    private static func bytes(of text: String) -> Data {
        var rest = Substring(text).utf8, out = Data()

        while let first = rest.popFirst() {
            let code = rest.prefix(2)

            if first == UInt8(ascii: "%"), let byte = UInt8(String(code) ?? "", radix: 16) {
                out.append(byte)
                rest = rest.dropFirst(2)
            } else {
                out.append(first)
            }
        }

        return out
    }

    // For Swift, a return and a new line are one character, so this looks at the bytes
    private static func lines(of data: Data) -> [String] {
        data.split(separator: UInt8(ascii: "\n"), omittingEmptySubsequences: false).map { String(decoding: $0, as: UTF8.self) }
    }
}
