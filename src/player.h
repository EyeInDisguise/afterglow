// The whole player: puts the parts together and reacts to keys and the mouse.
#pragma once
#include "cover.h"
#include "visuals.h"
#include "words.h"

class Player {
  public:
    Player(Screen &screen, Link &link, bool images) : s_(screen), l_(link), images_(images), cover_(images), halo_(100, false) {}

    Visuals::Kind visual = Visuals::Ridges;

    /// Draws a frame. The return value goes to the terminal besides the characters.
    std::string step(float dt) {
        std::string out;
        time_ += dt;
        buttons_.clear();
        layout_ = Layout::fit(s_.cols, s_.rows, s_.aspect);
        followBass(dt);

        if (!l_.connected()) return message("waiting for the helper…") + dark();
        if (l_.notAllowed) return message("Afterglow may not control Spotify yet. Allow it in System Settings, Privacy & Security, Automation.") + dark();
        if (l_.song.stopped || l_.song.title.empty()) {
            if (!layout_.stage.empty()) visuals_.draw(Visuals::Ridges, s_, l_, layout_, dt);
            return message("play something in Spotify") + dark();
        }
        if (l_.song.id != songId_) {
            songId_ = l_.song.id;
            songSince_ = time_;
        }

        visuals_.draw(visual, s_, l_, layout_, dt);
        cover_.moveTo(layout_.cover);
        cover_.show(l_.cover);
        float beat = l_.song.playing ? std::max(0.f, bass_ - slowBass_) : 0;
        out += light(dt);
        out += cover_.draw(s_, dt, beat, l_.song.playing, l_.main, l_.second);
        if (!layout_.text.empty()) { // no sparks between the words
            s_.erase({layout_.text.x - 1, layout_.text.y, layout_.text.w + 2, layout_.text.h});
            drawText();
        }
        if (layout_.controls >= 0) {
            s_.erase({0, layout_.controls, s_.cols, 1});
            drawControls();
        }
        if (l_.noSound && l_.song.playing && s_.cols > 60) writeText(s_, 4, 0, "no sound to draw: allow Afterglow in Privacy & Security, Screen & System Audio Recording", INK * .45f, s_.cols - 8);
        return out;
    }

    /// Returns false to leave.
    bool handle(const Event &e) {
        if (e.type == Event::Move || e.type == Event::Click) hand_ = e.at;
        switch (e.type) {
        case Event::Escape: return false;
        case Event::Up:
        case Event::WheelUp: setVolume(l_.volume + 5); break;
        case Event::Down:
        case Event::WheelDown: setVolume(l_.volume - 5); break;
        case Event::Right: l_.send("next"); break;
        case Event::Left: l_.send("back"); break;
        case Event::Click: click(e.at); break;
        case Event::Key: return key(e.key);
        case Event::Move: break;
        }
        return true;
    }

    /// After the terminal was cleared, everything has to be put there again.
    void redraw() {
        cover_.lost();
        halo_.lost();
    }

    const Layout &layout() const { return layout_; }
    const Halo &halo() const { return halo_; }
    const Cover &cover() const { return cover_; }
    Color lightColor() const { return l_.main; }
    /// The background of the window: nearly black, with a touch of the song.
    Color night() const { return Color{.030f, .028f, .040f} + l_.main * .022f; }

  private:
    struct Button {
        int x, y, w;
        std::string command;
    };

    Screen &s_;
    Link &l_;
    bool images_;
    Layout layout_;
    Cover cover_;
    Visuals visuals_;
    Words words_;
    Halo halo_;
    BigText title_;
    std::vector<Button> buttons_;
    Vec2 hand_{-99, -99};
    std::string songId_, haloFor_;
    float time_ = 0, songSince_ = 0, bass_ = 0, slowBass_ = 0, glow_ = 0;

    void followBass(float dt) { // quick to rise, slower to fall
        float now = l_.song.playing ? l_.bass() : 0;
        bass_ = approach(bass_, now, now > bass_ ? 40 : 8, dt);
        slowBass_ = approach(slowBass_, bass_, 2.5f, dt);
    }

