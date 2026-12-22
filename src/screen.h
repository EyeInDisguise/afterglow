// The picture of one frame, in characters. flush() sends only what changed.
#pragma once
#include "base.h"
#include <string>
#include <vector>

inline void appendUtf8(std::string &out, uint32_t c) {
    if (c < 0x80) {
        out += char(c);
    } else if (c < 0x800) {
        out += char(0xc0 | c >> 6);
        out += char(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += char(0xe0 | c >> 12);
        out += char(0x80 | (c >> 6 & 63));
        out += char(0x80 | (c & 63));
    } else {
        out += char(0xf0 | c >> 18);
        out += char(0x80 | (c >> 12 & 63));
        out += char(0x80 | (c >> 6 & 63));
        out += char(0x80 | (c & 63));
    }
}

struct Cell {
    uint32_t glyph = ' ';
    uint32_t color = 0; // 0xRRGGBB
    bool operator==(const Cell &o) const { return glyph == o.glyph && (glyph == ' ' || color == o.color); }
};

class Screen {
  public:
    static constexpr uint32_t WIDE_TAIL = 0; // the right half of a character that is two cells wide

    int cols = 0, rows = 0;
    float aspect = 2; // the height of a cell, measured in its width
    std::vector<Cell> cells;

    void resize(int c, int r) {
        cols = c;
        rows = r;
        size_t n = size_t(c) * size_t(r);
        cells.assign(n, {});
        shown_.assign(n, {0xffffffff, 0}); // nothing is known to be on the screen
        dots_.assign(n, 0);
        dotColor_.assign(n, {});
    }

    void clear() {
        std::fill(cells.begin(), cells.end(), Cell{});
        std::fill(dots_.begin(), dots_.end(), uint8_t(0));
        std::fill(dotColor_.begin(), dotColor_.end(), Color{});
    }

    void put(int x, int y, uint32_t glyph, Color c) {
        if (x >= 0 && y >= 0 && x < cols && y < rows) cells[index(x, y)] = {glyph, pack(c)};
    }

    void erase(Box b) {
        for (int y = std::max(b.y, 0); y < std::min(b.bottom(), rows); y++)
            for (int x = std::max(b.x, 0); x < std::min(b.right(), cols); x++) cells[index(x, y)] = {};
    }

    bool isEmpty(int x, int y) const { return x >= 0 && y >= 0 && x < cols && y < rows && cells[index(x, y)].glyph == ' '; }

    /// A Braille dot. Every cell has 2 by 4 of them, which makes thin lines possible.
    void dot(float x, float y, Color c) {
        int dx = int(std::floor(x * 2)), dy = int(std::floor(y * 4));
        if (dx < 0 || dy < 0 || dx >= cols * 2 || dy >= rows * 4) return;
        static constexpr uint8_t BIT[4][2] = {{1, 8}, {2, 16}, {4, 32}, {64, 128}};
        size_t i = index(dx / 2, dy / 4);
        dots_[i] |= BIT[dy % 4][dx % 2];
        if (c.luminance() > dotColor_[i].luminance()) dotColor_[i] = c;
    }

    /// Dots fill the cells that no letter wants, so text always stays readable.
    void mergeDots() {
        for (size_t i = 0; i < cells.size(); i++)
            if (dots_[i] && cells[i].glyph == ' ') cells[i] = {0x2800u + dots_[i], pack(dotColor_[i])};
    }

    /// What has to be written to turn the last frame into this one.
    std::string flush() {
        std::string out;
        int penX = -1, penY = -1;
        uint32_t color = 0xffffffff;
        char code[40];
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < cols; x++) {
                const Cell &c = cells[index(x, y)];
                if (c == shown_[index(x, y)] || c.glyph == WIDE_TAIL) continue;
                if (penX != x || penY != y) out.append(code, size_t(snprintf(code, sizeof code, "\x1b[%d;%dH", y + 1, x + 1)));
                if (c.glyph != ' ' && c.color != color) {
                    color = c.color;
                    out.append(code, size_t(snprintf(code, sizeof code, "\x1b[38;2;%u;%u;%um", color >> 16, color >> 8 & 255, color & 255)));
                }
                appendUtf8(out, c.glyph);
                penX = x + 1;
                penY = y;
            }
        }
        shown_ = cells;
        return out;
    }

  private:
    std::vector<Cell> shown_;
    std::vector<uint8_t> dots_;
    std::vector<Color> dotColor_;

    size_t index(int x, int y) const { return size_t(y) * size_t(cols) + size_t(x); }

    /// Few steps, so that neighbours share a colour and less has to be sent.
    static uint32_t pack(Color c) {
        auto step = [](float v) { return uint32_t(clamp01(v) * 51 + .5f) * 5; };
        return step(c.r) << 16 | step(c.g) << 8 | step(c.b);
    }
};
