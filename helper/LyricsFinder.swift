// Lyrics with times from lrclib.net, a free and open collection. It gets the title, artist,
// album and length, once for each song, and only while a player is open.
import Foundation

enum LyricsFinder {
    enum Result { case found(String), none, offline }

    static func find(id: String, title: String, artist: String, album: String, seconds: Double, _ done: @escaping (Result) -> Void) {
        let path = cacheFolder + "/lyrics/" + id.filter { $0.isASCII && ($0.isLetter || $0.isNumber) }
        if let known = saved(path) { return done(known) }
        func keep(_ text: String) {
            save(Data(text.utf8), to: path)
            prune(cacheFolder + "/lyrics", keep: 400)
            done(text.isEmpty ? .none : .found(path))
        }

        ask("get", ["track_name": title, "artist_name": artist, "album_name": album, "duration": String(Int(seconds.rounded()))]) { json, status in
            if let text = (json as? [String: Any]).flatMap(best) { return keep(text) }
            guard status == 200 || status == 404 else { return done(.offline) }
            // Another edition of the same song will do, if it is about as long.
            ask("search", ["track_name": title, "artist_name": artist]) { json, status in
                guard status == 200 else { return done(.offline) }
                var nearest: (difference: Double, text: String)?
                for entry in json as? [[String: Any]] ?? [] {
                    guard let text = best(entry), let length = (entry["duration"] as? NSNumber)?.doubleValue else { continue }
                    let difference = abs(length - seconds)
                    if difference < min(nearest?.difference ?? 4, 4) { nearest = (difference, text) }
                }
                keep(nearest?.text ?? "")
            }
        }
    }

    /// An empty file says that there were none. After a week it is worth another look.
    private static func saved(_ path: String) -> Result? {
        guard let info = try? FileManager.default.attributesOfItem(atPath: path) else { return nil }
        if info[.size] as? Int ?? 0 > 0 { return .found(path) }
        let age = -(info[.modificationDate] as? Date ?? .distantPast).timeIntervalSinceNow
        return age < 7 * 86400 ? Result.none : nil
    }

    /// Word by word if there is such a version, otherwise line by line.
    private static func best(_ entry: [String: Any]) -> String? {
        if entry["hasWordSync"] as? Bool == true, let text = entry["lyricsfile"] as? String, !text.isEmpty { return text }
        guard let text = entry["syncedLyrics"] as? String, !text.isEmpty else { return nil }
        return text
    }

    private static func ask(_ what: String, _ query: [String: String], _ done: @escaping (Any?, Int) -> Void) {
        var url = URLComponents(string: "https://lrclib.net/api/" + what)!
        url.queryItems = query.map { URLQueryItem(name: $0, value: $1) }
        url.percentEncodedQuery = url.percentEncodedQuery?.replacingOccurrences(of: "+", with: "%2B")
        fetch(url.url!, from: ["lrclib.net"]) { data, status in done(data.flatMap { try? JSONSerialization.jsonObject(with: $0) }, status) }
    }
}
