// The lyrics: the line of the moment, lit up as far as it has been sung, with what came
// before above it and what comes next below.
#pragma once
#include "link.h"
#include "text.h"
#include <map>

class Words {
  public:
    bool large = true;

    void draw(Screen &s, const Link &l, Box box, float sinceSong) {
        if (box.h < 1) return;
        int middle = box.h < 6 ? box.y : box.y + box.h * 2 / 5; // where the line of the moment goes
        if (l.lyrics.empty()) {
            bool looking = l.lyricsState == Link::Lyrics::Unknown;
            if (looking || sinceSong < 8) writeText(s, box.x, middle, looking ? "looking for the words…" : "no lyrics for this one", INK * .4f, box.w);
            return;
        }

        const float now = l.position() + .08f; // light needs a moment to be seen
        const int count = int(l.lyrics.size()), current = lineAt(l.lyrics, now);
        int y;
        if (current < 0 || l.lyrics[size_t(current)].text.empty()) {
            y = drawPause(s, l, current, now, box.x, middle);
        } else {
            const Line &line = l.lyrics[size_t(current)];
            auto parts = large ? split(line.text, box.w, s.aspect) : std::vector<Range>{};
            const int height = int(parts.size()) * (ROWS + 1);
            if (parts.empty() || height > box.h) {
                y = drawSmall(s, l, line, sungBytes(line, now), box, middle);
            } else {
                middle = std::min(middle, box.bottom() - height);
                y = drawLarge(s, l, line, sungBytes(line, now), parts, box, middle);
            }
        }

        for (int i = current + 1; i < count && y < box.bottom(); i++) {
            const std::string &text = l.lyrics[size_t(i)].text;
            for (auto [a, b] : wrapText(text, box.w)) {
                if (y >= box.bottom()) break;
                float fade = 1 - float(y - middle) / float(std::max(box.bottom() - middle, 1));
                writeText(s, box.x, y++, text.substr(a, b - a), mix(l.main, INK, .35f) * (.15f + .55f * fade), box.w);
            }
        }
        y = middle - 2;
        for (int i = current - 1; i >= 0 && y >= box.y; i--) {
            const std::string &text = l.lyrics[size_t(i)].text;
            auto lines = wrapText(text, box.w);
            for (size_t k = lines.size(); k-- > 0 && y >= box.y; y--) {
                float fade = 1 - float(middle - 2 - y) / float(std::max(middle - box.y, 1));
                writeText(s, box.x, y, text.substr(lines[k].first, lines[k].second - lines[k].first), INK * (.12f + .34f * fade), box.w);
            }
        }
    }

  private:
    std::map<std::string, BigText> letters_; // drawn once for every line

    /// `done` is how far the line has been sung, in bytes.
    int drawLarge(Screen &s, const Link &l, const Line &line, float done, const std::vector<Range> &parts, Box box, int y) {
        for (auto [a, b] : parts) {
            BigText &big = letters(line.text.substr(a, b - a), s.aspect);
            float light = -9;
            if (done >= float(b)) light = 1e9f;
            else if (done > float(a)) light = mix(big.edge(size_t(done) - a), big.edge(size_t(done) - a + 1), done - std::floor(done));
            big.draw(s, box.x, y, box.w, 0, [&](float x) {
                float lit = clamp01((light - x) / 5 + .5f), hot = std::exp(-std::fabs(light - x) * .10f);
                return mix(mix(l.main * .40f, INK, lit), l.main * 1.15f + INK * .15f, hot * .8f);
            });
            y += ROWS + 1;
        }
        return y;
    }

    static int drawSmall(Screen &s, const Link &l, const Line &line, float done, Box box, int y) {
        for (auto [a, b] : wrapText(line.text, box.w)) {
            if (y >= box.bottom()) break;
            size_t from = a;
            writeText(s, box.x, y++, line.text.substr(a, b - a), box.w, [&](size_t i) {
                float k = clamp01((done - float(from + i)) / 3 + 1);
                return mix(l.main * .5f, INK, k);
            });
        }
        return y;
    }

    /// Three dots that fill up until the next line.
    static int drawPause(Screen &s, const Link &l, int current, float now, int x, int y) {
        float from = current >= 0 ? l.lyrics[size_t(current)].start : 0;
        float to = current + 1 < int(l.lyrics.size()) ? l.lyrics[size_t(current + 1)].start : l.song.length;
        float k = (now - from) / std::max(to - from, .1f);
        for (int i = 0; i < 3; i++) s.put(x + i * 3, y, 0x25cf, mix(l.main * .3f, INK, clamp01(k * 3 - float(i))));
        return y + 2;
    }

    static constexpr int ROWS = 4;
    BigText &letters(const std::string &text, float aspect) {
        BigText &b = letters_[text];
        b.set(text, ROWS, aspect);
        return b;
    }

    /// One large line, or two of about the same length. Nothing if that does not fit.
    std::vector<Range> split(const std::string &text, int width, float aspect) {
        if (letters_.size() > 60) letters_.clear();
        const BigText &whole = letters(text, aspect);
        if (whole.cells() <= width) return {{0, text.size()}};
        size_t cut = 0;
        for (size_t i = 1; i < text.size(); i++)
            if (text[i] == ' ' && (!cut || std::fabs(whole.edge(i) - whole.width() / 2) < std::fabs(whole.edge(cut) - whole.width() / 2))) cut = i;
        if (!cut || whole.edge(cut) > float(width * 2) || whole.width() - whole.edge(cut + 1) > float(width * 2)) return {};
        return {{0, cut}, {cut + 1, text.size()}};
    }
};
