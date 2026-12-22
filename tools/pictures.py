"""Makes the pictures in the README from what the player really draws. The song is made up."""
import os, pathlib, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
from world import World

DOCS = ROOT / "docs"

with tempfile.TemporaryDirectory(dir="/tmp") as folder:
    world = World(folder + "/w", at=57.2)

    def make(job):
        name, cols, rows, frames, every, keys, cell = job
        film = world.film(name.replace(".", "-"), cols, rows, frames, every, keys)
        subprocess.run([ROOT / "build/film", film, DOCS / name, str(cell), str(60 / every)], check=True)

    jobs = [
        ("player.gif", 132, 44, 720, 5, "______vv", 7),
        ("small.png", 64, 18, 420, 1000, "", 12),
        ("tall.png", 44, 40, 420, 1000, "", 12),
    ]
    try:
        list(ThreadPoolExecutor().map(make, jobs))
    finally:
        world.close()
for f in sorted(DOCS.iterdir()):
    print(f"{f.name}: {f.stat().st_size / 1e6:.1f} MB")
