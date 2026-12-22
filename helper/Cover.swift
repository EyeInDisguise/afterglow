// The album cover: fetched once, saved, and the two colours it is remembered by.
import AppKit

struct Cover {
    var path = ""  // <path>.png, and <path>.rgba as a small copy for the letters
    var color = "e8bb6c", second = "f4656e"

    private static var fetching = ""

    static func find(_ url: URL, current: String, _ done: @escaping (Cover) -> Void) {
        let name = url.lastPathComponent.filter { $0.isASCII && ($0.isLetter || $0.isNumber) }
        let path = cacheFolder + "/covers/" + name
        guard !name.isEmpty, path != current, path != fetching else { return }
        if let data = FileManager.default.contents(atPath: path + ".png"), let image = decodeImage(data) { return done(keep(image, at: path)) }
        fetching = path
        fetch(url, from: ["scdn.co", "spotifycdn.com"]) { data, _ in
            fetching = ""
            guard let image = data.flatMap(decodeImage) else { return }
            done(keep(image, at: path))
            prune(cacheFolder + "/covers", keep: 80)
        }
    }

    static func keep(_ image: CGImage, at path: String) -> Cover {
        if !FileManager.default.fileExists(atPath: path + ".png") || isTest, let png = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:]) {
            save(png, to: path + ".png")
        }
        let size = 128
        save(Data([UInt8(size), 0, UInt8(size), 0] + pixels(of: image, size: size)), to: path + ".rgba")
        let (color, second) = colors(pixels(of: image, size: 48))
        return Cover(path: path, color: color, second: second)
    }

    private struct Hue {
        var weight = 0.0, r = 0.0, g = 0.0, b = 0.0
    }

    /// The strongest hue, and the strongest one that is clearly different.
    static func colors(_ rgba: [UInt8]) -> (String, String) {
        let count = 24
        var hues = [Hue](repeating: Hue(), count: count)
        for i in stride(from: 0, to: rgba.count, by: 4) {
            let r = Double(rgba[i]) / 255, g = Double(rgba[i + 1]) / 255, b = Double(rgba[i + 2]) / 255
            let high = max(r, g, b), spread = high - min(r, g, b)
            guard spread > 0.08, high > 0.12 else { continue }  // nearly grey or black
            var hue = high == r ? (g - b) / spread : high == g ? 2 + (b - r) / spread : 4 + (r - g) / spread
            if hue < 0 { hue += 6 }
            let k = Int(hue * Double(count) / 6) % count, weight = spread * spread / high * (0.3 + high)
            hues[k].weight += weight
            hues[k].r += r * weight
            hues[k].g += g * weight
            hues[k].b += b * weight
        }
        func score(_ k: Int) -> Double { hues[k].weight + 0.6 * (hues[(k + 1) % count].weight + hues[(k + count - 1) % count].weight) }
        guard let first = (0..<count).max(by: { score($0) < score($1) }), hues[first].weight > 0.8 else { return ("d8d2c8", "9a948c") }  // black and white
        let others = (0..<count).filter { min(abs($0 - first), count - abs($0 - first)) > 3 }
        let other = others.max { score($0) < score($1) }!
        return (readable(hues[first]), readable(hues[other].weight > 0.3 ? hues[other] : hues[first]))
    }

    /// The same hue, bright enough to read on black.
    private static func readable(_ hue: Hue) -> String {
        let color = [hue.r, hue.g, hue.b].map { $0 / max(hue.weight, 1e-9) }
        let lifted = color.map { min($0 * 0.92 / max(color.max()!, 1e-6), 1) }
        let brightness = 0.2126 * lifted[0] + 0.7152 * lifted[1] + 0.0722 * lifted[2], pale = max(0, 0.42 - brightness)
        return lifted.map { String(format: "%02x", Int(($0 + (1 - $0) * pale) * 255)) }.joined()
    }
}
