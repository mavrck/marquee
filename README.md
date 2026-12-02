# Marquee firmware

Firmware for an LED matrix display (chained 64 × 64 HUB75 panels on an Adafruit Matrix
Portal S3) that shows whatever the [Marquee API](https://github.com/mavrck/marquee-api)
tells it to. The templates it draws come from
[marquee-templates](https://github.com/mavrck/marquee-templates). The design is in
[plan.md](plan.md).

**Status:** plays the screen's playlist and its interruptions, with every template in
marquee-templates: `message.scroll`, `alert`, `clock.cities`, `monitor.site`,
`weather.today`, `weather.forecast` and `news.headlines`, news logos included. Runs on
four panels (25 hours without a restart), and has been tried on three, two and one; tested
on a desktop computer too.

## Setup

1. Install [arduino-cli](https://arduino.github.io/arduino-cli/), the ESP32 core and the
   libraries:

   ```sh
   arduino-cli core install esp32:esp32@3.3.13     # 4.x isn't supported by the matrix library yet
   arduino-cli lib install "ESP32 HUB75 LED MATRIX PANEL DMA Display@3.1.0" \
     "Adafruit GFX Library@1.13.0" "ArduinoJson@7.4.3"
   ```

   You also need Python 3.11 or later and git.

2. Check `marquee.config.toml`: panel count, where templates come from.

3. Copy `secrets.example.toml` to `secrets.toml` and fill in your Marquee server's address
   (`api_url`: run your own [marquee-api](https://github.com/mavrck/marquee-api); there's no
   shared one), the Wi-Fi name and password, and the device's token (shown once when you
   add the device in the web UI). git ignores `secrets.toml`.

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
  A soak test plays six hours of random answers (data, 304, 503, 500, 401, no answer,
  new playlists, interruptions, a half-hour outage) and checks it keeps playing and that
  memory comes back. `VERBOSE=1 build/host/player_test <scenario>` shows the player's log.
- **Status and recovery:** `tests/host/status_test.cpp` checks the API backoff, when the
  board resets Wi-Fi or restarts, what the status screen says in each situation, and
  draws the status screen at every display size.

Run `./build.sh` (or `tools/configure.py`) first; it needs a C++ compiler and finds
ArduinoJson and Adafruit GFX like the Arduino IDE does (or `ARDUINOJSON_DIR` /
`ADAFRUIT_GFX_DIR`).

CI (`.github/workflows/check.yml`) runs this test against marquee-templates' `main`, and
compiles the firmware for the Matrix Portal S3 with the core and library versions above.

## Configuration

| `marquee.config.toml` | What |
|---|---|
| `[display]` | Panel size and how many are chained in a row (one row only, so far), panel clock, target refresh rate, brightness scale, brightness until the API sets it |
| `[board]` | `preset = "matrixportal_s3"` (pins, buttons, status LED); `[board.pins]` overrides HUB75 pins |
| `[api]` | `timeout_s` (generous: the server sleeps when idle); `interruptions_poll_s` (longer lets the server sleep more, but interruptions start later) |
| `[time]` | NTP servers; the POSIX time zone to use until the screen's arrives |
| `[templates]` | `git` + `ref`, or `path`; `theme` |

The server's address isn't here but in `secrets.toml` (`api_url`), with the Wi-Fi details
and the token: each display points at its owner's server.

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
- When Wi-Fi is down (or there's no token), requests are answered at once as failures, so
  items carry on with their last good data instead of waiting. After the API fails, the
  network task holds off (`src/core/api_health`): a refused token is tried again after a
  minute, 429 waits as the server says, and no answer or a 5xx gets gaps growing from 5 s
  to a minute from the second failure in a row; meanwhile requests are answered with that
  failure. When Wi-Fi or the API has been failing for 5 minutes, or the token is refused,
  a small red dot in the top-right corner says what's playing may be out of date.
- Logos (`image.asset`) come from a cache in PSRAM, by hash (`src/assets`). One the cache
  doesn't have is drawn as nothing while the network task downloads it from
  `/api/v1/assets/{hash}`, between other requests; a failed download is tried again after
  a minute. It holds 24; when full, the one drawn longest ago makes room.

## The status screen

When there's nothing to play, the display says why: a headline in red (something to fix,
or to wait out), amber (working on it) or blue (nothing wrong), and a line on what to do.
On wide displays the IP address, signal and time are underneath; in the first 10 minutes
after an unexpected restart, why it restarted. The first that applies (`src/core/problems`):

| Headline | When |
|---|---|
| Wi-Fi not set up / No device token | `secrets.toml` is missing them |
| Joining Wi-Fi | The first try hasn't finished |
| Wi-Fi not found / Wi-Fi password refused / Wi-Fi lost / Can't join Wi-Fi | From the ESP32's disconnect reason, with when it tries again |
| Token refused | The API answered 401: make a new token |
| Not allowed / Too many requests / Can't reach the server / Server error | 403, 429, no answer (with the error), 5xx |
| Loading playlist / No playlist | The first playlist hasn't arrived, or this screen has none |
| This playlist is currently empty (with the logo) | It has no slides this firmware can draw; checked again every 15 s |
| Nothing to show | Its slides have no data right now |

For the first 30 seconds after a start, connecting and loading show as a loading screen
instead: the logo, its blocks moving, and the stage (Wi-Fi, server, playlist, slides). What waiting won't fix still shows at once: missing settings, a refused token, no
playlist, an empty one or nothing to show.

## Buttons

UP goes to the next item and DOWN to the one before, around the ends of the playlist. Each
shows for its full duration. An item shown before comes up at once with the data already
on the board, if that's younger than the playlist's `max_stale_s`; otherwise the last frame
stays up until its data arrives. Either button ends an interruption. A tap counts when the
button is let go.

**Setup mode:** hold both for 5 seconds. It shows the Wi-Fi network with a signal meter, the
IP address, the server (green, or red with the error), what's playing, uptime and free
memory. Tap either button to go back; the item that was showing starts over.

## Keeping it running

- **Watchdog:** both tasks must check in every 90 s, or the board restarts. Nothing they
  do takes that long: requests time out, and waiting out a 429 doesn't block.
- **Wi-Fi** reconnects with growing gaps (10, 20, 40, then every 60 s).
- **Long outages** (`src/core/recovery`): no Wi-Fi for 5 minutes resets the Wi-Fi radio
  (and again every 5 minutes), for 30 minutes restarts the board. Wi-Fi but no answer from
  the server for 10 minutes resets Wi-Fi, for an hour restarts. Under 12 KB of internal
  memory free for a minute restarts. Server errors are answers, so they don't count.
- **Why it restarted** is kept through the restart and shown on the status screen and in
  the log: one of the above, a crash (panic or watchdog) or a brownout.

The serial port prints a status line every 30 seconds: uptime, Wi-Fi and signal, the
clock, the API (failures in a row, last status), what the status screen would say, what's
showing, logos cached, internal memory (free, lowest since starting, largest block),
PSRAM (free, lowest), and the stack left in each task.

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
  buttons.*              UP and DOWN: taps, and holding both
  setup_screen.*         what setup mode shows
  problems.*             what the status screen says
  api_health.*           how the API has been answering, and backing off
  recovery.*             when to reset Wi-Fi or restart
  health.*               watchdog, restart reasons, memory figures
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
