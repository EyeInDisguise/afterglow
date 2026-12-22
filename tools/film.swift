// Turns what `afterglow --film` saved into a picture (.png, the last frame) or a film (.gif),
// as a terminal would show it. Usage: film <folder> <out.png|out.gif> [cell width] [frames a second]
import AppKit

setvbuf(stdout, nil, _IOLBF, 0)
let arguments = CommandLine.arguments
guard arguments.count > 2 else { fatalError("film <folder> <out> [cell width] [frames a second]") }
let folder = arguments[1], target = arguments[2]
let cellW = CGFloat(arguments.count > 3 ? Double(arguments[3])! : 18), cellH = (cellW * 40 / 18).rounded()
let fps = arguments.count > 4 ? Double(arguments[4])! : 20
let space = CGColorSpace(name: CGColorSpace.sRGB)!

func font(_ name: String, _ size: CGFloat) -> CTFont { CTFontCreateWithName(name as CFString, size, nil) }
let wanted = ProcessInfo.processInfo.environment["FONT"] ?? "Menlo"
let letters: CTFont = {  // the size at which a letter is as wide as a cell
    let probe = font(wanted, 100)
    var glyph = CGGlyph(0), m: UniChar = 77, size = CGSize.zero
    CTFontGetGlyphsForCharacters(probe, &m, &glyph, 1)
    CTFontGetAdvancesForGlyphs(probe, .horizontal, &glyph, &size, 1)
    return font(wanted, 100 * cellW / size.width)
}()

func image(rgba: Data, size: Int) -> CGImage? {
    CGImage(
        width: size, height: size, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: size * 4, space: space,
        bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue), provider: CGDataProvider(data: rgba as CFData)!, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
}

func render(_ name: String) -> CGImage {
    let text = try! String(contentsOfFile: folder + "/" + name + ".txt", encoding: .utf8).components(separatedBy: "\n").map { $0.split(separator: " ", maxSplits: 8).map(String.init) }
    func n(_ line: Int, _ i: Int) -> CGFloat { CGFloat(Double(text[line][i]) ?? 0) }
    let cols = Int(n(0, 0)), rows = Int(n(0, 1)), width = CGFloat(cols) * cellW, height = CGFloat(rows) * cellH
    let c = CGContext(data: nil, width: Int(width), height: Int(height), bitsPerComponent: 8, bytesPerRow: 0, space: space, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    func cells(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) -> CGRect { CGRect(x: x * cellW, y: height - (y + h) * cellH, width: w * cellW, height: h * cellH) }
    c.setFillColor(CGColor(srgbRed: n(0, 2), green: n(0, 3), blue: n(0, 4), alpha: 1))
    c.fill(CGRect(x: 0, y: 0, width: width, height: height))
    c.interpolationQuality = .high
    if let data = FileManager.default.contents(atPath: folder + "/" + name + ".halo"), let light = image(rgba: data, size: 80)?.cropping(to: CGRect(x: n(2, 4), y: n(2, 5), width: n(2, 6), height: n(2, 7))) {
        c.draw(light, in: cells(n(2, 0), n(2, 1), n(2, 2), n(2, 3)))
    }
    if text[1][4] == "1", let cover = NSImage(contentsOfFile: text[1][5...].joined(separator: " "))?.cgImage(forProposedRect: nil, context: nil, hints: nil) {
        c.draw(cover, in: cells(n(1, 0), n(1, 1), n(1, 2), n(1, 3)))
    }

    let all = FileManager.default.contents(atPath: folder + "/" + name + ".cells")!
    all.withUnsafeBytes { raw in
        let values = raw.bindMemory(to: UInt32.self)
        for y in 0..<rows {
            for x in 0..<cols {
                let glyph = values[(y * cols + x) * 2], color = values[(y * cols + x) * 2 + 1]
                if glyph == 32 || glyph == 0 { continue }
                let ink = CGColor(srgbRed: CGFloat(color >> 16) / 255, green: CGFloat(color >> 8 & 255) / 255, blue: CGFloat(color & 255) / 255, alpha: 1)
                c.setFillColor(ink)
                draw(glyph, cells(CGFloat(x), CGFloat(y), 1, 1), ink, c)
            }
        }
    }
    return c.makeImage()!
}

func draw(_ glyph: UInt32, _ box: CGRect, _ ink: CGColor, _ c: CGContext) {
    func part(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) {  // from the top left, in parts of the cell
        let left = (box.minX + x * box.width).rounded(), right = (box.minX + (x + w) * box.width).rounded()
        let top = (box.maxY - y * box.height).rounded(), bottom = (box.maxY - (y + h) * box.height).rounded()
        c.fill(CGRect(x: left, y: bottom, width: right - left, height: top - bottom))
    }
    switch glyph {
    case 0x2800...0x28ff:
        let bits: [[UInt32]] = [[1, 8], [2, 16], [4, 32], [64, 128]], size = max(1.6, box.width * 0.2)
        for y in 0..<4 {
            for x in 0..<2 where (glyph - 0x2800) & bits[y][x] != 0 {
                c.fillEllipse(in: CGRect(x: box.minX + (CGFloat(x) + 0.5) * box.width / 2 - size / 2, y: box.maxY - (CGFloat(y) + 0.5) * box.height / 4 - size / 2, width: size, height: size))
            }
        }
    case 0x1fb00...0x1fb3b:
        var bits = glyph - 0x1fb00 + 1
        if bits > 20 { bits += 1 }
        if bits > 41 { bits += 1 }
        for k in 0..<6 where bits >> UInt32(k) & 1 != 0 { part(CGFloat(k % 2) / 2, CGFloat(k / 2) / 3, 0.5, 1 / 3) }
    case 0x2581...0x2588: part(0, 1 - CGFloat(glyph - 0x2580) / 8, 1, CGFloat(glyph - 0x2580) / 8)
    case 0x258c: part(0, 0, 0.5, 1)
    case 0x2590: part(0.5, 0, 0.5, 1)
    case 0x2501: part(0, 0.46, 1, 0.08)
    default:
        let string = NSAttributedString(string: String(UnicodeScalar(glyph)!), attributes: [.font: letters, .init(kCTForegroundColorAttributeName as String): ink])
        c.textPosition = CGPoint(x: box.minX, y: box.minY + box.height * 0.27)
        CTLineDraw(CTLineCreateWithAttributedString(string), c)
    }
}

let names = try! FileManager.default.contentsOfDirectory(atPath: folder).filter { $0.hasSuffix(".cells") }.map { String($0.dropLast(6)) }.sorted()
let isFilm = target.hasSuffix(".gif"), frames = isFilm ? names : names.suffix(1)
let out = CGImageDestinationCreateWithURL(URL(fileURLWithPath: target) as CFURL, (isFilm ? "com.compuserve.gif" : "public.png") as CFString, frames.count, nil)!
if isFilm { CGImageDestinationSetProperties(out, [kCGImagePropertyGIFDictionary: [kCGImagePropertyGIFLoopCount: 0]] as CFDictionary) }
for name in frames {
    autoreleasepool {
        CGImageDestinationAddImage(out, render(name), (isFilm ? [kCGImagePropertyGIFDictionary: [kCGImagePropertyGIFUnclampedDelayTime: 1 / fps]] : [:]) as CFDictionary)
    }
}
guard CGImageDestinationFinalize(out) else { fatalError("cannot write \(target)") }
