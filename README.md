# Marquee firmware

Firmware for an LED matrix display (chained 64 × 64 HUB75 panels on an Adafruit Matrix
Portal S3) that shows whatever the [Marquee API](https://github.com/mavrck/marquee-api)
tells it to. The templates it draws come from
[marquee-templates](https://github.com/mavrck/marquee-templates). The design is in
[plan.md](plan.md).

**Status:** skeleton. It starts the panels, joins Wi-Fi, sets the clock and checks that the
API knows this device, and shows all that on a status screen. The first components
(`text.label`, `text.scroll`, `text.wrap`, `bar.color`, enough for `message.scroll` and
`alert`) are written and tested against the previews; the playlist player that uses them
comes next.

## Setup

1. Install [arduino-cli](https://arduino.github.io/arduino-cli/), the ESP32 core and the
   libraries:

   ```sh
   arduino-cli core install esp32:esp32@3.3.13     # 4.x isn't supported by the matrix library yet
   arduino-cli lib install "ESP32 HUB75 LED MATRIX PANEL DMA Display@3.1.0" \
     "Adafruit GFX Library@1.13.0" "ArduinoJson@7.4.3"
   ```

   You also need Python 3.11 or later and git.

2. Check `marquee.config.toml`: panel count, the API's address, where templates come from.

3. Copy `secrets.example.toml` to `secrets.toml` and fill in the Wi-Fi name and password and
   the device's token (shown once when you add the device in the web UI). git ignores
   `secrets.toml`.

## Building

```sh
./build.sh            # configure and compile
./build.sh upload     # ... and upload to the first /dev/cu.usbmodem*
./build.sh monitor    # serial monitor, 115200 baud
```

If an upload can't connect, put the board in upload mode by hand: hold BOOT, tap RESET,
release BOOT.

`build.sh` runs `tools/configure.py` first, which:

- checks both TOML files and writes `src/generated/config.h` and `secrets.h`,
- fetches marquee-templates at the configured `ref` into `.cache/` (or uses a local
  checkout set with `path`) and copies its generated C++ and the chosen theme into
  `src/templates/`,
- passes the panel clock (`lcd_div`) to the matrix library as `-DS3_LCD_DIV_NUM`, which a
  `#define` in the sketch can't reach.

None of those generated files are committed. A compile works without `secrets.toml` (the
display says what's missing); an upload doesn't.

To build against a marquee-templates checkout you're changing, without editing the config:
`MARQUEE_TEMPLATES_PATH=../marquee-templates ./build.sh`.

## Testing

```sh
python3 tests/host/run.py
```

Draws every preview in marquee-templates (`previews/*.json`: each layout with each example
at each display size) with the firmware's own components on your computer, and checks
every pixel against what the previewer drew. So the previews show what the panels will,
and a component that drifts from the rules in `components.yaml` fails here, not on the
wall. Run `./build.sh` (or `tools/configure.py`) first; it needs a C++ compiler and finds
ArduinoJson and Adafruit GFX like the Arduino IDE does (or `ARDUINOJSON_DIR` /
`ADAFRUIT_GFX_DIR`).

CI (`.github/workflows/check.yml`) runs this test against marquee-templates' `main`, and
compiles the firmware for the Matrix Portal S3 with the core and library versions above.

## Configuration

| `marquee.config.toml` | What |
|---|---|
| `[display]` | Panel size and how many are chained in a row (one row only, so far), panel clock, brightness until the API sets it |
| `[board]` | `preset = "matrixportal_s3"` (pins, buttons, status LED); `[board.pins]` overrides HUB75 pins |
| `[api]` | `base_url`; `timeout_s` (generous: the server sleeps when idle); `interruptions_poll_s` (longer lets the server sleep more, but interruptions start later) |
| `[time]` | NTP servers; the POSIX time zone to use until the screen's arrives |
| `[templates]` | `git` + `ref`, or `path`; `theme` |

To use your own templates or theme, fork marquee-templates and point `[templates]` at it.

## The status screen

| Line | Shows |
|---|---|
| Wi-Fi | Not set up, joining, or the IP address |
| Time | The local time once NTP (or the API's `Date` header) has set the clock |
| API | This device's screen and its size, once `GET /api/v1/screen` answers; otherwise the problem (no token, token refused, a connection error) |
| last | Display size and the templates version built in |

The serial port prints a status line every 30 seconds, with free internal RAM, its largest
free block and free PSRAM.

## Source

```
marquee.ino              setup(), loop() (drawing, core 1) and the network task (core 0)
marquee.config.toml      the build's settings
secrets.example.toml     copy to secrets.toml
build.sh                 configure, compile, upload, monitor
tools/configure.py       TOML -> src/generated/*.h; marquee-templates -> src/templates/
src/version.h
src/core/
  display.*              panels, the full-screen canvas in PSRAM, brightness
  net.*                  Wi-Fi, NTP and the Date-header fallback, HTTPS buffers in PSRAM
  api.*                  authenticated GETs with ETags, JSON parsed into PSRAM
  status_screen.*        what's shown before there's anything else to show
src/components/          the components in marquee-templates' components.yaml
  text.*                 font measuring, clipped drawing and font fitting, for the text components
  text_label.cpp, text_scroll.cpp, text_wrap.cpp, bar_color.cpp
tests/host/              the components drawn on a desktop computer and checked against the previews
src/generated/           written by configure.py (ignored)
src/templates/           copied from marquee-templates by configure.py (ignored)
```
