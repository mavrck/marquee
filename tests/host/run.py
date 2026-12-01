#!/usr/bin/env python3
"""Runs the firmware's desktop tests:

- check_previews: draws every preview in the configured marquee-templates checkout with
  the firmware's components, and checks every pixel matches what the previewer drew.
- status_test: API backoff, when to reset Wi-Fi or restart, what the status screen says,
  and the status screen drawn at every display size.
- clock_test: the clocks' time zones against this computer's.
- player_test: the playlist player against stand-ins for the clock, display and network,
  one process per scenario, including a soak test of hours of outages.

Both build with the template code configure.py copied into src/templates, desktop
stand-ins for Arduino, the ESP32 heap and Adafruit GFX's canvas (tests/host/stubs), and the
real ArduinoJson and Adafruit GFX fonts.

Run ./build.sh (or tools/configure.py) first. Libraries are found in the Arduino IDE's
libraries folder, or ARDUINOJSON_DIR / ADAFRUIT_GFX_DIR. Needs a C++17 compiler (CXX,
clang++ or g++). Python standard library only.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIBRARIES = Path.home() / "Documents" / "Arduino" / "libraries"


def env_file() -> dict[str, str]:
    path = ROOT / "build" / "build.env"
    if not path.exists():
        sys.exit("build/build.env not found: run ./build.sh or tools/configure.py first")
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line)


def library(var: str, folder: str, marker: str) -> Path:
    path = Path(os.environ[var]) if var in os.environ else LIBRARIES / folder
    if not (path / marker).exists():
        sys.exit(f"{folder} not found at {path} (set {var})")
    return path


def main() -> int:
    templates = Path(env_file()["TEMPLATES_DIR"])
    previews = sorted((templates / "previews").glob("*.json"))
    if not previews:
        sys.exit(f"no preview JSON in {templates / 'previews'}")
    compiler = os.environ.get("CXX") or shutil.which("clang++") or shutil.which("g++")
    if not compiler:
        sys.exit("no C++ compiler (set CXX)")
    arduinojson = library("ARDUINOJSON_DIR", "ArduinoJson", "src/ArduinoJson.h")
    gfx = library("ADAFRUIT_GFX_DIR", "Adafruit_GFX_Library", "glcdfont.c")

    out = ROOT / "build" / "host"
    out.mkdir(parents=True, exist_ok=True)
    flags = [compiler, "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
             "-I", str(ROOT / "tests/host/stubs"), "-I", str(gfx), "-I", str(arduinojson / "src"),
             "-I", str(ROOT / "src/templates")]
    shared = [*sorted((ROOT / "src/components").glob("*.cpp")), *sorted((ROOT / "src/assets").glob("*.cpp")),
              ROOT / "src/templates/mt_theme.cpp"]

    def build(name: str, sources: list[Path]) -> Path:
        binary = out / name
        subprocess.run([*flags, *map(str, sources), "-o", str(binary)], check=True)
        return binary

    failed = 0
    print("Previews drawn with the firmware's components:", flush=True)
    previews_check = build("check_previews", [ROOT / "tests/host/check_previews.cpp", *shared])
    failed += subprocess.run([str(previews_check), *map(str, previews)]).returncode != 0

    print("\nStatus and recovery:", flush=True)
    core = [ROOT / "src/core" / f for f in ("api_health.cpp", "problems.cpp", "recovery.cpp", "setup_screen.cpp", "status_screen.cpp")]
    status_test = build("status_test", [ROOT / "tests/host/status_test.cpp", *core, *shared])
    failed += subprocess.run([str(status_test)]).returncode != 0

    print("\nTime zones:", flush=True)
    clock_test = build("clock_test", [ROOT / "tests/host/clock_test.cpp", ROOT / "src/components/clock_time.cpp"])
    failed += subprocess.run([str(clock_test)]).returncode != 0

    print("\nThe player:", flush=True)
    player_test = build("player_test", [ROOT / "tests/host/player_test.cpp", ROOT / "src/player/player.cpp",
                                        ROOT / "src/player/model.cpp", *shared])
    names = subprocess.run([str(player_test), "--list"], capture_output=True, text=True, check=True).stdout.split()
    for name in names:
        failed += subprocess.run([str(player_test), name]).returncode != 0
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
