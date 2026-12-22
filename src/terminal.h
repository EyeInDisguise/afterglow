// The terminal: raw mode, keys and mouse, and putting everything back at the end.
#pragma once
#include "base.h"
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

struct Event {
    enum Type { Key, Up, Down, Right, Left, Escape, Move, Click, WheelUp, WheelDown } type;
    unsigned char key = 0; // for Key
    Vec2 at{};             // for the mouse, in cells
};

class Terminal {
  public:
    /// Returns false when this is not a terminal.
    bool open() {
        if (!isatty(0) || !isatty(1) || tcgetattr(0, &saved())) return false;
        termios t = saved();
        cfmakeraw(&t);
        t.c_oflag |= OPOST;
        tcsetattr(0, TCSANOW, &t);
        isOpen() = true;
        std::atexit(close);
        for (int s : {SIGINT, SIGTERM, SIGHUP}) std::signal(s, [](int) { stopped() = 1; });
        std::signal(SIGWINCH, [](int) { resizedFlag() = 1; });
        write("\x1b[?1049h\x1b[?25l\x1b[2J\x1b[?1003h\x1b[?1006h"); // other screen, no cursor, the mouse
        return true;
    }

    /// Puts back everything open() and the program changed. Safe to call twice.
    static void close() {
        if (!isOpen()) return;
        isOpen() = false;
        write("\x1b_Ga=d,d=A,q=2\x1b\\\x1b[?1003l\x1b[?1006l\x1b[0m\x1b[?25h\x1b]111\a\x1b[?1049l");
        tcsetattr(0, TCSANOW, &saved());
    }

    static bool shouldStop() { return stopped(); }
    static bool wasResized() {
        bool r = resizedFlag();
        resizedFlag() = 0;
        return r;
    }

    static void write(const std::string &s) {
        const char *p = s.data();
        size_t left = s.size();
        while (left) {
            ssize_t n = ::write(1, p, left);
            if (n < 0 && errno != EINTR && errno != EAGAIN) return;
            if (n <= 0) continue;
            p += n;
            left -= size_t(n);
        }
    }

    struct Size {
        int cols = 80, rows = 24;
        float cellW = 9, cellH = 18;
    };
    static Size size() {
        Size s;
        winsize w{};
        if (ioctl(1, TIOCGWINSZ, &w) || !w.ws_col || !w.ws_row) return s;
        s.cols = w.ws_col;
        s.rows = w.ws_row;
        if (w.ws_xpixel && w.ws_ypixel) {
            s.cellW = float(w.ws_xpixel) / w.ws_col;
            s.cellH = float(w.ws_ypixel) / w.ws_row;
        }
        return s;
    }

    /// Can it show pictures (the kitty graphics protocol)? Every terminal answers the
    /// second question, so a missing first answer means no.
    bool supportsImages() {
        write("\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\\x1b[c");
        std::string answer;
        for (double end = unixTime() + .5; unixTime() < end;) {
            readInto(answer, 20);
            size_t e = answer.find("\x1b[?");
            if (e != std::string::npos && answer.find('c', e) != std::string::npos) break;
        }
        return answer.find("\x1b_Gi=31;OK") != std::string::npos;
    }

    /// Everything that was pressed or moved since the last time.
    std::vector<Event> events() {
        std::vector<Event> out;
        if (!readInto(input_, 0)) stopped() = 1;
        size_t i = 0;
        while (i < input_.size()) {
            size_t used = parse(i, out);
            if (!used) break; // the rest of a sequence is still on its way
            i += used;
        }
        input_.erase(0, i);
        return out;
    }

  private:
    std::string input_;

    // Functions with a static inside, because signal handlers and atexit take no object.
    static termios &saved() { static termios t; return t; }
    static bool &isOpen() { static bool b = false; return b; }
    static volatile sig_atomic_t &stopped() { static volatile sig_atomic_t v = 0; return v; }
    static volatile sig_atomic_t &resizedFlag() { static volatile sig_atomic_t v = 0; return v; }

    /// Returns false when the terminal is gone.
    static bool readInto(std::string &s, int wait) {
        pollfd p{0, POLLIN, 0};
        char buffer[4096];
        while (poll(&p, 1, wait) > 0) {
            ssize_t n = read(0, buffer, sizeof buffer);
            if (n <= 0) return false;
            s.append(buffer, size_t(n));
            wait = 0;
        }
        return true;
    }

    /// Reads one event at position i. Returns the bytes it took, 0 for "not complete".
    size_t parse(size_t i, std::vector<Event> &out) {
        if (input_[i] != '\x1b') {
            out.push_back({Event::Key, (unsigned char)input_[i]});
            return 1;
        }
        if (input_.size() - i < 3) { // the Esc key, or the start of something longer?
            size_t before = input_.size();
            readInto(input_, 25);
            if (input_.size() == before) {
                out.push_back({Event::Escape});
                return input_.size() - i;
            }
        }
        if (input_[i + 1] == '_' || input_[i + 1] == ']') { // an answer from the terminal
            size_t end = input_.find("\x1b\\", i);
            return end == std::string::npos ? 0 : end + 2 - i;
        }
        if (input_[i + 1] != '[') return 2;
        size_t e = i + 2;
        while (e < input_.size() && (input_[e] < '@' || input_[e] > '~')) e++;
        if (e >= input_.size()) return 0;
        int button = 0, x = 0, y = 0;
        if (sscanf(input_.c_str() + i, "\x1b[<%d;%d;%d", &button, &x, &y) == 3) {
            Vec2 at{float(x) - .5f, float(y) - .5f};
            bool pressed = input_[e] == 'M';
            if (button == 64) out.push_back({Event::WheelUp, 0, at});
            else if (button == 65) out.push_back({Event::WheelDown, 0, at});
            else out.push_back({!(button & 32) && pressed ? Event::Click : Event::Move, 0, at});
        } else if (input_[e] >= 'A' && input_[e] <= 'D') {
            out.push_back({Event::Type(Event::Up + (input_[e] - 'A'))});
        }
        return e + 1 - i;
    }
};
