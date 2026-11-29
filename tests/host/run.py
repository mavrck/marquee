#!/usr/bin/env python3
"""Checks the firmware's components draw exactly what marquee-templates' previews show.

Builds tests/host/check_previews.cpp with the components (src/components), the template
code configure.py copied into src/templates, a desktop stand-in for Adafruit GFX's canvas,
and the real ArduinoJson and Adafruit GFX fonts; then runs it on every preview JSON in the
configured marquee-templates checkout.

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
    binary = out / "check_previews"
    sources = [ROOT / "tests/host/check_previews.cpp", *sorted((ROOT / "src/components").glob("*.cpp")),
               ROOT / "src/templates/mt_theme.cpp"]
    subprocess.run(
        [compiler, "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
         "-I", str(ROOT / "tests/host/stubs"), "-I", str(gfx), "-I", str(arduinojson / "src"),
         "-I", str(ROOT / "src/templates"), *map(str, sources), "-o", str(binary)],
        check=True,
    )
    return subprocess.run([str(binary), *map(str, previews)]).returncode


if __name__ == "__main__":
    sys.exit(main())
