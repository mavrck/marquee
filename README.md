# Marquee firmware

Firmware for an LED matrix display (chained 64 × 64 HUB75 panels on an Adafruit Matrix
Portal S3) that shows whatever the [Marquee API](https://github.com/mavrck/marquee-api)
tells it to. The templates it draws come from
[marquee-templates](https://github.com/mavrck/marquee-templates). The design is in
[plan.md](plan.md).

**Status:** plays the screen's playlist and its interruptions, with every template in
marquee-templates: `message.scroll`, `alert`, `clock.cities`, `monitor.site`,
`weather.today`, `weather.forecast` and `news.headlines`, news logos included. Tested on a
desktop computer; not yet run on the panels.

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

Runs on your computer, with desktop stand-ins for Arduino and the panels:

- **Previews:** draws every preview in marquee-templates (`previews/*.json`: each layout
  with each example at each display size) with the firmware's own components, and checks
  every pixel against what the previewer drew. So the previews show what the panels will,
  and a component that drifts from the rules in `components.yaml` fails here, not on the
  wall.
- **The player:** `tests/host/player_test.cpp` runs the real player against a clock, display
  and network it controls, one scenario per process: items in order for their durations,
  prefetching, the playlist taken up at the end of a cycle, 503 / 404 / stale-data rules,
  interruptions cutting in and taking turns, no playlist, nothing to show, a refused token.
  `VERBOSE=1 build/host/player_test <scenario>` shows the player's log.

Run `./build.sh` (or `tools/configure.py`) first; it needs a C++ compiler and finds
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

## How it plays

Two tasks: the player draws on core 1 and never waits on the network; the network task on
core 0 makes every request (`src/player/fetcher`) and hands parsed results over through a
queue. The player follows the device loop in the API's `docs/api.md`:

- The playlist is fetched again as each cycle's last item starts, and taken up when the
  next cycle begins. Its screen sets brightness (0 turns the panels off), time zone and
  clock format.
- Each item's data is fetched while the item before it shows. At its start: 200 or 304
  shows it, 503 skips it, 404 fetches the playlist again and skips it, and other failures
  show the last good data if it's younger than the playlist's `max_stale_s`. Durations are
  kept; if data is late, the last frame stays up until it arrives (or the request times
  out). If every item is skipped, the status screen says so and it tries again in 15 s.
- Interruptions are polled every `interruptions_poll_s`. One that's due cuts in, the item
  it interrupted is skipped, and it comes back every `repeat_every_s` until it expires;
  several take turns, soonest to expire first. They need the clock set.
- Moving content is redrawn about every 16 ms, content with a clock each second, the rest
  once.
- Logos (`image.asset`) come from a cache in PSRAM, by hash (`src/assets`). One the cache
  doesn't have is drawn as nothing while the network task downloads it from
  `/api/v1/assets/{hash}`, between other requests; a failed download is tried again after
  a minute. It holds 24; when full, the one drawn longest ago makes room.

## The status screen

| Line | Shows |
|---|---|
| Wi-Fi | Not set up, joining, or the IP address |
| Time | The local time once NTP (or the API's `Date` header) has set the clock |
| API | The screen and playlist playing, or what's wrong: no token, token refused, no playlist (with the server's reason), nothing to show, a connection error |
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
  status_screen.*        what's shown when there's nothing else to show
src/player/
  model.*                the playlist, items' content and interruptions, parsed, in PSRAM
  fetcher.*              the network side: requests, parsing, interruption polling
  player.*               what's on screen and for how long
src/components/          the components in marquee-templates' components.yaml (one file each)
  text.*                 font measuring, clipped drawing and font fitting, for the text components
  shapes.*               lines, circles, rounded rectangles and triangles, as the previewer draws them
  clock_time.*           the time in another zone, for the clocks
src/assets/              the logo cache
tests/host/              desktop tests: components against the previews, the player against scenarios
src/generated/           written by configure.py (ignored)
src/templates/           copied from marquee-templates by configure.py (ignored)
```
