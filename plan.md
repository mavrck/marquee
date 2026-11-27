# Marquee firmware: plan

Draft, 2026-11-27.

Marquee is the production firmware for a 256 × 64 LED matrix display. It replaces the
standalone proof-of-concept sketches in `~/Projects/MatrixTest/` with one sketch that
gets everything it shows from the **marquee-api** REST API (`~/Code/marquee-api`).

This document records what the prototypes and the API already establish, then proposes
how to build the firmware.

---

## 1. Hardware

One **Adafruit Matrix Portal S3** (ESP32-S3) drives four chained **Waveshare
RGB-Matrix-P2-64x64** panels in a single row, which gives one 256 × 64 screen. The full
reference is in `~/Projects/MatrixTest/docs/README.md`.

| Item | Notes |
|---|---|
| MCU | ESP32-S3, dual core, Wi-Fi (2.4 GHz only) |
| Memory | 8 MB flash, 2 MB PSRAM. Internal RAM is the tight resource: about 50–80 KB free with Wi-Fi running. |
| Panels | 64 × 64, 2 mm pitch, 1/32 scan, HUB75 with address lines A–E. E is on HUB75 pin 8, which matches the Matrix Portal's default E jumper. |
| Chain | Matrix Portal → panel 1 input. Ribbon cables run from each panel's output to the next panel's input. All panels face the same way. |
| Power | Up to 15 W per panel (60 W, 12 A at 5 V for all four at full white). Use a dedicated 5 V supply wired to each panel; never power the panels through the Matrix Portal. |
| UI | UP / DOWN buttons (GPIO 6 / 7, active low, no pull-ups), NeoPixel (GPIO 4), red LED (GPIO 13), LIS3DH accelerometer (I2C 0x19) |

HUB75 pin map used by every sketch:

```c
const HUB75_I2S_CFG::i2s_pins PINS = {
    42, 41, 40,          // R1, G1, B1
    38, 39, 37,          // R2, G2, B2
    45, 36, 48, 35, 21,  // A, B, C, D, E
    47, 14, 2,           // LAT, OE, CLK
};
```

---

## 2. The prototypes (`~/Projects/MatrixTest/`)

### Workspace

| Dir | What it is |
|---|---|
| `docs/` | Hardware reference: specs, GPIO map, HUB75 pinout, power budget, datasheets, schematic, Waveshare demos, `wiring-diagram.html` |
| `hello_world/` | The first CircuitPython version. Dropped because `rgbmatrix` showed random white pixel noise at 256 px wide (it was clean at 64 px). |
| `hello_world_arduino/` | The Arduino port and the reference for the others: toolchain setup, frame-synced scrolling, the measured 51.4 Hz panel refresh |
| `monitor_arduino/` | Website status board with mock data, one metric per panel. Double-buffered, no Wi-Fi. |
| `news_arduino/` | Rotating RSS headlines from three sites. Background FreeRTOS fetch task, HTTPS with mbedTLS buffers moved to PSRAM, logos compiled in as RGB565 headers |
| `planner_arduino/` | Calendar page, clock, next meeting and to-dos. NTP time is real; meetings and to-dos are mock data. |
| `weather_arduino/` | Open-Meteo weather with animated icons drawn in code |

### Toolchain

- `arduino-cli` with **esp32 core 3.3.13**. Version 4.x isn't supported by the matrix library yet.
- Libraries: `ESP32 HUB75 LED MATRIX PANEL DMA Display`, `Adafruit GFX Library`, `ArduinoJson`.
- Board FQBN: `esp32:esp32:adafruit_matrixportal_esp32s3`.
- **Panel clock:** `LCD_DIV=20` (8 MHz), passed as the build flag `-DS3_LCD_DIV_NUM=20`
  because a `#define` in the sketch doesn't reach the library. The library default of 16
  (10 MHz) gave noise and color bleed on the four-panel chain.
- **Upload mode by hand** if an upload can't connect: hold BOOT, tap RESET, release BOOT.

### Shared sketch layout

