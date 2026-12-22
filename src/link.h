// The connection to the helper app, and everything it has said, always up to date.
// It speaks in lines of fields separated by tabs. helper/main.swift lists them.
#pragma once
#include "lyrics.h"
#include "terminal.h"
#include <cstring>
#include <fstream>
#include <iterator>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>

extern char **environ;

struct Song {
    std::string id, title, artist, album;
    float length = 0;
    bool playing = false, stopped = true;
};

class Link {
  public:
    static constexpr int BANDS = 32;
    enum class Lyrics { Unknown, None, Found };

    Song song;
    std::string cover; // <cover>.png is the picture, <cover>.rgba a small copy
    Color main{.91f, .73f, .42f}, second{.96f, .40f, .43f}; // the colours of the cover
    Lyrics lyricsState = Lyrics::Unknown;
    std::vector<Line> lyrics;
    int volume = -1;
    bool shuffle = false, repeat = false;
    bool notAllowed = false; // macOS does not let the helper control Spotify
    bool noSound = false;    // ... or hear it
    float bands[BANDS] = {}; // how loud, from bass to treble

    ~Link() { drop(); }
    bool connected() const { return fd_ >= 0; }
    float position() const {
        float p = at_ + (song.playing ? float(unixTime() - asOf_) : 0.f);
        return std::clamp(p, 0.f, std::max(song.length, 0.f));
    }
    float bass() const { return (bands[1] + bands[2] + bands[3] + bands[4]) / 4; }

    /// The loudness at x, from 0 (bass) to 1 (treble), smooth between the bands.
    float level(float x) const {
        x = clamp01(x) * (BANDS - 1.001f);
        int i = int(x);
        float f = x - float(i);
        return mix(bands[i], bands[i + 1], f * f * (3 - 2 * f));
    }

    void send(const std::string &command) {
        std::string line = command + "\n";
        if (fd_ >= 0 && ::write(fd_, line.data(), line.size()) < 0) drop();
    }

    /// Takes in what has arrived. Call it once a frame.
    void update() {
        if (fd_ < 0) connect();
        if (fd_ < 0) return;
        pollfd p{fd_, POLLIN, 0};
        char buffer[16384];
        while (poll(&p, 1, 0) > 0) {
            ssize_t n = read(fd_, buffer, sizeof buffer);
            if (n <= 0) return drop();
            input_.append(buffer, size_t(n));
        }
        size_t from = 0, end;
        while ((end = input_.find('\n', from)) != std::string::npos) {
            take(input_.substr(from, end - from));
            from = end + 1;
        }
        input_.erase(0, from);
    }

  private:
    int fd_ = -1;
    std::string input_;
    float at_ = 0;
    double asOf_ = 0, tried_ = 0, launched_ = 0;

    static std::string folder() {
        if (const char *test = getenv("AFTERGLOW_HOME")) return test;
        const char *home = getenv("HOME");
        return std::string(home ? home : "") + "/.cache/afterglow";
    }

    void drop() {
        if (fd_ >= 0) close(fd_);
        fd_ = -1;
        input_.clear();
        std::fill(std::begin(bands), std::end(bands), 0.f);
    }

    void connect() {
        if (unixTime() - tried_ < .3) return;
        tried_ = unixTime();
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::string path = folder() + "/socket";
        if (path.size() >= sizeof a.sun_path) return;
        std::strcpy(a.sun_path, path.c_str());
        fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
        if (::connect(fd_, reinterpret_cast<sockaddr *>(&a), sizeof a)) {
            drop();
            return launch();
        }
        int on = 1;
        setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        send("sound on");
        send("lyrics on");
    }

    /// Starts the helper. It has to be an app, started by the system: macOS lets only an
    /// app that says why listen to another one.
    void launch() {
        if (getenv("AFTERGLOW_HOME") || unixTime() - launched_ < 8) return;
        launched_ = unixTime();
        char raw[4096], real[PATH_MAX];
        uint32_t size = sizeof raw;
        if (_NSGetExecutablePath(raw, &size) || !realpath(raw, real)) return;
        std::string here(real);
        here = here.substr(0, here.rfind('/'));
        for (const char *place : {"/AfterglowHelper.app", "/../libexec/afterglow/AfterglowHelper.app"}) {
            std::string app = here + place;
            if (access(app.c_str(), F_OK)) continue;
            const char *args[] = {"open", "-g", "-j", app.c_str(), nullptr};
            pid_t pid;
            if (!posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, const_cast<char **>(args), environ)) waitpid(pid, nullptr, 0);
            return;
        }
    }

    static float number(const std::string &s) { return s.empty() ? 0 : std::strtof(s.c_str(), nullptr); }
    static Color hex(const std::string &s) {
        auto v = unsigned(std::strtoul(s.c_str(), nullptr, 16));
        return {float(v >> 16 & 255) / 255, float(v >> 8 & 255) / 255, float(v & 255) / 255};
    }

    void take(const std::string &line) {
        std::vector<std::string> f(1);
        for (char c : line) {
            if (c == '\t') f.emplace_back();
            else f.back() += c;
        }
        f.resize(std::max(f.size(), size_t(8)));
        const std::string &what = f[0];
        if (what == "song") {
            if (f[1] != song.id) {
                lyrics.clear();
                lyricsState = Lyrics::Unknown;
            }
            song = {f[1], f[2], f[3], f[4], number(f[5]), f[6] == "playing", f[6] == "stopped"};
        } else if (what == "time") {
            at_ = number(f[1]);
            asOf_ = std::strtod(f[2].c_str(), nullptr);
        } else if (what == "mode") {
            volume = int(number(f[1]));
            shuffle = f[2] == "1";
            repeat = f[3] == "1";
        } else if (what == "cover") {
            cover = f[1];
            main = hex(f[2]);
            second = hex(f[3]);
        } else if (what == "lyrics") {
            lyrics.clear();
            lyricsState = f[1] == "none" ? Lyrics::None : f[1].empty() ? Lyrics::Unknown : Lyrics::Found;
            if (lyricsState == Lyrics::Found) {
                std::ifstream file(f[1], std::ios::binary);
                lyrics = readLyrics(std::string(std::istreambuf_iterator<char>(file), {}));
            }
        } else if (what == "sound") {
            for (size_t i = 0; i < BANDS && i * 2 + 1 < f[1].size(); i++)
                bands[i] = float(std::strtoul(f[1].substr(i * 2, 2).c_str(), nullptr, 16)) / 255;
        } else if (what == "blocked") {
            notAllowed = f[1] == "1";
        } else if (what == "deaf") {
            noSound = f[1] == "1";
        }
    }
};
