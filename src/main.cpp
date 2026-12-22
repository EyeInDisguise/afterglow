// afterglow: what Spotify plays, over the whole terminal.
#include "player.h"
#include <clocale>
#include <cstdint>
#include <iostream>

static const char *HELP = R"(afterglow: what Spotify plays, over the whole terminal

  space    play or pause          v        another picture of the sound
  n p      next, back             b        large or small lyrics
  , .      five seconds           s r      shuffle, repeat
  + -      volume                 q        leave

The mouse works too: the buttons, the bar, the volume, and the cover.
)";

/// Without a terminal, for tests and the pictures in the README: draws frames at a fixed
/// pace and saves them. tools/film.swift turns them into a picture.
static int film(const std::string &folder, int frames, int every, int cols, int rows, const std::string &keys) {
    Screen screen;
    screen.resize(cols, rows);
    screen.aspect = 40.f / 18;
    Link link;
    Player player(screen, link, true);
    size_t nextKey = 0;
    for (int i = 0; i < frames; i++) {
        double began = unixTime();
        link.update();
        if (i % 60 == 59 && nextKey < keys.size() && keys[nextKey++] != '_') player.handle({Event::Key, (unsigned char)keys[nextKey - 1]});
        screen.clear();
        player.step(1 / 60.f);
        screen.mergeDots();
        screen.flush();
        if (i % every == every - 1 || i == frames - 1) {
            char name[32];
            snprintf(name, sizeof name, "/%04d", i / every);
            std::ofstream(folder + name + ".cells", std::ios::binary).write(reinterpret_cast<const char *>(screen.cells.data()), std::streamsize(screen.cells.size() * sizeof(Cell)));
            const Halo::Placing &h = player.halo().shown();
            const Box &c = player.layout().cover;
            Color night = player.night();
            std::ofstream info(folder + name + ".txt");
            info << cols << ' ' << rows << ' ' << night.r << ' ' << night.g << ' ' << night.b << '\n';
            info << c.x << ' ' << c.y << ' ' << c.w << ' ' << c.h << ' ' << player.cover().settled() << ' ' << link.cover << ".png\n";
            info << h.cells.x << ' ' << h.cells.y << ' ' << h.cells.w << ' ' << h.cells.h << ' ' << h.part.x << ' ' << h.part.y << ' ' << h.part.w << ' ' << h.part.h << '\n';
            if (h.level) {
                auto px = player.halo().pixels(player.lightColor(), h.level);
                std::ofstream(folder + name + ".halo", std::ios::binary).write(reinterpret_cast<const char *>(px.data()), std::streamsize(px.size()));
            }
        }
        double left = 1 / 60. - (unixTime() - began);
        if (left > 0) usleep(useconds_t(left * 1e6));
    }
    return 0;
}

int main(int argc, char **argv) {
    std::setlocale(LC_CTYPE, "en_US.UTF-8");
    std::string first = argc > 1 ? argv[1] : "";
    if (first == "-h" || first == "--help") {
        std::cout << HELP;
        return 0;
    }
    if (first == "--film" && argc >= 7) return film(argv[2], std::atoi(argv[3]), std::max(1, std::atoi(argv[4])), std::clamp(std::atoi(argv[5]), 1, 500), std::clamp(std::atoi(argv[6]), 1, 300), argc > 7 ? argv[7] : "");
    if (!first.empty()) {
        std::cerr << "afterglow: unknown option " << first << " (afterglow --help)\n";
        return 1;
    }

    Terminal terminal;
    if (!terminal.open()) {
        std::cerr << "afterglow: this needs a terminal\n";
        return 1;
    }
    Screen screen;
    auto fit = [&] {
        Terminal::Size size = Terminal::size();
        screen.resize(size.cols, size.rows);
        screen.aspect = size.cellH / size.cellW;
    };
    fit();
    Link link;
    Player player(screen, link, terminal.supportsImages());

    double last = unixTime();
    while (!Terminal::shouldStop()) {
        double began = unixTime();
        if (Terminal::wasResized()) {
            fit();
            Terminal::write("\x1b_Ga=d,d=a,q=2\x1b\\\x1b[2J");
            player.redraw();
        }
        bool leave = false;
        for (const Event &e : terminal.events()) leave |= !player.handle(e);
        if (leave) break;

        link.update();
        screen.clear();
        std::string extra = player.step(float(std::clamp(began - last, .001, .05)));
        last = began;
        screen.mergeDots();
        Terminal::write("\x1b[?2026h" + extra + screen.flush() + "\x1b[?2026l"); // shown all at once
        double left = 1 / 60. - (unixTime() - began);
        if (left > 0) usleep(useconds_t(left * 1e6));
    }
    return 0; // Terminal::close runs at exit
}
