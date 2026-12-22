// The album cover. It arrives as a cloud of letters that find their places, and then the
// real picture takes over. On the beat, sparks leave its edge.
#pragma once
#include "glyphs.h"
#include "image.h"
#include "screen.h"

class Cover {
  public:
    explicit Cover(bool images) : images_(images) {}

    /// Another picture (the path without its ending), or none.
    void show(const std::string &path) {
        if (path == path_) return;
        path_ = path;
        scatter();
        image_.load(path + ".rgba");
        sent_ = false;
        compose();
        age_ = 0;
    }

    /// Another place or size. The letters stand in until the picture is back.
    void moveTo(Box box) {
        if (box == box_) return;
        box_ = box;
        compose();
        for (Letter &l : letters_) {
            l.at = l.home;
            l.delay = 0;
        }
        age_ = std::max(std::min(age_, SETTLED - .1f), 0.f);
    }

    /// Letters and sparks for this frame. The return value goes to the terminal directly.
    std::string draw(Screen &s, float dt, float beat, bool playing, Color a, Color b) {
        age_ += dt;
        std::string out;
        bool wanted = images_ && age_ > SETTLED && !image_.empty() && !box_.empty();
        if (wanted && !sent_) {
            out += kitty::sendFile(IMAGE, path_ + ".png");
            sent_ = true;
        }
        if (wanted && !(placed_ == box_)) {
            out += kitty::place(IMAGE, box_, -1);
            placed_ = box_;
        } else if (!wanted && !placed_.empty()) {
            out += kitty::hide(IMAGE);
            placed_ = {};
        }
        if (playing && beat > .08f && age_ > SETTLED) spark(beat, a, b);
        drawLoose(s, dt);
        drawLetters(s, dt, playing);
        return out;
    }

    /// Pushes the letters away from a point; they come back by themselves.
    void shatter(Vec2 at, float aspect) {
        if (!box_.contains(at)) return;
        age_ = 1.1f;
        for (Letter &l : letters_) {
            Vec2 d = l.at - at;
            d.y *= aspect;
            float far = length(d) + 1;
            l.speed = l.speed + Vec2{d.x, d.y / aspect} * (260 / (far * far + 12));
        }
    }

    void lost() { placed_ = {}; } // the terminal has cleared its pictures
    bool settled() const { return age_ > SETTLED && !image_.empty(); }

  private:
    static constexpr int IMAGE = 77;
    static constexpr float SETTLED = 1.75f; // seconds until every letter has arrived

    struct Letter {
        Vec2 at, home, speed;
        uint32_t glyph;
        Color color;
        float delay;
    };
    struct Loose { // a letter that has left the cover
        Vec2 at, speed;
        uint32_t glyph;
        Color color;
        float life;
    };

    bool images_, sent_ = false;
    std::string path_;
    Image image_;
    Box box_, placed_;
    float age_ = 0;
    std::vector<Letter> letters_;
    std::vector<Loose> loose_;

    void compose() {
        letters_.clear();
        if (image_.empty() || box_.empty()) return;
        for (int y = 0; y < box_.h; y++) {
            for (int x = 0; x < box_.w; x++) {
                std::array<float, 6> part;
                for (int k = 0; k < 6; k++) {
                    float u = (float(x) + .25f + .5f * float(k % 2)) / float(box_.w), v = (float(y) + (float(k / 2) + .5f) / 3) / float(box_.h);
                    part[size_t(k)] = std::pow(image_.at(u, v).luminance(), .6f);
                }
                uint32_t glyph = matchGlyph(part);
                if (glyph == ' ') continue;
                Color c = image_.at((float(x) + .5f) / float(box_.w), (float(y) + .5f) / float(box_.h));
                float bright = std::max(c.brightest(), .04f), angle = random01() * TAU, far = float(box_.w) * (.8f + 1.6f * random01());
                Vec2 home{float(box_.x + x) + .5f, float(box_.y + y) + .5f};
                Letter l;
                l.home = home;
                l.at = home + Vec2{std::cos(angle) * far, std::sin(angle) * far * .5f};
                l.glyph = glyph;
                l.color = c * ((.35f + .75f * std::pow(bright, .6f)) / bright); // letters are thin, so they need more light
                l.delay = .5f * noise(x, y) + .25f * float(y) / float(box_.h);
                letters_.push_back(l);
            }
        }
    }

    /// The old cover flies apart.
    void scatter() {
        Vec2 middle{float(box_.x) + float(box_.w) / 2, float(box_.y) + float(box_.h) / 2};
        for (const Letter &l : letters_) {
            Vec2 d = l.at - middle;
            float far = std::max(length({d.x, d.y * 2}), 1.f), push = 26 + 40 * random01();
            loose_.push_back({l.at, {d.x / far * push - d.y * 2.2f, (d.y / far * push + d.x * .5f) * .5f}, l.glyph, l.color, .7f + .8f * random01()});
        }
        letters_.clear();
    }

    void spark(float beat, Color a, Color b) {
        static const char GLYPHS[] = "*+.:'~oxz";
        for (int i = 0; i < int(beat * 40); i++) {
            float angle = random01() * TAU, c = std::cos(angle), s = std::sin(angle), edge = 1 / std::max(std::fabs(c), std::fabs(s));
            Vec2 at{float(box_.x) + float(box_.w) * (.5f + .51f * c * edge), float(box_.y) + float(box_.h) * (.5f + .52f * s * edge)};
            loose_.push_back({at, {c * (9 + 50 * beat * random01()), s * (5 + 25 * beat * random01())}, (unsigned char)GLYPHS[int(random01() * 8.99f)], mix(a, b, random01()), .45f + .8f * random01()});
        }
        if (loose_.size() > 6000) loose_.erase(loose_.begin(), loose_.end() - 6000);
    }

    void drawLoose(Screen &s, float dt) {
        std::erase_if(loose_, [&](Loose &l) { return (l.life -= dt) <= 0; });
        for (Loose &l : loose_) {
            l.at = l.at + l.speed * dt;
            l.speed = l.speed * std::exp(-dt * 1.1f) + Vec2{0, 9 * dt};
            if (!s.isEmpty(int(l.at.x), int(l.at.y))) continue;
            s.put(int(l.at.x), int(l.at.y), l.life > .2f ? l.glyph : '.', l.color * (.45f + .55f * clamp01(l.life * 2)));
        }
    }

    void drawLetters(Screen &s, float dt, bool playing) {
        for (Letter &l : letters_) {
            float moving = age_ - l.delay;
            if (moving < 0) continue;
            l.at = l.at + (l.home - l.at) * std::min(dt * (3 + moving * 9), 1.f) + l.speed * dt;
            l.speed = l.speed * std::exp(-dt * 5);
            bool home = std::fabs(l.at.x - l.home.x) + std::fabs(l.at.y - l.home.y) < .6f;
            if (home && !placed_.empty()) continue; // the real picture stands there
            s.put(int(l.at.x), int(l.at.y), l.glyph, l.color * (playing ? 1.f : .6f));
        }
    }
};
