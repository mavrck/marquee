#!/usr/bin/env python3
"""Prepares a build: reads marquee.config.toml and secrets.toml, writes the headers the
sketch includes, and brings in the template code from marquee-templates.

    src/generated/config.h     the build's settings (cfg::)
    src/generated/secrets.h    Wi-Fi and the device token (secrets::)
    src/templates/             marquee-templates' generated C++ and the chosen theme
    build/build.env            values build.sh and the tests need (FQBN, LCD_DIV, TEMPLATES_DIR)

Needs only Python 3.11+ (tomllib) and git. build.sh runs it before every compile.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

BOARDS = {
    "matrixportal_s3": {
        "fqbn": "esp32:esp32:adafruit_matrixportal_esp32s3",
        "pins": {
            "r1": 42, "g1": 41, "b1": 40, "r2": 38, "g2": 39, "b2": 37,
            "a": 45, "b": 36, "c": 48, "d": 35, "e": 21, "lat": 47, "oe": 14, "clk": 2,
        },
        "button_up": 6, "button_down": 7, "neopixel": 4, "led": 13,
    },
}
PIN_ORDER = ["r1", "g1", "b1", "r2", "g2", "b2", "a", "b", "c", "d", "e", "lat", "oe", "clk"]


class ConfigError(Exception):
    pass


def need(table: dict, key: str, kind: type, where: str, lo: int | None = None, hi: int | None = None):
    if key not in table:
        raise ConfigError(f"{where}: {key} is missing")
    value = table[key]
    if kind is int and (not isinstance(value, int) or isinstance(value, bool)):
        raise ConfigError(f"{where}: {key} must be a whole number, not {value!r}")
    if kind is str and not isinstance(value, str):
        raise ConfigError(f"{where}: {key} must be text, not {value!r}")
    if kind is int and ((lo is not None and value < lo) or (hi is not None and value > hi)):
        raise ConfigError(f"{where}: {key} must be {lo}-{hi}, not {value}")
    return value


def cstr(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def read_config(path: Path) -> dict:
    try:
        config = tomllib.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise ConfigError(f"{path.name} not found") from None
    except tomllib.TOMLDecodeError as e:
        raise ConfigError(f"{path.name}: {e}") from None

    d = config.get("display", {})
    out = {
        "panel_width": need(d, "panel_width", int, "[display]", 16, 128),
        "panel_height": need(d, "panel_height", int, "[display]", 16, 128),
        "panels_x": need(d, "panels_x", int, "[display]", 1, 8),
        "panels_y": need(d, "panels_y", int, "[display]", 1, 4),
        "lcd_div": need(d, "lcd_div", int, "[display]", 8, 64),
        "min_refresh_hz": need(d, "min_refresh_hz", int, "[display]", 30, 200),
        "brightness_scale": need(d, "brightness_scale", int, "[display]", 10, 100),
        "brightness": need(d, "brightness", int, "[display]", 0, 255),
    }
    if out["panels_y"] != 1:
        raise ConfigError("[display]: panels_y must be 1 for now (panels in one row); grids such as 2 x 2 come later")

    b = config.get("board", {})
    preset = need(b, "preset", str, "[board]")
    if preset not in BOARDS:
        raise ConfigError(f"[board]: unknown preset {preset!r} (known: {', '.join(BOARDS)})")
    board = BOARDS[preset]
    pins = dict(board["pins"])
    for name, value in b.get("pins", {}).items():
        if name not in pins:
            raise ConfigError(f"[board.pins]: unknown pin {name!r} (pins: {', '.join(PIN_ORDER)})")
        pins[name] = need(b["pins"], name, int, "[board.pins]", 0, 48)
    out.update(preset=preset, board=board, pins=pins)

    a = config.get("api", {})
    if "base_url" in a:
        raise ConfigError("[api]: base_url has moved to secrets.toml, as api_url (your own server)")
    out.update(
        timeout_s=need(a, "timeout_s", int, "[api]", 1, 120),
        interruptions_poll_s=need(a, "interruptions_poll_s", int, "[api]", 5, 3600),
    )

    t = config.get("time", {})
    ntp = t.get("ntp", [])
    if not (isinstance(ntp, list) and 1 <= len(ntp) <= 3 and all(isinstance(s, str) for s in ntp)):
        raise ConfigError("[time]: ntp must list one to three server names")
    out.update(ntp=ntp, fallback_tz=need(t, "fallback_tz", str, "[time]"))

    tp = config.get("templates", {})
    out["templates"] = {
        "path": tp.get("path"),
        "git": tp.get("git"),
        "ref": tp.get("ref", "main"),
        "theme": need(tp, "theme", str, "[templates]"),
    }
    if not out["templates"]["path"] and not out["templates"]["git"]:
        raise ConfigError("[templates]: set git (and ref) or path")
    return out


SECRETS = ("api_url", "wifi_ssid", "wifi_password", "device_token")


def read_secrets(path: Path) -> tuple[dict, bool]:
    if not path.exists():
        return {k: "" for k in SECRETS}, False
    try:
        secrets = tomllib.loads(path.read_text(encoding="utf-8"))
    except tomllib.TOMLDecodeError as e:
        raise ConfigError(f"{path.name}: {e}") from None
    out = {k: str(secrets.get(k, "")) for k in SECRETS}
    out["api_url"] = out["api_url"].rstrip("/")
    if out["api_url"] and not out["api_url"].startswith(("http://", "https://")):
        raise ConfigError(f"{path.name}: api_url must start with https:// (or http://)")
    if out["api_url"] == "https://marquee.example.com":
        raise ConfigError(f"{path.name}: api_url is still the example; set it to your Marquee server")
    return out, True


def git(*args: str, cwd: Path | None = None) -> str:
    result = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    if result.returncode != 0:
        raise ConfigError(f"git {' '.join(args)}: {result.stderr.strip()}")
    return result.stdout.strip()


def templates_checkout(t: dict) -> tuple[Path, str]:
    """The marquee-templates folder to copy from, and a description of its version.
    MARQUEE_TEMPLATES_PATH overrides the config, for working on both at once."""
    override = os.environ.get("MARQUEE_TEMPLATES_PATH")
    if override or t["path"]:
        path = Path(override).expanduser().resolve() if override else (ROOT / t["path"]).resolve()
        if not (path / "generated" / "cpp").is_dir():
            raise ConfigError(f"[templates]: {path} has no generated/cpp (is it a marquee-templates checkout?)")
        try:
            version = git("describe", "--always", "--dirty", cwd=path)
        except ConfigError:
            version = "local"
        return path, f"{path.name} {version} (local)"

    cache = ROOT / ".cache" / "marquee-templates"
    if not (cache / ".git").exists():
        cache.parent.mkdir(parents=True, exist_ok=True)
        print(f"Fetching {t['git']} ...")
        git("clone", "--quiet", t["git"], str(cache))
    else:
        git("remote", "set-url", "origin", t["git"], cwd=cache)
        git("fetch", "--quiet", "--tags", "--force", "origin", cwd=cache)
    ref = t["ref"]
    for candidate in (f"origin/{ref}", ref):
        try:
            sha = git("rev-parse", "--verify", f"{candidate}^{{commit}}", cwd=cache)
            break
        except ConfigError:
            continue
    else:
        raise ConfigError(f"[templates]: ref {ref!r} not found in {t['git']}")
    git("checkout", "--quiet", "--detach", sha, cwd=cache)
    return cache, f"{ref} @ {sha[:7]}"


def copy_templates(source: Path, theme: str) -> list[str]:
    cpp = source / "generated" / "cpp"
    theme_dir = cpp / "themes" / theme
    if not theme_dir.is_dir():
        themes = sorted(p.name for p in (cpp / "themes").iterdir() if p.is_dir())
        raise ConfigError(f"[templates]: no theme {theme!r} (themes: {', '.join(themes)})")
    out = ROOT / "src" / "templates"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    files = [p for p in cpp.iterdir() if p.is_file()] + [p for p in theme_dir.iterdir() if p.is_file()]
    for p in files:
        shutil.copy2(p, out / p.name)
    return sorted(p.name for p in files)


def write_headers(c: dict, secrets: dict, templates_version: str, templates_dir: Path) -> None:
    gen = ROOT / "src" / "generated"
    gen.mkdir(parents=True, exist_ok=True)
    banner = "// Generated by tools/configure.py from {}. Don't edit; it's rewritten on every build.\n"
    width = c["panel_width"] * c["panels_x"]
    height = c["panel_height"] * c["panels_y"]
    pins = ", ".join(str(c["pins"][p]) for p in PIN_ORDER)
    ntp = (c["ntp"] + [None, None])[:3]
    lines = [
        banner.format("marquee.config.toml"),
        "#pragma once", "", "#include <stdint.h>", "", "namespace cfg {", "",
        "// Display",
        f"constexpr int kPanelWidth = {c['panel_width']};",
        f"constexpr int kPanelHeight = {c['panel_height']};",
        f"constexpr int kPanelsX = {c['panels_x']};",
        f"constexpr int kPanelsY = {c['panels_y']};",
        f"constexpr int kWidth = {width};",
        f"constexpr int kHeight = {height};",
        f"constexpr uint8_t kBrightness = {c['brightness']};",
        f"constexpr int kLcdDiv = {c['lcd_div']};  // passed to the matrix library as S3_LCD_DIV_NUM",
        f"constexpr int kBrightnessScale = {c['brightness_scale']};  // percent",
        f"constexpr int kMinRefreshHz = {c['min_refresh_hz']};", "",
        f"// Board: {c['preset']}",
        f"// HUB75 pins in HUB75_I2S_CFG::i2s_pins order: {', '.join(PIN_ORDER)}",
        f"#define MARQUEE_HUB75_PINS {{{pins}}}",
        f"constexpr int kButtonUp = {c['board']['button_up']};",
        f"constexpr int kButtonDown = {c['board']['button_down']};",
        f"constexpr int kNeoPixel = {c['board']['neopixel']};",
        f"constexpr int kLed = {c['board']['led']};", "",
        "// API (the server itself is in secrets.h)",
        f"constexpr uint32_t kApiTimeoutMs = {c['timeout_s'] * 1000}UL;",
        f"constexpr uint32_t kInterruptionsPollMs = {c['interruptions_poll_s'] * 1000}UL;", "",
        "// Time",
        *[f"constexpr const char* kNtp{i + 1} = {cstr(s) if s else 'nullptr'};" for i, s in enumerate(ntp)],
        f"constexpr const char* kFallbackTz = {cstr(c['fallback_tz'])};", "",
        "// Templates",
        f"constexpr const char* kTemplatesVersion = {cstr(templates_version)};",
        f"constexpr const char* kTheme = {cstr(c['templates']['theme'])};", "",
        "}  // namespace cfg", "",
    ]
    (gen / "config.h").write_text("\n".join(lines), encoding="utf-8")
    (gen / "secrets.h").write_text("\n".join([
        banner.format("secrets.toml"),
        "#pragma once", "", "namespace secrets {", "",
        f"constexpr const char* kApiBaseUrl = {cstr(secrets['api_url'])};",
        f"constexpr const char* kWifiSsid = {cstr(secrets['wifi_ssid'])};",
        f"constexpr const char* kWifiPassword = {cstr(secrets['wifi_password'])};",
        f"constexpr const char* kDeviceToken = {cstr(secrets['device_token'])};", "",
        "}  // namespace secrets", "",
    ]), encoding="utf-8")
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    (build / "build.env").write_text(
        f"FQBN={c['board']['fqbn']}\nLCD_DIV={c['lcd_div']}\nTEMPLATES_DIR={templates_dir}\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--require-secrets", action="store_true", help="fail if secrets.toml is missing or incomplete")
    args = parser.parse_args()
    try:
        config = read_config(ROOT / "marquee.config.toml")
        secrets, found = read_secrets(ROOT / "secrets.toml")
        missing = [k for k in ("api_url", "wifi_ssid", "device_token") if not secrets[k]]
        if missing:
            message = ("secrets.toml not found" if not found else f"secrets.toml has no {' or '.join(missing)}")
            if args.require_secrets:
                raise ConfigError(f"{message}. Copy secrets.example.toml to secrets.toml and fill it in.")
            print(f"Warning: {message}; the display will say so on its status screen.", file=sys.stderr)
        source, version = templates_checkout(config["templates"])
        copied = copy_templates(source, config["templates"]["theme"])
        write_headers(config, secrets, version, source)
    except ConfigError as e:
        print(f"Configuration problem: {e}", file=sys.stderr)
        return 1
    w = config["panel_width"] * config["panels_x"]
    h = config["panel_height"] * config["panels_y"]
    print(f"Configured: {w} x {h}, {config['preset']}, API {secrets['api_url'] or '(none: set api_url in secrets.toml)'}")
    print(f"Templates: {version}, theme {config['templates']['theme']} ({len(copied)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
