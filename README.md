# afterglow

What Spotify plays, over your whole terminal: the cover, lyrics that light up word by word, and the sound itself.

![afterglow playing a song](docs/player.gif)

It is a C++ program that draws 60 frames a second out of characters, with no libraries besides what macOS has. It fits any window, from a full screen down to a corner of it.

| | |
|---|---|
| ![in a small window](docs/small.png) | ![in a tall window](docs/tall.png) |

The song, cover and lyrics in these pictures are made up.

## Install

You need a Mac with macOS 14.4 or later, the Spotify app, and the Xcode command line tools (`xcode-select --install`).

```sh
make
make install      # into ~/.local; for another place: make install PREFIX=/usr/local
afterglow
```

`~/.local/bin` has to be in your `PATH`. The cover shows as a real picture in Ghostty, kitty and WezTerm. Other terminals with 24-bit colour draw it with letters.

macOS asks for two things the first time. Without the first there is no song, and without the second there is no picture of the sound.

- **Automation**: to read the song from Spotify and to press play or next.
- **System audio recording**: to hear Spotify, and only Spotify. Nothing is recorded.

After you build it again, macOS may ask again.

## Keys

| Key | |
|---|---|
| `space` | play or pause |
| `n` `p` or arrows | next, back |
| `,` `.` | five seconds back, forward |
| `+` `-` or the wheel | volume |
| `v` | mountains, bars, or a ring around the cover |
| `b` | large or small lyrics |
| `s` `r` | shuffle, repeat |
| `q` | leave |

You can click the buttons, the bar and the volume. Clicking the cover breaks it.

## How it works

There are two programs, and they talk over a local socket.

**The helper** (`helper/`, Swift) is an app without a window. macOS only lets an app that says why listen to another app. It starts with the player and leaves a minute after the last one closes.

- Spotify announces every song change to the whole Mac, so nothing has to keep asking. Buttons go through AppleScript.
- A Core Audio process tap hears Spotify alone. An FFT turns that into 32 bands, spaced the way ears hear, 60 times a second.
- The two main colours of the cover are its strongest hue and the strongest one that is clearly different.

**The player** (`src/`, C++20) draws. Good places to start reading:

- `screen.h` keeps the last frame and sends only the cells that changed.
- `glyphs.h` turns the cover into letters. It compares the shape of each letter with the picture, not just its brightness, so edges stay sharp.
- `text.h` draws large letters with block characters that split a cell into 2 by 3 parts.
- `image.h` makes the light around the cover: twelve small pictures sent once, and then a few bytes per frame to switch between them with the bass.
- `visuals.h` draws the mountains with Braille dots, where near ridges hide far ones.

## Privacy

There is no account, no key and no tracking. The title, artist, album and length of a song go to [lrclib.net](https://lrclib.net), a free collection of lyrics, and covers come from Spotify's image server. Both are saved in `~/.cache/afterglow`. Nothing else leaves your Mac.

## Tests

`make test` runs both programs with a made-up song, in fifteen window sizes and in a pseudo terminal, with memory checks on. It needs neither Spotify nor the internet. `make pictures` makes the pictures above from the program's real output.

## Licence

MIT. Not made or supported by Spotify.
