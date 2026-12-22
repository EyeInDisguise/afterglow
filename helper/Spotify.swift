// What Spotify plays, and the buttons. Spotify announces every change to the whole Mac, so
// nothing has to keep asking. The rest goes through AppleScript.
import AppKit

final class Spotify {
    private(set) var isPlaying = false
    private var id = "", title = "", artist = "", album = "", length = 0.0, isStopped = true
    private var position = 0.0, positionDate = Date()
    private var volume = -1, shuffles = false, repeats = false, isBlocked = false
    private var cover = Cover()
    private var lyrics = "", lyricsAskedFor = ""
    private let scripts = DispatchQueue(label: "scripts")
    private var timer: Timer?

    /// While a player is open, look every few seconds: the volume changes without a word.
    var isWatched = false {
        didSet {
            guard isWatched != oldValue else { return }
            timer?.invalidate()
            timer = isWatched ? Timer.scheduledTimer(withTimeInterval: 4, repeats: true) { [weak self] _ in self?.look() } : nil
            if isWatched { look() }
        }
    }

    private var isRunning: Bool { !NSRunningApplication.runningApplications(withBundleIdentifier: "com.spotify.client").isEmpty }
    private var now: Double { min(position + (isPlaying ? Date().timeIntervalSince(positionDate) : 0), max(length, 0)) }

    func start() {
        if isTest { return pretend() }
        DistributedNotificationCenter.default().addObserver(forName: .init("com.spotify.client.PlaybackStateChanged"), object: nil, queue: .main) { [weak self] note in
            self?.heard(note.userInfo ?? [:])
        }
        look()
    }

    // ---- what the player gets to know
    func lines() -> [String] {
        [songLine, timeLine, modeLine, coverLine, "lyrics\t\(lyrics)", "blocked\t\(isBlocked ? 1 : 0)"]
    }
    private var songLine: String { "song\t\(id)\t\(title)\t\(artist)\t\(album)\t\(length)\t\(isStopped ? "stopped" : isPlaying ? "playing" : "paused")" }
    private var timeLine: String { String(format: "time\t%.3f\t%.3f", now, Date().timeIntervalSince1970) }
    private var modeLine: String { "mode\t\(volume)\t\(shuffles ? 1 : 0)\t\(repeats ? 1 : 0)" }
    private var coverLine: String { "cover\t\(cover.path)\t\(cover.color)\t\(cover.second)" }

    // ---- what Spotify says
    private struct State {
        var id = "", title = "", artist = "", album = "", milliseconds = 0.0, position = 0.0, player = "stopped"
    }

    private func heard(_ info: [AnyHashable: Any]) {
        func text(_ key: String) -> String { info[key] as? String ?? "" }
        func number(_ key: String) -> Double { (info[key] as? NSNumber)?.doubleValue ?? 0 }
        let player = text("Player State").isEmpty ? "stopped" : text("Player State").lowercased()
        change(to: State(id: text("Track ID"), title: text("Name"), artist: text("Artist"), album: text("Album"), milliseconds: number("Duration"), position: number("Playback Position"), player: player))
        look()
    }

    private func change(to new: State) {
        let isOther = clean(new.id) != id, wasPlaying = isPlaying, jumped = abs(new.position - now) > 0.35
        isStopped = new.player == "stopped"
        isPlaying = new.player == "playing"
        if !isStopped {
            (id, title, artist, album, length) = (clean(new.id), clean(new.title), clean(new.artist), clean(new.album), new.milliseconds / 1000)
        }
        if isOther || jumped || wasPlaying != isPlaying { (position, positionDate) = (new.position, Date()) }
        if isOther { (lyrics, lyricsAskedFor, cover) = ("", "", Cover()) }
        if isOther || wasPlaying != isPlaying || isStopped {
            for line in lines() { Hub.shared.tell(line) }
            Hub.shared.update()
        } else if jumped {
            Hub.shared.tell(timeLine)
        }
    }

    private static let question = """
        with timeout of 3 seconds
            tell application id "com.spotify.client"
                set s to player state as text
                if s is "stopped" then return {s}
                set t to current track
                return {s, id of t, name of t, artist of t, album of t, duration of t, player position, artwork url of t, sound volume, shuffling, repeating}
            end tell
        end timeout
        """