    std::string light(float dt) {
        if (!images_) return "";
        std::string out;
        std::string wanted = l_.cover + std::to_string(l_.main.r) + std::to_string(l_.main.g) + std::to_string(l_.main.b);
        if (wanted != haloFor_ && !l_.cover.empty()) {
            haloFor_ = wanted;
            Color night = this->night();
            char code[40];
            snprintf(code, sizeof code, "\x1b]11;#%02x%02x%02x\a", int(night.r * 255), int(night.g * 255), int(night.b * 255));
            out += code + halo_.send(l_.main);
        }
        glow_ = approach(glow_, cover_.settled() ? 1.f : 0.f, 3, dt);
        return out + halo_.show(Halo::around(layout_.cover, glow_ * (.22f + .78f * bass_), s_.cols, s_.rows));
    }
    std::string dark() {
        cover_.show("");
        glow_ = 0;
        return cover_.draw(s_, 1 / 60.f, 0, false, {}, {}) + halo_.hide();
    }

    std::string message(const std::string &text) {
        auto lines = wrapText(text, std::max(s_.cols - 4, 4));
        int y = (s_.rows - int(lines.size())) / 2;
        for (auto [a, b] : lines) {
            std::string part = text.substr(a, b - a);
            writeText(s_, (s_.cols - widthOf(part)) / 2, y++, part, INK * .6f);
        }
        return "";
    }

    // ---- title, artist, lyrics
    void drawText() {
        Box box = layout_.text;
        if (layout_.stage.empty() && layout_.beside && box.h >= 8 && l_.song.playing) {
            Visuals::line(s_, l_, box.x, box.bottom() - 1, box.w);
            box.h -= 2;
        }
        int y = drawTitle(box);
        const int end = box.bottom();
        if (y < end) writeText(s_, box.x, y++, shorten(l_.song.artist, box.w), l_.main, box.w);
        if (end - y >= 5 && l_.song.album != l_.song.title) writeText(s_, box.x, y++, shorten(l_.song.album, box.w), INK * .45f, box.w);
        y += end - y >= 8 ? 2 : end - y >= 2 ? 1 : 0;
        words_.draw(s_, l_, {box.x, y, box.w, end - y}, time_ - songSince_);
    }

    int drawTitle(Box box) {
        const std::string &text = l_.song.title;
        int rows = s_.rows >= 48 && box.w > 60 ? 6 : box.h >= 13 && box.w >= 34 ? 4 : 0;
        float tight = 1;
        for (; rows >= 4; rows--) { // the largest letters that fit, a little narrower if that is enough
            title_.set(text, rows, s_.aspect);
            tight = std::min(1.f, (float(box.w) - 1) / float(title_.cells()));
            if (tight > .84f) break;
            if (rows == 4) {
                if (box.w < 60 && tight < .6f) rows = 0;
                tight = 1;
                break;
            }
        }
        if (rows >= 4) {
            title_.set(text, rows, s_.aspect, tight);
            float shine = std::fmod(time_ * 60, title_.width() + 500);
            title_.draw(s_, box.x, box.y, box.w, wander(title_.cells() - box.w), [&](float x) {
                float glint = std::exp(-(x - shine) * (x - shine) / 256);
                return mix(INK, l_.main, clamp01(x / title_.width() * 1.1f)) * (.86f + .30f * bass_) + INK * (glint * .5f);
            });
            return box.y + rows + 1;
        }
        int y = box.y;
        auto lines = wrapText(text, box.w);
        if (box.h >= 12 && lines.size() > 1) {
            writeText(s_, box.x, y++, text.substr(0, lines[0].second), INK, box.w);
            writeText(s_, box.x, y++, shorten(text.substr(lines[1].first), box.w), INK, box.w);
        } else {
            writeText(s_, box.x, y++, shorten(text, box.w), INK, box.w);
        }
        return y;
    }

    /// Too long for the window: it goes to its end and back, with a rest on both sides.
    int wander(int tooLong) const {
        if (tooLong <= 0) return 0;
        const float rest = 3, speed = 7, way = float(tooLong) / speed, p = std::fmod(time_ - songSince_, 2 * (rest + way));
        if (p < rest) return 0;
        if (p < rest + way) return int((p - rest) * speed);
        if (p < 2 * rest + way) return tooLong;
        return int((2 * (rest + way) - p) * speed);
    }

