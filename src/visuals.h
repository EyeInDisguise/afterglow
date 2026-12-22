// Three pictures of the sound: a mountain range, bars, and a ring around the cover.
#pragma once
#include "layout.h"
#include "link.h"
#include "screen.h"
#include <deque>

class Visuals {
  public:
    enum Kind { Ridges, Bars, Ring, Count };

    void draw(Kind kind, Screen &s, const Link &l, const Layout &at, float dt) {
        time_ += dt;
        if (kind == Ring && at.beside) return ring(s, l, at.cover, dt);
        if (at.stage.empty()) return;
        if (kind == Bars) bars(s, l, at.stage, dt);
        else ridges(s, l, at.stage);
    }

    /// One row, for windows without a stage.
    static void line(Screen &s, const Link &l, int x, int y, int width) {
        for (int i = 0; i < width; i += 2) {
            float u = float(i) / float(std::max(width, 1)), v = l.level(u * .9f);
            s.put(x + i, y, 0x2581u + uint32_t(clamp01(v) * 7.9f), mix(l.main, l.second, u) * (.40f + .7f * v));
        }
    }

  private:
    static constexpr int HISTORY = 26;
    static constexpr float STEP = .055f; // seconds between two ridges

    float time_ = 0, lastRidge_ = -1, spin_ = 0;
    int ridgesMade_ = 0;
    std::deque<std::vector<float>> history_; // the newest in front
    std::vector<float> peaks_;

    /// The last seconds of sound, moving away from you. Lines in front hide those behind.
    void ridges(Screen &s, const Link &l, Box stage) {
        size_t points = size_t(s.cols) * 2;
        if (!history_.empty() && history_[0].size() != points) history_.clear();
        if (history_.empty() || time_ - lastRidge_ > STEP) {
            std::vector<float> ridge(points);
            for (size_t i = 0; i < points; i++) {
                float side = std::fabs(float(i) / float(points) - .5f) * 2; // bass in the middle
                ridge[i] = l.level(side * .92f) * std::exp(-side * side * 5) * (.8f + .2f * noise(int(i), ridgesMade_));
            }
            history_.push_front(std::move(ridge));
            if (history_.size() > HISTORY) history_.pop_back();
            lastRidge_ = time_;
            ridgesMade_++;
        }

        float height = float(stage.h - 1), moved = clamp01((time_ - lastRidge_) / STEP);
        int every = std::max(1, int(std::ceil(HISTORY * 2.4f / std::max(1.f, height * .62f * 4)))); // too many lines would make a solid block
        std::vector<int> horizon(points, s.rows * 4);
        for (int k = 0; k < int(history_.size()); k++) {
            if ((ridgesMade_ - k) % every) continue;
            float depth = (float(k) + moved) / HISTORY, base = float(stage.bottom() - 1) - height * .62f * std::pow(depth, .8f), narrow = 1 - .34f * depth;
            Color c = mix(l.main, l.second, depth) * (1.05f - .85f * depth);
            int before = -1;
            for (size_t i = 0; i < points; i++) {
                float u = (float(i) / float(points) - .5f) / narrow + .5f;
                if (u < 0 || u >= 1) {
                    before = -1;
                    continue;
                }
                int y = int((base - history_[size_t(k)][size_t(u * float(points - 1))] * height * .46f) * 4);
                int from = before < 0 ? y : std::min(y, before), to = before < 0 ? y : std::max(y, before);
                if (from < to) to--;
                for (int q = from; q <= to; q++)
                    if (q < horizon[i]) s.dot(float(i) / 2 + .1f, float(q) / 4 + .05f, c);
                horizon[i] = std::min(horizon[i], from);
                before = y;
            }
        }
    }

    void bars(Screen &s, const Link &l, Box stage, float dt) {
        int count = std::max(1, (s.cols - 8) / 3), top = std::max(stage.y + 3, stage.bottom() - 11), height = stage.bottom() - top;
        peaks_.resize(size_t(count), 0);
        for (int i = 0; i < count; i++) {
            float u = float(i) / float(count), v = l.level(u) * float(height);
            float &peak = peaks_[size_t(i)];
            peak = std::max(peak - dt * 9, v); // a cap that falls slowly
            Color c = mix(l.main, l.second, u);
            for (int y = 0; y < height && v > float(y); y++) {
                uint32_t block = v - float(y) >= 1 ? 0x2588 : 0x2581u + uint32_t((v - float(y)) * 7.9f);
                for (int x = 0; x < 2; x++) s.put(4 + i * 3 + x, stage.bottom() - 1 - y, block, c * (.35f + .65f * float(y + 1) / float(height)));
            }
            if (peak > .4f)
                for (int x = 0; x < 4; x++) s.dot(float(4 + i * 3) + float(x) * .5f + .1f, float(stage.bottom()) - peak - .2f, INK);
        }
    }

    void ring(Screen &s, const Link &l, Box cover, float dt) {
        spin_ = std::fmod(spin_ + dt * (.10f + l.bass() * .9f), TAU);
        Vec2 middle{float(cover.x) + float(cover.w) / 2, float(cover.y) + float(cover.h) / 2};
        for (int i = 0; i < 220; i++) {
            float angle = float(i) * TAU / 220, c = std::cos(angle), d = std::sin(angle), u = std::fabs(std::fmod(angle + spin_, TAU) / (TAU / 2) - 1);
            float corner = 1 / std::pow(std::pow(std::fabs(c), 5.f) + std::pow(std::fabs(d), 5.f), .2f); // follows the square of the cover
            float inner = float(cover.h) * .55f * corner, outer = inner + .4f + l.level(u * .95f) * float(cover.h) * .3f;
            for (float r = inner; r < outer; r += .22f)
                s.dot(middle.x + c * r * s.aspect, middle.y + d * r, mix(l.main, l.second, u) * (.35f + .65f * (r - inner) / (outer - inner)));
        }
    }
};