    /// Asks Spotify itself: at the start, for the cover, and for volume and shuffle.
    private func look() {
        guard !isTest, isRunning else { return }
        run(Self.question) { [weak self] answer in
            guard let self, let answer else { return }
            guard answer.numberOfItems > 10 else { return change(to: State()) }
            func text(_ i: Int) -> String { answer.atIndex(i)?.stringValue ?? "" }
            func number(_ i: Int) -> Double { answer.atIndex(i)?.doubleValue ?? 0 }
            func yes(_ i: Int) -> Bool { answer.atIndex(i)?.booleanValue ?? false }
            change(to: State(id: text(2), title: text(3), artist: text(4), album: text(5), milliseconds: number(6), position: number(7), player: text(1)))
            let mode = (Int(number(9)), yes(10), yes(11))
            if mode != (volume, shuffles, repeats) {
                (volume, shuffles, repeats) = mode
                Hub.shared.tell(modeLine)
            }
            if let url = URL(string: text(8)) { findCover(url) }
        }
    }

    private func run(_ script: String, _ done: @escaping (NSAppleEventDescriptor?) -> Void = { _ in }) {
        scripts.async {
            var error: NSDictionary?
            let result = NSAppleScript(source: script)?.executeAndReturnError(&error)
            let notAllowed = error?[NSAppleScript.errorNumber] as? Int == -1743
            DispatchQueue.main.async {
                if self.isBlocked != notAllowed {
                    self.isBlocked = notAllowed
                    Hub.shared.tell("blocked\t\(notAllowed ? 1 : 0)")
                }
                done(error == nil ? result : nil)
            }
        }
    }

    // ---- the buttons
    func command(_ what: String) {
        if isTest { return print("spotify: \(what)") }
        guard isRunning else { return }
        run("with timeout of 3 seconds\ntell application id \"com.spotify.client\" to \(what)\nend timeout") { [weak self] _ in self?.look() }
    }

    func seek(to seconds: Double) {
        (position, positionDate) = (seconds, Date())
        Hub.shared.tell(timeLine)
        command(String(format: "set player position to %.2f", seconds))
    }

    func setVolume(_ v: Int) {
        volume = v
        Hub.shared.tell(modeLine)
        command("set sound volume to \(v)")
    }

    // ---- cover and lyrics
    private func findCover(_ url: URL) {
        let song = id
        Cover.find(url, current: cover.path) { [weak self] found in
            guard let self, song == id else { return }
            cover = found
            Hub.shared.tell(coverLine)
        }
    }

    func findLyrics() {
        guard !isTest, id.hasPrefix("spotify:track:"), lyricsAskedFor != id, length > 0 else { return }
        lyricsAskedFor = id
        let song = id
        LyricsFinder.find(id: id, title: title, artist: artist, album: album, seconds: length) { [weak self] result in
            guard let self, song == id else { return }
            switch result {
            case .found(let path): lyrics = path
            case .none: lyrics = "none"
            case .offline: (lyrics, lyricsAskedFor) = ("none", "")  // ask again next time
            }
            Hub.shared.tell("lyrics\t\(lyrics)")
        }
    }

    /// For tests, AFTERGLOW_HOME/song has a line each for id, title, artist, album,
    /// milliseconds, position, state, cover file and lyrics file.
    private func pretend() {
        guard let text = try? String(contentsOfFile: cacheFolder + "/song", encoding: .utf8) else { return }
        let line = text.components(separatedBy: "\n")
        guard line.count > 8 else { return }
        (volume, shuffles) = (70, true)
        change(to: State(id: line[0], title: line[1], artist: line[2], album: line[3], milliseconds: Double(line[4]) ?? 0, position: Double(line[5]) ?? 0, player: line[6]))
        if let data = FileManager.default.contents(atPath: line[7]), let image = decodeImage(data) { cover = Cover.keep(image, at: cacheFolder + "/covers/test") }
        lyrics = line[8]
    }
}