    // ---- buttons, and how far the song is
    void button(int x, uint32_t glyph, const std::string &command, bool on, Color c) {
        int y = layout_.controls;
        Box around{x - 1, y, 3, 1};
        s_.put(x, y, glyph, around.contains(hand_) ? INK : on ? c : c * .4f);
        buttons_.push_back({x - 1, y, 3, command});
    }

    void drawControls() {
        const int y = layout_.controls, cols = s_.cols, step = cols >= 60 ? 4 : 3;
        int x = cols >= 60 ? 4 : cols >= 30 ? 2 : 1, end = cols - x;
        if (cols >= 30) {
            button(x, 0x00ab, "back", true, INK * .8f);
            button(x + step, l_.song.playing ? 0x2016 : 0x25ba, "play", true, l_.main);
            button(x + 2 * step, 0x00bb, "next", true, INK * .8f);
            x += 3 * step;
        }
        if (cols >= 62) {
            button(x + 1, 0x21c4, "shuffle", l_.shuffle, l_.main);
            button(x + 5, 0x21bb, "repeat", l_.repeat, l_.main);
            x += 10;
        }
        if (cols >= 76 && l_.volume >= 0) {
            int from = end - 10;
            writeText(s_, from - 4, y, "vol", INK * .4f);
            for (int i = 0; i < 10; i++) s_.put(from + i, y, 0x2501, i * 10 < l_.volume ? l_.main * .8f : INK * .2f);
            buttons_.push_back({from, y, 10, "volume"});
            end = from - 7;
        }
        const float at = l_.position();
        if (cols >= 44) {
            std::string now = clock(at), all = clock(l_.song.length);
            writeText(s_, x, y, now, INK * .7f);
            x += int(now.size()) + 2;
            end -= int(all.size()) + 2;
            writeText(s_, end + 2, y, all, INK * .45f);
        }
        const int width = end - x;
        if (width < 4) return;
        const float done = l_.song.length > 0 ? at / l_.song.length * float(width) : 0;
        for (int i = 0; i < width; i++) {
            Color c = INK * .2f;
            if (float(i) < done) c = mix(l_.second, l_.main, float(i) / std::max(done, 1.f)) * (.75f + .5f * std::exp((float(i) - done) * .25f) * (.4f + bass_));
            s_.put(x + i, y, 0x2501, c);
        }
        s_.put(x + std::min(int(done), width - 1), y, 0x25cf, INK);
        buttons_.push_back({x, y, width, "seek"});
    }

    static std::string clock(float seconds) {
        int s = std::max(int(seconds), 0);
        char text[16];
        snprintf(text, sizeof text, "%d:%02d", s / 60, s % 60);
        return text;
    }

    void click(Vec2 at) {
        for (const Button &b : buttons_) {
            if (!Box{b.x, b.y, b.w, 1}.contains(at)) continue;
            float k = clamp01((at.x - float(b.x)) / float(b.w));
            if (b.command == "seek") seek(k * l_.song.length);
            else if (b.command == "volume") setVolume(int(std::ceil(k * 10)) * 10);
            else l_.send(b.command);
            return;
        }
        cover_.shatter(at, s_.aspect);
    }

    void seek(float to) { l_.send("seek " + std::to_string(std::clamp(to, 0.f, l_.song.length))); }
    void setVolume(int v) { l_.send("volume " + std::to_string(std::clamp(v, 0, 100))); }

    bool key(unsigned char k) {
        switch (k) {
        case 'q': case 3: case 4: return false; // also ctrl-c and ctrl-d
        case ' ': l_.send("play"); break;
        case 'n': l_.send("next"); break;
        case 'p': l_.send("back"); break;
        case 's': l_.send("shuffle"); break;
        case 'r': l_.send("repeat"); break;
        case ',': seek(l_.position() - 5); break;
        case '.': seek(l_.position() + 5); break;
        case '+': case '=': setVolume(l_.volume + 5); break;
        case '-': setVolume(l_.volume - 5); break;
        case 'v': visual = Visuals::Kind((visual + 1) % Visuals::Count); break;
        case 'b': words_.large = !words_.large; break;
        }
        return true;
    }
};