```
<name>_arduino/
  <name>_arduino.ino   # one file, ~250–600 lines
  README.md            # ASCII mockup of the layout, settings, how it works, memory/perf notes
  upload.sh            # compile + upload; identical across sketches apart from the name
  secrets.h            # WIFI_SSID / WIFI_PASSWORD (Wi-Fi sketches only; gitignored)
  build/               # arduino-cli output (gitignored)
  *.h, assets/         # extras, e.g. news_arduino's logo headers and png_to_rgb565.py
```

`upload.sh` `cd`s to the workspace root, finds the first `/dev/cu.usbmodem*`, then runs
`arduino-cli compile --clean` with the `LCD_DIV` flag and `arduino-cli upload`.

Each `.ino` is laid out the same way, top to bottom:

1. A header comment with an ASCII layout (x-ranges per panel), the board and the libraries.
2. Includes: the HUB75 DMA library, Adafruit GFX FreeSans fonts, and `WiFi`/`HTTPClient`/`time.h` as needed.
3. A `// ---- Settings ----` block of `const`s (`BRIGHTNESS = 70`, timings).
4. A `// ---- Display ----` block: `PANEL_WIDTH/HEIGHT/COUNT = 64/64/4` and `PINS`.
5. Color constants built with an `rgb()` helper around `color565`.
6. Drawing helpers (`text()`, `bigCentered()`, …), then one `drawX()` per screen region.
7. `setup()`: `HUB75_I2S_CFG`, `begin()`, `setBrightness8`, Wi-Fi and NTP.
8. `loop()`: redraw, plus a `[status]` serial line (115200 baud) every 30 s with free heap.

### Rendering strategies

| | Used by | How |
|---|---|---|
| **Double buffer + frame sync** | `hello_world_arduino`, `monitor_arduino` (no Wi-Fi) | `config.double_buff = true`. Draw just after a panel refresh ends, and swap at the next one, using the DMA end-of-frame flag (`findDmaChannel()` / `waitForFrameEnd()`). Tear-free; the monitor hits 51 fps with about 13.7 ms of drawing per frame. |
| **Single buffer + off-screen canvas** | `weather_arduino`, `news_arduino`, `planner_arduino` (Wi-Fi) | Leaves RAM for Wi-Fi. Draw into a `GFXcanvas16` (in PSRAM), then copy it to the panels with `drawRGBBitmap`. Pixels that don't change aren't rewritten, so nothing flashes. |

### Lessons learned

- **CircuitPython can't drive 256 px cleanly.** Use Arduino and the HUB75 DMA library.
- **The real refresh is 51.4 Hz.** The library's own estimate of 65 Hz is wrong.
- **Scrolling across row 32 shows a split.** On 1/32-scan panels, while text scrolls, the
  half below row 32 appears about 1 px ahead of the half above it. Keep scrolling text
  out of rows 32 and up, or step more often in smaller increments.
- **HTTPS needs PSRAM.** mbedTLS wants about 40 KB of buffers, and the largest free
  internal block was 31 KB. Fix: `mbedtls_platform_set_calloc_free()` pointing at PSRAM,
  plus `useBuiltinCACertBundle()` for verification. About 57 KB of internal RAM stays free.
- **Keep animation going during network calls.** Fetch on core 0 in a FreeRTOS task
  (`xTaskCreatePinnedToCore`), so the display never pauses.
- **Parse streams, not documents.** `news_arduino` parses its feed as it arrives and stops
  after the items it needs, so large responses are never held in memory in full.
- **Free memory by sketch, with Wi-Fi on:** weather about 47 KB, news about 57 KB, planner about 83 KB.

---

## 3. The API (`~/Code/marquee-api`)

A Laravel 13 / PHP 8.5 app (MySQL, Sail locally on port 8080). It has a web UI for
managing screens, devices, playlists, slides and news sources, and a device API.
Contract: `openapi/openapi.yaml` (spec-first, enforced in tests), published at `/docs`.
Design: `docs/api.md`, `docs/data-model.md`, `docs/templates/*.md`.

### Principles that shape the firmware

1. **The server does the thinking.** Fetching, parsing, text cleanup, unit conversion,
   rounding, formatting and timing all happen in the API. The firmware draws what it's given.
2. **The device formats only what changes while on screen:** the clock, "12m ago", countdowns.
3. **Playlist durations are authoritative.** Templates with sequences (headlines) get
   per-item `display_s` values that add up exactly to `duration_s`. If data runs out early,
   hold the last frame until `duration_s` ends.
