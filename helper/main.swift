// The helper: a small app without a window that knows what Spotify plays and tells the
// player in the terminal. It is an app of its own because macOS lets only an app that says
// why control Spotify and listen to it. It leaves when no player is open.
//
// They talk over the socket ~/.cache/afterglow/socket, in lines of fields with tabs between.
//
//   To the player                                    From the player
//   song    id title artist album seconds state      sound on|off
//   time    position unix-time                       lyrics on|off
//   mode    volume shuffle repeat                    play, next, back, shuffle, repeat
//   cover   path color second-color                  seek seconds
//   lyrics  path, "none" or nothing yet              volume 0-100
//   sound   32 bands as hex, 60 times a second       quit
//   blocked 1: macOS does not allow controlling Spotify
//   deaf    1: ... or hearing it
import AppKit

final class Client {
    let fd: Int32
    var source: DispatchSourceRead?
    var input = Data()
    var wantsSound = false
    var wantsLyrics = false
    init(_ fd: Int32) { self.fd = fd }
}

final class Hub {
    static let shared = Hub()
    private var clients: [Client] = []
    private var listener: DispatchSourceRead?
    private var goodbye: DispatchWorkItem?
    let spotify = Spotify()
    let sound = Sound()

    func start() {
        for folder in ["", "/covers", "/lyrics"] {
            try? FileManager.default.createDirectory(atPath: cacheFolder + folder, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        }
        let path = cacheFolder + "/socket"
        let other = connectSocket(path)
        if other >= 0 { exit(0) }  // one is already running
        unlink(path)
        umask(0o077)  // the socket is for this user only
        let fd = socket(AF_UNIX, SOCK_STREAM, 0)
        guard withSocketAddress(path, { bind(fd, $0, $1) }) == 0, listen(fd, 8) == 0 else {
            NSLog("cannot listen at \(path)")
            exit(1)
        }
        let source = DispatchSource.makeReadSource(fileDescriptor: fd, queue: .main)
        source.setEventHandler { [weak self] in
            let client = accept(fd, nil, nil)
            if client >= 0 { self?.welcome(client) }
        }
        source.resume()
        listener = source
        spotify.start()
        waitForSomebody()
    }

    private func welcome(_ fd: Int32) {
        goodbye?.cancel()
        var on: Int32 = 1
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, socklen_t(MemoryLayout<Int32>.size))
        _ = fcntl(fd, F_SETFL, O_NONBLOCK)
        let client = Client(fd)
        clients.append(client)
        let source = DispatchSource.makeReadSource(fileDescriptor: fd, queue: .main)
        source.setEventHandler { [weak self, weak client] in
            if let client { self?.read(client) }
        }
        source.setCancelHandler { close(fd) }
        source.resume()
        client.source = source
        spotify.lines().forEach { send($0, to: client) }
    }

    private func read(_ client: Client) {
        var buffer = [UInt8](repeating: 0, count: 4096)
        let n = Darwin.read(client.fd, &buffer, buffer.count)
        if n < 0 && (errno == EAGAIN || errno == EINTR) { return }
        guard n > 0, client.input.count < 65536 else { return drop(client) }
        client.input.append(contentsOf: buffer[0..<n])
        while let end = client.input.firstIndex(of: 10) {
            let line = String(decoding: client.input[client.input.startIndex..<end], as: UTF8.self)
            client.input = Data(client.input[(end + 1)...])
            obey(line, from: client)
        }
    }

    private func drop(_ client: Client) {
        guard let i = clients.firstIndex(where: { $0 === client }) else { return }
        clients.remove(at: i)
        client.source?.cancel()
        client.source = nil
        update()
        waitForSomebody()
    }

    private func waitForSomebody() {
        guard clients.isEmpty else { return }
        let work = DispatchWorkItem { exit(0) }
        goodbye?.cancel()
        goodbye = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 60, execute: work)
    }

    private func send(_ line: String, to client: Client) {
        let data = Array((line + "\n").utf8)
        if write(client.fd, data, data.count) != data.count {
            DispatchQueue.main.async { self.drop(client) }  // it has stopped reading
        }
    }

    func tell(_ lines: String...) {
        for client in clients { lines.forEach { send($0, to: client) } }
    }

    func tellListeners(_ line: String) {
        for client in clients where client.wantsSound { send(line, to: client) }
    }

    private func obey(_ line: String, from client: Client) {
        let parts = line.split(separator: " ", maxSplits: 1).map(String.init)
        let argument = parts.count > 1 ? parts[1] : ""
        switch parts.first ?? "" {
        case "sound":
            client.wantsSound = argument == "on"
            update()
        case "lyrics":
            client.wantsLyrics = argument == "on"
            update()
        case "play": spotify.command("playpause")
        case "next": spotify.command("next track")
        case "back": spotify.command("previous track")
        case "shuffle": spotify.command("set shuffling to not shuffling")
        case "repeat": spotify.command("set repeating to not repeating")
        case "seek": if let s = Double(argument), (0..<86400).contains(s) { spotify.seek(to: s) }
        case "volume": if let v = Int(argument) { spotify.setVolume(min(max(v, 0), 100)) }
        case "quit": exit(0)
        default: break
        }
    }

    /// Does only the work that somebody is watching.
    func update() {
        let anybody = clients.contains { $0.wantsSound }
        sound.run(anybody && spotify.isPlaying)
        spotify.isWatched = anybody
        if clients.contains(where: { $0.wantsLyrics }) { spotify.findLyrics() }
    }
}

signal(SIGPIPE, SIG_IGN)
setvbuf(stdout, nil, _IOLBF, 0)
let app = NSApplication.shared
app.setActivationPolicy(.prohibited)
Hub.shared.start()
app.run()
