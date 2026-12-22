"""Runs the real programs with a made-up song: the helper, the player in many window sizes,
and the player in a terminal. `make test` builds what it needs."""
import concurrent.futures, fcntl, os, pathlib, pty, select, signal, struct, subprocess, sys, tempfile, termios, time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from world import PLAYER, ROOT, World, text_of

failures = 0


def check(name, ok, detail=""):
    global failures
    failures += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}{'' if ok else f': {detail}'}\n", end="")


def read_until(s, wanted, seconds=5):
    data, end = b"", time.time() + seconds
    while wanted not in data and time.time() < end:
        data += s.recv(65536)
    return data


def helper(w):
    s = w.connect()
    hello = read_until(s, b"blocked\t").decode()
    check("the helper says what plays", "song\tspotify:track:test\tLast Light\tThe Quiet Engines\tLow Season\t214.0\tplaying" in hello, hello)
    colors = [l.split("\t")[2:] for l in hello.splitlines() if l.startswith("cover")][0]
    check("the colours of the cover are readable on black", all(max(int(c[i:i + 2], 16) for i in (0, 2, 4)) > 200 for c in colors), colors)
    s.sendall(b"sound on\n")
    line = read_until(s, b"\n")
    check("the sound comes in 32 bands", any(len(l) == 6 + 64 for l in (line + read_until(s, b"sound\t")).split(b"\n")), line)
    s.sendall(b"seek 100\nvolume 300\nvolume nonsense\nseek nan\nrm -rf\nnext\n")
    data = read_until(s, b"mode\t").decode()
    check("seeking moves the time at once", "time\t100.0" in data, data)
    check("the volume stays within 100", "mode\t100\t" in data, data)
    s.close()
    time.sleep(.2)
    said = (w.folder / "log").read_text().splitlines()
    check("only real commands reach Spotify", said[-3:] == ["spotify: set player position to 100.00", "spotify: set sound volume to 100", "spotify: next track"], said)


def odd_text(folder):
    w = World(folder / "odd", title="\x1b]0;gotcha\x07<b>\u202eevil\x9b31m", artist="", album="日本語のとても長いアルバムの名前がここにあります", lyrics="[00:58.00]" + "very" * 60 + "\n[00:59.00]日本語の歌詞 <00:61.00>😀\x1b[2J")
    try:
        out = "\n".join(text_of(w.film("odd-film", 90, 30, 20, player=ROOT / "build/afterglow-checked"), 90))
        check("nothing in a title can steer the terminal", "\x1b" not in out and "\x9b" not in out and "\u202e" not in out)
    finally:
        w.close()


def sizes(w):
    def one(size):
        cols, rows = size
        out = w.film(f"{cols}x{rows}", cols, rows, 130, player=ROOT / "build/afterglow-checked", keys="v")
        x, y, width, height = map(int, sorted(out.glob("*.txt"))[-1].read_text().splitlines()[1].split()[:4])
        inside = x >= 0 and y >= 0 and x + width <= cols and y + height <= rows and width > 0 and height > 0
        square = height < 3 or abs(width / height / (40 / 18) - 1) < .2
        text = "\n".join(text_of(out, cols))
        return size, inside and square, (x, y, width, height), "Quiet" in text or cols < 24 or rows < 12

    all_sizes = [(1, 1), (3, 2), (10, 3), (16, 5), (24, 12), (30, 60), (44, 40), (60, 14), (80, 10), (80, 24), (100, 30), (130, 40), (200, 12), (220, 60), (400, 110)]
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for (cols, rows), fits, box, named in pool.map(one, all_sizes):
            check(f"{cols}x{rows}: the cover is square and fits", fits, box)
            check(f"{cols}x{rows}: the artist is there if there is room", named)


def terminal(w, images):
    """In a pseudo terminal that answers like a real one."""
    pid, fd = pty.fork()
    if not pid:
        time.sleep(.1)
        os.execve(PLAYER, [str(PLAYER)], w.env)
    out = b""

    def size(cols, rows):
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("4H", rows, cols, cols * 9, rows * 20))

    def read(seconds, until=None):
        nonlocal out
        new, end = b"", time.time() + seconds
        while time.time() < end:
            if select.select([fd], [], [], .02)[0]:
                try:
                    data = os.read(fd, 65536)
                except OSError:
                    break
                if not data:
                    break
                if b"\x1b[c" in data:
                    os.write(fd, (b"\x1b_Gi=31;OK\x1b\\" if images else b"") + b"\x1b[?62;c")
                new += data
                if until and until in new:
                    break
        out += new
        return new

    size(130, 40)
    first = read(10, b"i=77") if images else read(2.6)
    kind = "with pictures" if images else "without pictures"
    check(f"{kind}: the real cover appears only where it can", (b"i=77" in first) == images)
    check(f"{kind}: the light appears only where it can", (b"i=101,s=80" in first) == images)
    before = len(out)
    read(1)
    rate = (len(out) - before) / 1024
    check(f"{kind}: a second takes less than 400 KB", rate < 400, f"{rate:.0f} KB")
    if images:
        size(60, 20)
        os.kill(pid, signal.SIGWINCH)
        check("another size puts the cover somewhere else", b"i=77" in read(5, b"i=77"))
        os.write(fd, b"\x1b[<0;30;19M\x1b[<0;30;19m")  # a click on the bar
        os.write(fd, b" ")
        read(.4)
        said = (w.folder / "log").read_text()
        check("a click on the bar seeks", "set player position" in said, said[-300:])
        check("space plays or pauses", said.strip().endswith("playpause"), said[-300:])
        os.write(fd, b"q")
    else:
        os.write(fd, b"\x1b")
    read(.6)
    done, status = os.waitpid(pid, os.WNOHANG)
    if not done:
        os.kill(pid, signal.SIGKILL)
        os.waitpid(pid, 0)
    check(f"{kind}: leaves and puts the terminal back", done and status == 0 and out.rstrip().endswith(b"\x1b[?1049l") and b"\x1b[?25h" in out[-80:])
    os.close(fd)


with tempfile.TemporaryDirectory(dir="/tmp") as folder:
    folder = pathlib.Path(folder)
    parts = {"helper": helper, "sizes": sizes, "pictures": lambda w: terminal(w, True), "letters": lambda w: terminal(w, False)}
    worlds = [World(folder / name) for name in parts]
    try:
        with concurrent.futures.ThreadPoolExecutor() as pool:  # they do not depend on each other
            jobs = [pool.submit(part, w) for part, w in zip(parts.values(), worlds)] + [pool.submit(odd_text, folder)]
        for job in jobs:
            job.result()
    finally:
        for w in worlds:
            w.close()
    nowhere = subprocess.run([PLAYER], stdin=subprocess.DEVNULL, capture_output=True, text=True)
    check("without a terminal it says so", nowhere.returncode == 1 and "terminal" in nowhere.stderr)
sys.exit(bool(failures))