4. **Small responses:** under 16 KB each.
5. **Fail soft:** never go blank. Reuse the last good data or skip the item.
6. **Forward compatible:** ignore unknown fields. The server only sends templates the
   firmware lists in `X-Matrix-Templates`.

### Data model

```
User ─┬─< Screen ─┬─< Device        (one physical display; its own API token)
      │           └── Playlist
      ├─< Playlist ─< PlaylistItem >─ Slide   (item = position + duration_s)
      ├─< Slide        (template key + version + settings)
      └─< NewsSource
```

Public IDs: `scr_…`, `dev_…`, `pls_…`, `itm_…`, `sld_…`, `nws_…`.

### Requests from the device

| Header | Purpose |
|---|---|
| `Authorization: Bearer <token>` | One token per device. It identifies the device and so its screen; URLs carry no ID. Created with `artisan screen:create --device=…` or `device:create`. |
| `Accept: application/vnd.api+json` | JSON:API |
| `X-Matrix-Templates: weather.today@1, weather.forecast@1, news.headlines@1` | Templates this firmware can draw |
| `If-None-Match: "<etag>"` | `304 Not Modified` when nothing changed |

Rate limit: 60 requests a minute per device; past it, `429` with `Retry-After`.

### Endpoints

| Method and path | Returns |
|---|---|
| `GET /api/v1/screen` | The screen: name, `width_px`, `height_px`, `timezone`, `brightness`, `clock_24h` |
| `GET /api/v1/screen/playlist` | The playlist (`schema`, `name`, `max_stale_s`, `loop_s`) with its items in order. The screen and items are in `included`; the screen carries `timezone_posix` ready for `configTzTime()`. Each item has `template`, `template_version`, `duration_s`, device `settings` and `links.data`. A screen without a playlist gets `{"data": null}`. The HTTP `Date` header is a fallback clock. |
| `GET /api/v1/screen/views/{item}` | `template`, `template_version`, `status` (`ok` / `stale`), `generated_at`, `data_as_of`, and the template's `content`. `200` / `304`, `503` = skip the item, `404` = item no longer in the playlist (fetch the playlist again). |
| `GET /api/v1/assets/{asset}` | Raw `rgb565le` bitmap (row by row, little-endian, ready for `drawRGBBitmap`). 40 × 40 = 3,200 bytes. The URL includes a hash and is immutable, so cache by hash. |

### Conventions

- Text is printable ASCII (0x20–0x7E). There's no degree sign; the device draws its own.
- Timestamps are Unix seconds in `_at` fields. Fixed times also come pre-formatted (`"5:19PM"`).
- Shown numbers are already rounded. Colors are `"#RRGGBB"`. Units are given in a `units` object.
- `_s` = seconds, `_ms` = milliseconds. Missing and `null` mean the same thing.

### Device loop the API expects

```
forever:
    playlist = GET /api/v1/screen/playlist             # on failure: keep the last good one
    data[0]  = GET <items[0].links.data>
    for each item i in playlist.items:
        show item i for item.duration_s, using data[i]
        meanwhile, in the background, fetch data[i+1]
```

- **Data fetch fails:** reuse the last good data if it's younger than `max_stale_s`, otherwise skip the item.
- **Unknown template or version:** skip the item.
- **Nothing to show:** a status screen with the Wi-Fi and API state.

### Templates (v1)

| Template | Device settings | Content (summary) | Prototype |
|---|---|---|---|
| `weather.today` | `accent_day`, `accent_night`, `details`, `detail_cycle_s`, `show_clock`, `animate_icon` | `location.name`, `units`, `current` (temp, feels_like, condition, label, is_day, humidity, wind), `today` (high, low, precip_chance, sunrise, sunset, …) | `weather_arduino`, same layout |
| `weather.forecast` | `highlight_today`, `precip_min_pct`, `style` | `days[]` (3–7): date, label, is_today, condition, high, low, precip_chance | none: new renderer |
| `news.headlines` | `slide_ms`, `show_position`, `show_age`, `timer_bar` | `sources{}` (name, accent, logo asset), `headlines[]` (source, title ≤ 200, published_at, position, display_s) | `news_arduino`, same layout |

