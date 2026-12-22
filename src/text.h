// Text: UTF-8, widths, breaking lines, and letters drawn large.
#pragma once
#include "screen.h"
#include <CoreText/CoreText.h>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

/// One entry for each byte, so that positions in the string stay valid: the character at
/// its first byte, 0 at the others and for anything that could steer the terminal.
inline std::vector<uint32_t> decode(const std::string &s) {
    std::vector<uint32_t> out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        auto c = (unsigned char)s[i];
        size_t n = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 0;
        if (!n || i + n > s.size()) {
            out.push_back(0);
            i++;
            continue;
        }
        uint32_t r = n == 1 ? c : c & (0xffu >> (n + 1));
        for (size_t k = 1; k < n; k++) r = r << 6 | ((unsigned char)s[i + k] & 63);
        out.push_back(r < 32 || (r > 126 && r < 160) ? 0 : r);
        out.insert(out.end(), n - 1, 0);
        i += n;
    }
    return out;
}

inline int cellsOf(uint32_t c) { return !c ? 0 : c < 0x300 ? 1 : std::max(wcwidth(wchar_t(c)), 0); }

inline int widthOf(const std::string &s) {
    int w = 0;
    for (uint32_t c : decode(s)) w += cellsOf(c);
    return w;
}

/// Writes text, at most `most` cells of it. ink(byte) gives the colour. Returns the column after it.
template <class Ink>
int writeText(Screen &s, int x, int y, const std::string &text, int most, Ink ink) {
    auto chars = decode(text);
    int from = x;
    for (size_t i = 0; i < chars.size(); i++) {
        int w = cellsOf(chars[i]);
        if (!w) continue;
        if (x + w > from + most) break;
        if (chars[i] != ' ' && chars[i] != 0xa0) {
            s.put(x, y, chars[i], ink(i));
            if (w == 2) s.put(x + 1, y, Screen::WIDE_TAIL, {});
        }
        x += w;
    }
    return x;
}
inline int writeText(Screen &s, int x, int y, const std::string &text, Color c, int most = 9999) {
    return writeText(s, x, y, text, most, [&](size_t) { return c; });
}

/// Shortens text to a width, with … at the end.
inline std::string shorten(const std::string &text, int most) {
    if (widthOf(text) <= most) return text;
    std::string out;
    int w = 0;
    for (size_t i = 0; i < text.size();) {
        size_t next = i + 1;
        while (next < text.size() && ((unsigned char)text[next] & 0xc0) == 0x80) next++;
        std::string c = text.substr(i, next - i);
        if (w + widthOf(c) > most - 1) break;
        w += widthOf(c);
        out += c;
        i = next;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + "…";
}

using Range = std::pair<size_t, size_t>; // bytes from, to

/// Breaks text into lines, at spaces where there are any.
inline std::vector<Range> wrapText(const std::string &text, int most) {
    std::vector<Range> lines;
    auto chars = decode(text);
    size_t from = 0, space = 0;
    int w = 0;
    for (size_t i = 0; i < chars.size(); i++) {
        if (chars[i] == ' ') space = i;
        int c = cellsOf(chars[i]);
        if (w + c > most && i > from) {
            size_t to = space > from ? space : i;
            lines.push_back({from, to});
            from = to;
            while (from < chars.size() && chars[from] == ' ') from++;
            w = 0;
            for (size_t k = from; k < i; k++) w += cellsOf(chars[k]);
            space = from;
        }
        w += c;
    }
    if (from < text.size()) lines.push_back({from, text.size()});
    return lines;
}

/// Letters several rows high: the system font, drawn into a small picture and shown with
/// block characters that have 2 by 3 parts in every cell.
class BigText {
  public:
    int rows = 0;

    /// `tight` below 1 makes the letters narrower.
    void set(const std::string &text, int height, float aspect, float tight = 1) {
        if (text == text_ && height == rows && tight == tight_) return;
        text_ = text;
        rows = height;
        tight_ = tight;
        width_ = 0;
        pixels_.clear();
        edges_.assign(text.size() + 1, 0);
        CFStringRef string = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(text.data()), CFIndex(text.size()), kCFStringEncodingUTF8, false);
        if (!string) return;

        int h = height * 3;
        CTFontRef font = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem, h * .92, nullptr);
        const void *keys[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName}, *values[] = {font, kCFBooleanTrue};
        CFDictionaryRef style = CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFAttributedStringRef styled = CFAttributedStringCreate(nullptr, string, style);
        CTLineRef line = CTLineCreateWithAttributedString(styled);

        float stretch = 3 / aspect * tight; // a part of a cell is not square
        CGFloat ascent, descent;
        double natural = CTLineGetTypographicBounds(line, &ascent, &descent, nullptr);
        width_ = std::clamp(int(std::ceil(natural * stretch)) + 2, 1, 4000);
        pixels_.assign(size_t(width_) * size_t(h), 0);
        CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
        CGContextRef c = CGBitmapContextCreate(pixels_.data(), size_t(width_), size_t(h), 8, size_t(width_), gray, kCGImageAlphaNone);
        CGContextSetGrayFillColor(c, 1, 1);
        CGContextScaleCTM(c, stretch, 1);
        CGContextSetTextPosition(c, 1, descent * .78);
        CTLineDraw(line, c);

        CFIndex unit = 0; // Core Text counts UTF-16
        for (size_t i = 0; i < text.size();) {
            size_t next = i + 1;
            while (next < text.size() && ((unsigned char)text[next] & 0xc0) == 0x80) next++;
            float x = float(CTLineGetOffsetForStringIndex(line, unit, nullptr)) * stretch + 1;
            for (size_t k = i; k < next; k++) edges_[k] = x;
            unit += next - i == 4 ? 2 : 1;
            i = next;
        }
        edges_[text.size()] = float(width_);
        CGContextRelease(c);
        CGColorSpaceRelease(gray);
        for (CFTypeRef r : {CFTypeRef(line), CFTypeRef(styled), CFTypeRef(style), CFTypeRef(font), CFTypeRef(string)}) CFRelease(r);
    }

    int cells() const { return (width_ + 1) / 2; }
    float width() const { return float(width_); }                            // in pixels, two for each cell
    float edge(size_t byte) const { return edges_[std::min(byte, edges_.size() - 1)]; } // where that letter begins

    /// Draws at most `most` cells, leaving out the first `skip`. ink(pixel) gives the colour.
    template <class Ink>
    void draw(Screen &s, int x, int y, int most, int skip, Ink ink) const {
        for (int row = 0; row < rows; row++) {
            for (int col = 0; col < most && (col + skip) * 2 < width_; col++) {
                int left = (col + skip) * 2, bits = 0;
                for (int k = 0; k < 6; k++) {
                    int px = left + k % 2, py = row * 3 + k / 2;
                    if (px < width_ && pixels_[size_t(py) * size_t(width_) + size_t(px)] > (rows > 4 ? 105 : 135)) bits |= 1 << k;
                }
                if (bits) s.put(x + col, y + row, sextant(bits), ink(float(left)));
            }
        }
    }

  private:
    std::string text_;
    float tight_ = 1;
    int width_ = 0;
    std::vector<uint8_t> pixels_;
    std::vector<float> edges_;

    /// Unicode has these blocks in order, but left out the four that existed before.
    static uint32_t sextant(int bits) {
        if (bits == 63) return 0x2588;
        if (bits == 21) return 0x258c;
        if (bits == 42) return 0x2590;
        return 0x1fb00u + uint32_t(bits - 1 - (bits > 21) - (bits > 42));
    }
};
