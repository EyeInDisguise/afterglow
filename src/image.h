// Pictures: reading them, and showing them with the kitty graphics protocol.
#pragma once
#include "base.h"
#include <fstream>
#include <string>
#include <vector>

struct Image { // the helper saves small copies as width, height (16 bits each) and RGBA
    int w = 0, h = 0;
    std::vector<uint8_t> pixels;

    bool load(const std::string &path) {
        w = h = 0;
        std::ifstream f(path, std::ios::binary);
        uint8_t head[4];
        if (!f.read(reinterpret_cast<char *>(head), 4)) return false;
        int width = head[0] | head[1] << 8, height = head[2] | head[3] << 8;
        if (width < 1 || height < 1 || width > 1024 || height > 1024) return false;
        pixels.resize(size_t(width) * size_t(height) * 4);
        if (!f.read(reinterpret_cast<char *>(pixels.data()), std::streamsize(pixels.size()))) return false;
        w = width;
        h = height;
        return true;
    }
    bool empty() const { return !w; }

    /// The colour at u, v, both from 0 to 1.
    Color at(float u, float v) const {
        int x = std::clamp(int(u * w), 0, w - 1), y = std::clamp(int(v * h), 0, h - 1);
        const uint8_t *p = &pixels[(size_t(y) * size_t(w) + size_t(x)) * 4];
        return {p[0] / 255.f, p[1] / 255.f, p[2] / 255.f};
    }
};

namespace kitty {
inline std::string base64(const uint8_t *data, size_t size) {
    static const char *ABC = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        uint32_t v = uint32_t(data[i]) << 16;
        if (i + 1 < size) v |= uint32_t(data[i + 1]) << 8;
        if (i + 2 < size) v |= data[i + 2];
        for (size_t k = 0; k < 4; k++) out += k > size - i ? '=' : ABC[v >> (18 - 6 * k) & 63];
    }
    return out;
}

/// The terminal reads a PNG file by itself.
inline std::string sendFile(int id, const std::string &path) {
    return "\x1b_Ga=t,f=100,t=f,q=2,i=" + std::to_string(id) + ";" + base64(reinterpret_cast<const uint8_t *>(path.data()), path.size()) + "\x1b\\";
}

inline std::string sendPixels(int id, int w, int h, const std::vector<uint8_t> &rgba) {
    std::string all = base64(rgba.data(), rgba.size()), out;
    for (size_t i = 0; i < all.size(); i += 4096) { // the protocol wants small pieces
        out += "\x1b_G";
        if (i == 0) out += "a=t,f=32,q=2,i=" + std::to_string(id) + ",s=" + std::to_string(w) + ",v=" + std::to_string(h) + ",";
        out += i + 4096 < all.size() ? "m=1;" : "m=0;";
        out += all.substr(i, 4096) + "\x1b\\";
    }
    return out;
}

/// Shows a picture over some cells, or a part of it (in its own pixels). Below 0, z puts it behind the text.
inline std::string place(int id, Box cells, int z, Box part = {}) {
    std::string out = "\x1b[" + std::to_string(cells.y + 1) + ";" + std::to_string(cells.x + 1) + "H\x1b_Ga=p,q=2,C=1,p=1,i=" + std::to_string(id);
    out += ",c=" + std::to_string(cells.w) + ",r=" + std::to_string(cells.h) + ",z=" + std::to_string(z);
    if (!part.empty()) out += ",x=" + std::to_string(part.x) + ",y=" + std::to_string(part.y) + ",w=" + std::to_string(part.w) + ",h=" + std::to_string(part.h);
    return out + "\x1b\\";
}

inline std::string hide(int id) { return "\x1b_Ga=d,d=i,q=2,i=" + std::to_string(id) + "\x1b\\"; }
} // namespace kitty

/// A soft light behind something, stronger or weaker with the music. The terminal gets a
/// few small pictures of it once, and after that a frame costs only a few bytes.
class Halo {
  public:
    static constexpr int LEVELS = 12, SIZE = 80;
    static constexpr float REACH = .42f; // how far the light goes beyond the edge, in sizes of the thing itself

    Halo(int firstId, bool round) : first_(firstId), round_(round) {}

    /// The pictures for a colour. Send this once, and again when the colour changes.
    std::string send(Color c) {
        std::string out = hide();
        for (int level = 1; level <= LEVELS; level++) out += kitty::sendPixels(first_ + level, SIZE, SIZE, pixels(c, level));
        return out;
    }

    std::vector<uint8_t> pixels(Color c, int level) const {
        std::vector<uint8_t> px(size_t(SIZE) * SIZE * 4);
        float power = float(level) / LEVELS, half = .5f / (1 + 2 * REACH);
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                float dx = std::fabs((x + .5f) / SIZE - .5f), dy = std::fabs((y + .5f) / SIZE - .5f), outside;
                if (round_) {
                    outside = std::max(0.f, std::hypot(dx, dy) - half);
                } else {
                    float r = half * .12f, qx = std::max(dx - half + r, 0.f), qy = std::max(dy - half + r, 0.f);
                    outside = std::max(0.f, std::hypot(qx, qy) - r);
                }
                float far = outside / (.5f - half);                  // 0 at the thing, 1 at the edge of the picture
                float light = std::exp(-far * (3.6f - 1.6f * power)) * std::pow(clamp01(1 - far), 2.f);
                uint8_t *p = &px[(size_t(y) * SIZE + size_t(x)) * 4];
                p[0] = uint8_t(clamp01(c.r) * 255);
                p[1] = uint8_t(clamp01(c.g) * 255);
                p[2] = uint8_t(clamp01(c.b) * 255);
                p[3] = uint8_t(clamp01(light * (.10f + .42f * power)) * 255);
            }
        }
        return px;
    }

    struct Placing {
        int level = 0;
        Box cells, part;
        bool operator==(const Placing &) const = default;
    };
    /// Where the light around `thing` goes in a window of this size, cut off at its edges.
    static Placing around(Box thing, float strength, int cols, int rows) {
        Placing p;
        p.level = std::clamp(int(std::lround(strength * LEVELS)), 0, LEVELS);
        int mx = int(std::lround(thing.w * REACH)), my = int(std::lround(thing.h * REACH));
        Box all{thing.x - mx, thing.y - my, thing.w + 2 * mx, thing.h + 2 * my};
        int left = std::max(all.x, 0), top = std::max(all.y, 0), right = std::min(all.right(), cols), bottom = std::min(all.bottom(), rows);
        p.cells = {left, top, right - left, bottom - top};
        if (p.cells.empty()) return {};
        float sx = float(SIZE) / float(all.w), sy = float(SIZE) / float(all.h);
        p.part = {int((left - all.x) * sx), int((top - all.y) * sy), std::max(1, int(p.cells.w * sx)), std::max(1, int(p.cells.h * sy))};
        return p;
    }

    /// The new light goes up before the old one goes away, so nothing flickers.
    std::string show(const Placing &p) {
        if (p == now_) return "";
        std::string out;
        if (p.level) out += kitty::place(first_ + p.level, p.cells, -2, p.part);
        if (now_.level && now_.level != p.level) out += kitty::hide(first_ + now_.level);
        now_ = p;
        return out;
    }
    std::string hide() { return show({}); }
    void lost() { now_ = {}; } // the terminal has cleared its pictures
    const Placing &shown() const { return now_; }

  private:
    int first_;
    bool round_;
    Placing now_;
};