Weather icons use the shared `condition` codes in `docs/templates/weather-conditions.md`
(`clear`, `mostly_clear`, `partly_cloudy`, `cloudy`, `fog`, `drizzle`, `rain`,
`heavy_rain`, `freezing_rain`, `snow`, `heavy_snow`, `thunderstorm`), each with a
fallback to one of the prototype's icons.

The planner, monitor and message templates (`planner.day`, `monitor.site`,
`hello.message`) are on the API's "Later" list and don't have contracts yet.

---

## 4. Proposed firmware design

### Shape

One Arduino sketch, split into files by job instead of one large `.ino`:

```
marquee/
  marquee.ino          # setup() / loop(): wires the pieces together
  config.h             # panel geometry, pins, defaults
  secrets.h            # Wi-Fi + API base URL + device token (gitignored)
  secrets.example.h    # committed template for secrets.h
  display.*            # HUB75 setup, canvas, blit, brightness
  net.*                # Wi-Fi (re)connect, NTP, HTTPS client with PSRAM TLS
  api.*                # playlist / view / asset requests, ETags, parsing into structs
  player.*             # the playlist runner: timing, prefetch, skip/stale rules
  assets.*             # RGB565 asset cache, keyed by hash, in PSRAM
  status_screen.*      # "connecting / no playlist / API down" screen
  templates/
    template.h         # renderer interface: begin(content, settings), draw(t), end()
    weather_today.*
    weather_forecast.*
    news_headlines.*
  upload.sh
  README.md
```

### Key choices

- **Rendering:** single buffer plus a full-screen `GFXcanvas16` in PSRAM, as the Wi-Fi
  prototypes do. A background network task on core 0 (as in `news_arduino`) fetches the
  playlist, prefetches the next item's data and downloads assets. The render loop on
  core 1 never blocks on the network.
- **Renderer interface:** every template implements the same small interface, and a
  registry maps `template@version` to a renderer. That registry is also what builds the
  `X-Matrix-Templates` header, so the two can't disagree.
- **Parsing:** ArduinoJson into PSRAM (a custom allocator), then copied into small
  per-template structs so renderers never touch JSON.
- **Caching:** the last good view data per item ID (with `data_as_of`, for the
  `max_stale_s` check), the last good playlist, and assets by hash.
- **Clock:** `configTzTime()` with the screen's `timezone_posix`, falling back to the HTTP
  `Date` header if NTP fails.
- **Brightness:** from the screen resource, applied on each playlist fetch.

### Milestones

1. **Skeleton:** project layout, `upload.sh`, `.gitignore`, `secrets.example.h`; display
   init and the status screen; Wi-Fi + NTP.
2. **API client:** authenticated `GET /screen` and `/screen/playlist` over HTTP on the LAN,
   with ETags; serial logging of the parsed playlist.
3. **Player:** run the playlist with placeholder renderers (template name + countdown),
   real durations, prefetch, stale and skip rules, and playlist refresh each cycle.
4. **`weather.today`:** port the `weather_arduino` renderer onto API content.
5. **`news.headlines`:** port `news_arduino`'s renderer; logos from `/assets` instead of headers; follow `display_s`.
6. **`weather.forecast`:** new renderer.
7. **Hardening:** HTTPS (PSRAM TLS) for a non-LAN API, a memory watermark in the status
   line, recovery from Wi-Fi drops and API outages, and a long soak test.

### Open questions

- **Hosting:** will the API stay on the LAN over HTTP for now? That decides whether
  milestone 2 needs TLS.
- **Provisioning:** the token and API URL in `secrets.h` at build time, or a setup portal
  on the device later?
- **Buttons:** any use for UP / DOWN (skip item, brightness)?
- **Transitions between items:** a cut for now? The API's open questions list this as undecided.
- **Prototype retirement:** keep the `MatrixTest` sketches as references, or fold their
  drawing code into `marquee/` and archive them?
- **Screen size:** the API is discussing dropping template sizes and treating layout at a
  given size as the firmware's job. Renderers should read the size from the screen
  resource instead of hard-coding 256 × 64 where that's cheap.
