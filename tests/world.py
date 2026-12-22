"""A made-up song for tests and for the pictures in the README: no Spotify, no internet."""
import math, os, pathlib, signal, socket, struct, subprocess, time, zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
PLAYER = ROOT / "build/afterglow"
HELPER = ROOT / "build/AfterglowHelper.app/Contents/MacOS/afterglow-helper"

SONG = dict(id="spotify:track:test", title="Last Light", artist="The Quiet Engines", album="Low Season", seconds=214, at=61.0, state="playing")
LYRICS = """[00:52.00]The ferry lights are counting one by one
[00:56.20]and every wave is wearing the last of the sun
[01:01.00]<01:01.00>Stay <01:01.50>till <01:01.80>the <01:02.00>water <01:02.60>turns <01:03.10>to <01:03.40>gold<01:04.40>
[01:05.00]<01:05.00>we <01:05.30>have <01:05.60>nowhere <01:06.30>to <01:06.60>be<01:07.60>
[01:08.40]Leave the engine running, leave the radio low
[01:12.60]Tin roofs are humming what the tide already knows
[01:17.00]
[01:20.00]Stay till the water turns to gold
[01:24.00]we have nowhere to be
"""


def cover(path, size=320):
    """A sun going down behind the sea, painted pixel by pixel."""
    def mix(a, b, t):
        t = min(max(t, 0), 1)
        return [x + (y - x) * t for x, y in zip(a, b)]

    night, rose, gold, sea = (24, 30, 62), (214, 84, 92), (255, 196, 110), (14, 34, 58)
    horizon, sun = .62, (.5, .50, .17)
    rows = bytearray()
    for j in range(size):
        rows.append(0)
        v = j / size
        for i in range(size):
            u = i / size
            if v < horizon:
                k = v / horizon
                c = mix(night, rose, k * 1.35) if k < .74 else mix(rose, gold, (k - .74) * 3.4)
                rim = math.hypot(u - sun[0], v - sun[1]) - sun[2]
                c = mix(mix(c, gold, .55 * math.exp(-max(rim, 0) * 9)), (255, 226, 160), .5 - rim * size / 2)
            else:
                depth = (v - horizon) / (1 - horizon)
                wave = math.sin(v * v * 210 + math.sin(u * 9 + depth * 5) * 1.6)
                shine = math.exp(-((u - .5) / (.10 + .20 * depth)) ** 2) * (.55 + .45 * wave)
                c = mix(mix((92, 58, 84), sea, depth * 1.6), gold, shine * (1 - .55 * depth))
            hill = horizon - .055 * max(0, math.sin(u * 5.2 + 4.1)) - .02 * max(0, math.sin(u * 13))
            if v < horizon:
                c = mix(c, (30, 26, 48), .5 + (v - hill) * size)
            rows += bytes(int(x) for x in c)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))


class World:
    """A folder with the song, and a helper that thinks this is Spotify."""

    def __init__(self, folder, **changes):
        self.folder = pathlib.Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        s = SONG | changes
        picture, words = self.folder / "cover.png", self.folder / "words.lrc"
        if not picture.exists():
            cover(picture)
        words.write_text(changes.get("lyrics", LYRICS))
        (self.folder / "song").write_text("\n".join(str(x) for x in (s["id"], s["title"], s["artist"], s["album"], s["seconds"] * 1000, s["at"], s["state"], picture, words)))
        self.env = os.environ | {"AFTERGLOW_HOME": str(self.folder)}
        self.log = open(self.folder / "log", "w+")
        self.helper = subprocess.Popen([HELPER], env=self.env, stdout=self.log, stderr=self.log)
        for _ in range(100):
            try:
                self.connect().close()
                break
            except OSError:
                time.sleep(.05)

    def connect(self):
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(5)
        s.connect(str(self.folder / "socket"))
        return s

    def film(self, name, cols, rows, frames=150, every=1000, keys="", player=PLAYER):
        out = self.folder / name
        out.mkdir(exist_ok=True)
        subprocess.run([player, "--film", out, *map(str, (frames, every, cols, rows)), keys], env=self.env, check=True, timeout=60)
        return out

    def close(self):
        self.helper.send_signal(signal.SIGTERM)
        self.helper.wait(5)
        self.log.close()


def text_of(folder, cols):
    """The last frame of a film as lines of text."""
    data = sorted(folder.glob("*.cells"))[-1].read_bytes()
    glyphs = [chr(g) if g else "" for g, _ in struct.iter_unpack("II", data)]
    return ["".join(glyphs[i:i + cols]) for i in range(0, len(glyphs), cols)]
