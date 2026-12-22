// Files, sockets, fetching and small pictures.
import AppKit

/// Tests set AFTERGLOW_HOME: another folder, a made-up song, and no Spotify.
let environment = ProcessInfo.processInfo.environment
let isTest = environment["AFTERGLOW_HOME"] != nil
let cacheFolder = environment["AFTERGLOW_HOME"] ?? FileManager.default.homeDirectoryForCurrentUser.path + "/.cache/afterglow"

/// Titles come from strangers. Nothing that could steer a terminal gets through.
func clean(_ text: String) -> String {
    var out = String.UnicodeScalarView()
    for c in text.unicodeScalars {
        switch c.properties.generalCategory {
        case .control, .format, .surrogate, .privateUse, .unassigned, .lineSeparator, .paragraphSeparator:
            if c == "\t" || c == "\n" { out.append(" ") }
        default: out.append(c)
        }
    }
    return String(String(out).prefix(200))
}

func save(_ data: Data, to path: String) {
    try? data.write(to: URL(fileURLWithPath: path), options: .atomic)
}

/// Keeps a folder of saved files from growing for ever.
func prune(_ folder: String, keep: Int) {
    let url = URL(fileURLWithPath: folder)
    let key = URLResourceKey.contentModificationDateKey
    guard let all = try? FileManager.default.contentsOfDirectory(at: url, includingPropertiesForKeys: [key]), all.count > keep else { return }
    func date(_ f: URL) -> Date { (try? f.resourceValues(forKeys: [key]).contentModificationDate) ?? .distantPast }
    for f in all.sorted(by: { date($0) > date($1) }).dropFirst(keep) { try? FileManager.default.removeItem(at: f) }
}

/// Fetches from the servers named and from nowhere else. Calls back on the main queue.
func fetch(_ url: URL, from hosts: [String], _ done: @escaping (Data?, Int) -> Void) {
    guard url.scheme == "https", let host = url.host, hosts.contains(where: { host == $0 || host.hasSuffix("." + $0) }) else { return done(nil, 0) }
    var request = URLRequest(url: url, timeoutInterval: 12)
    request.setValue("afterglow (terminal music player)", forHTTPHeaderField: "User-Agent")
    URLSession.shared.dataTask(with: request) { data, response, _ in
        DispatchQueue.main.async { done(data, (response as? HTTPURLResponse)?.statusCode ?? 0) }
    }.resume()
}

// ---- sockets
func withSocketAddress(_ path: String, _ body: (UnsafePointer<sockaddr>, socklen_t) -> Int32) -> Int32 {
    var address = sockaddr_un()
    address.sun_family = sa_family_t(AF_UNIX)
    withUnsafeMutableBytes(of: &address.sun_path) { $0.copyBytes(from: path.utf8.prefix(103)) }
    return withUnsafePointer(to: &address) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { body($0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
    }
}

func connectSocket(_ path: String) -> Int32 {
    let fd = socket(AF_UNIX, SOCK_STREAM, 0)
    if withSocketAddress(path, { connect(fd, $0, $1) }) == 0 { return fd }
    close(fd)
    return -1
}

// ---- pictures
func decodeImage(_ data: Data) -> CGImage? {
    CGImageSourceCreateWithData(data as CFData, nil).flatMap { CGImageSourceCreateImageAtIndex($0, 0, nil) }
}

/// A square copy as RGBA bytes.
func pixels(of image: CGImage, size: Int) -> [UInt8] {
    var out = [UInt8](repeating: 0, count: size * size * 4)
    out.withUnsafeMutableBytes { buffer in
        let context = CGContext(
            data: buffer.baseAddress, width: size, height: size, bitsPerComponent: 8, bytesPerRow: size * 4,
            space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        context.interpolationQuality = .high
        context.draw(image, in: CGRect(x: 0, y: 0, width: size, height: size))
    }
    return out
}
