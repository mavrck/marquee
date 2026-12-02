# Marquee firmware: plan

Draft 2, 2026-11-29 (first draft 2026-11-27).

Marquee is the production firmware for a 256 × 64 LED matrix display. It replaces the
standalone proof-of-concept sketches in `~/Projects/MatrixTest/` with one sketch that
gets everything it shows from the **marquee-api** REST API (`~/Code/marquee-api`).

This document records what the prototypes and the API already establish (sections 1–3),
then the firmware design (section 4) and the shared template repository it builds from
(section 5).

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
| `GET /api/v1/screen/interruptions` | Content that cuts into the playlist now (usually none): `template` (`alert`), `source` (`manual`, `weather`, `calendar`), `duration_s`, `repeat_every_s`, `starts_at`, `expires_at`, `content`. Poll about every 30 s with `If-None-Match`. |
| `GET /api/v1/assets/{asset}` | Raw `rgb565le` bitmap (row by row, little-endian, ready for `drawRGBBitmap`). 40 × 40 = 3,200 bytes. The URL includes a hash and is immutable, so cache by hash. |

### Hosting

Production is on Laravel Cloud over **HTTPS** (`https://marquee-production-douhty.laravel.cloud`).
The app sleeps when idle and its Postgres database suspends after 5 idle minutes, so the
first request after a quiet spell is slow. Locally it's Sail on port 8080 over HTTP.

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
- **Interruptions:** cut in straight away, show for `duration_s`, repeat every
  `repeat_every_s` until `expires_at`; several take turns, soonest to expire first.
  They follow the scheduled brightness.

### Details that matter to the firmware

- **Always send `X-Matrix-Templates`.** Without it the server sends every template.
- **Brightness comes from the screen in the playlist's `included`**, which has the
  schedule applied. `GET /screen` doesn't. 0 means panels off, interruptions included.
- **A 401 can be temporary:** it also means the screen is soft-deleted, and restoring it
  within 30 days makes the token work again. Back off and retry; don't give up.
- **Headline rotation is worked out from the clock**, so devices sharing a screen stay in
  step. The clock has to be right (NTP, or the `Date` header).
- **Timeouts must allow for cold starts** on Laravel Cloud, and a timeout is a soft
  failure like any other.
- **Rate limit:** 60 requests a minute per device. A 30 s interruption poll plus playlist,
  views and assets fits easily.
- Each interruption poll can wake the API's compute, which costs money. **Decided
  2026-11-29:** the interval is a build setting, `api.interruptions_poll_s`, 30 in the
  example config. Raise it to save money; interruptions then start up to that much later.

### Templates the API serves (v1)

| Template | Device settings | Content (summary) | Prototype |
|---|---|---|---|
| `weather.today` | `accent_day`, `accent_night`, `details`, `detail_cycle_s`, `show_clock`, `animate_icon` | `location.name`, `units`, `current` (temp, feels_like, condition, label, is_day, humidity, wind), `today` (high, low, precip_chance, sunrise, sunset, …) | `weather_arduino` |
| `weather.forecast` | `highlight_today`, `precip_min_pct`, `style` | `days[]` (3–7): date, label, is_today, condition, high, low, precip_chance | none |
| `news.headlines` | `slide_ms`, `show_position`, `show_age`, `timer_bar` | `sources{}` (name, accent, logo asset), `headlines[]` (source, title ≤ 200, published_at, position, display_s) | `news_arduino` |
| `clock.cities` | `style` (`digital` / `analog`) | `cities[]` (1–4): name, timezone, `timezone_posix`, `utc_offset_s`. The device works out each time itself. | none |
| `monitor.site` | `show_response_time` | `sites[]` (1–8): name, status (`up` / `down` / `unknown`), `response_ms` | `monitor_arduino` (different scope) |
| `message.scroll` | `text_color`, `title_color`, `speed_px_s` | `title` (≤ 24, or null), `text` (1–500) | `hello_world_arduino` |
| `alert` | none | `title` (≤ 32), `message` (≤ 200, or null), `level`, `color`. Interruptions only. | none |

Weather icons use the shared `condition` codes in the API's
`docs/templates/weather-conditions.md`, each with a fallback to one of the prototype's
seven icons; unknown conditions draw as `cloudy`.

**Parked:** layouts that exist only in the prototypes, such as the `planner_arduino` day
planner, stay inactive until the API has a template for them (`planner.day` is on its
"Later" list). Their drawing code is still mined for components (the calendar page, for
example).

---

## 4. Firmware design

### Decisions

| Decision | Choice |
|---|---|
| Templates | Fixed at build time. Changing them means a new build and flash. |
| Where templates are defined | A shared repository, **marquee-templates** (section 5), used by both the API and the firmware |
| How the firmware draws them | A **component library** in C++ (clocks, icons, text, bars…). Templates are compositions of components; their layouts are **turned into C++ at build time** (no layout interpreter on the device). |
| Components | Versioned (`clock.analog@1`). The catalog is part of marquee-templates; the firmware implements it. |
| Toolchain | `arduino-cli`, esp32 core 3.3.13 (as the prototypes), driven by a `build.sh` that generates code first. Not PlatformIO: its official ESP32 platform lags core 3.x. |
| Generators | Python 3.12+, run with `uv` or pip (PyYAML, `jsonschema`) |
| Configuration | `marquee.config.toml` (committed) + `secrets.toml` (gitignored), turned into `config.h` / `secrets.h` by `build.sh`. TOML, not YAML: Python reads it without packages, so a firmware build needs only Python, git and arduino-cli. |
| Panel size | From the build config, not the API. A different `width_px`/`height_px` from the screen is logged as a warning. |

Someone else can fork marquee-templates, change layouts or the theme, point their
`marquee.config.toml` at the fork and build, keeping the API, player, networking and
components as they are (see [Contract and presentation](#contract-and-presentation)).

### Configuration

**`marquee.config.toml`** (committed; what someone edits to set up a build): panels
(size, how many in a row, panel clock, starting brightness), board preset and pin
overrides, the API (`timeout_s`, `interruptions_poll_s`; the server's address, `api_url`,
is in `secrets.toml`, so nobody builds against someone else's server), NTP servers and a
fallback time zone, and where templates come from (`git` + `ref`, or `path`) and which
theme. See the file itself and the README.

**`secrets.toml`** (gitignored; `secrets.example.toml` is committed): Wi-Fi name and
password, device token.

A setup portal on the device (Wi-Fi, URL and token from a phone) could replace
`secrets.toml` later, so one build could be shared without recompiling.

### Build

`build.sh` runs `tools/configure.py`, then `arduino-cli compile --clean` with
`-DS3_LCD_DIV_NUM`, and (`./build.sh upload`) uploads to the first `/dev/cu.usbmodem*`.
`configure.py`:

1. Reads and checks `marquee.config.toml` and `secrets.toml` (an upload needs secrets; a
   compile warns).
2. Finds marquee-templates: fetches the configured `ref` into `.cache/`, or uses `path`.
3. Copies its committed `generated/cpp` and the chosen theme into `src/templates/`. The
   firmware never runs the generators: marquee-templates' CI keeps `generated/` current.
4. Writes `src/generated/config.h` and `secrets.h`.

A missing component implementation fails at link time with the component's name.

### Shape

```
marquee/
  marquee.ino              # setup() / loop(): wires the pieces together
  marquee.config.toml
  secrets.example.toml     # secrets.toml is gitignored
  build.sh
  tools/configure.py
  src/core/
    display.*              # HUB75 setup, PSRAM canvas, blit, brightness
    net.*                  # Wi-Fi (re)connect, NTP, HTTPS with PSRAM TLS
    api.*                  # playlist / view / interruption / asset requests, ETags, backoff
    player.*               # playlist runner: timing, prefetch, stale/skip, interruptions
    assets.*               # RGB565 asset cache by hash, in PSRAM
    status_screen.*        # connecting / no playlist / API down
  src/components/          # implementations of components.yaml, one file per component
    clock_digital.cpp
    clock_analog.cpp
    weather_icon.cpp
    ...
  src/generated/           # written by configure.py: config.h, secrets.h (gitignored)
  src/templates/           # copied from marquee-templates: structs, parsers, layouts,
                           # component props, theme, renderer registry (gitignored)
  README.md
```

### Key choices carried over

- **Rendering:** single buffer plus a full-screen `GFXcanvas16` in PSRAM. A network task on
  core 0 fetches the playlist, prefetches the next item's data, polls interruptions and
  downloads assets; the render loop on core 1 never blocks on the network.
- **Template registry:** generated from the compiled templates. It maps `template@version`
  to a layout and builds the `X-Matrix-Templates` header, so they can't disagree.
- **Parsing:** ArduinoJson into PSRAM, then into generated per-template structs, so
  components never touch JSON.
- **Caching:** last good view data per item ID (with `data_as_of`), last good playlist,
  assets by hash.
- **Clock:** `configTzTime()` with the screen's `timezone_posix`, falling back to the HTTP
  `Date` header.

---

## 5. marquee-templates (shared repository)

### Contract and presentation

Each template has two parts:

| Part | Contents | Used by | Safe to change in a fork? |
|---|---|---|---|
| **Contract** | Content schema, settings schema, defaults, which settings go to the device, version | API, firmware, previewer | **No.** The API builds content from it, so changing it means changing the API. |
| **Presentation** | Layout (components, regions, bindings) and theme (palette, fonts, color scales) | Firmware, previewer | **Yes.** The API never sees it. |

A theme restyles everything at once; a layout rearranges one template. A device setting
from the playlist (such as `accent_day`) wins over the theme's value for the same thing.

### Layout

```
marquee-templates/
  components.yaml             # catalog: component@version, inputs, size, behavior
  themes/default.yaml         # palette, fonts by role, temperature color scale
  templates/
    clock.cities/v1/
      contract.yaml           # content + settings schemas, defaults, device-setting flags
      layout.yaml             # composition
    ...
  generators/                 # Python: contract -> PHP / TS / C++; layout, components, theme -> C++
  generated/                  # committed with each change; CI fails if it's out of date
    php/ ts/ cpp/
```

The API and the firmware each pin a tag. The API pulls the generated PHP in with Composer;
the firmware's `build.sh` checks out the tag. Only someone changing templates runs the
generators themselves.

### Component catalog (`components.yaml`)

The catalog is the spec the firmware implements, as `openapi.yaml` is for the API. For
each component, the generator writes a props struct and a draw function's declaration;
the firmware defines the function, so a mismatch doesn't compile.

```yaml
schema: 1

types:
  color: { format: "#RRGGBB" }
  font:  { enum: [tiny, small, medium, large, xlarge] }    # firmware fonts, by role
  asset: { format: rgb565le, fields: [url, width, height, hash] }
  tz:    { format: posix_tz }

containers:                     # layout building blocks, not drawn themselves
  row:      { children: many }
  column:   { children: many }
  repeat:   { over: list, children: one }                  # one copy per item, sized evenly
  stack:    { children: many }                             # overlap
  sequence: { over: list, duration_from: field, transition: [cut, slide_up] }   # headlines

components:
  clock.analog:
    version: 1
    summary: Round face with hour and minute hands
    size: { min: [24, 24], natural: [44, 44], aspect: square }
    inputs:
      tz:          { type: tz, required: true }
      second_hand: { type: bool, default: false }
      face_color:  { type: color, theme: clock.face }
      hand_color:  { type: color, theme: clock.hands }
    behavior: { ticks: 1s }
```

- `inputs` let the generator check bindings (field exists, types match, required set).
- `theme:` names the theme value used when a layout sets none.
- `size` lets the generator warn when a region is too small for a build's panels.
- `behavior` tells the player how often to redraw (`ticks`, `animates`, `frame_synced`)
  and records hardware limits (`avoid_rows: [32]` for the 1/32-scan scroll split).

Adding a component: catalog entry first (in marquee-templates), then the implementation
(in the firmware).

### First component inventory

| Component | Used by | From the prototypes |
|---|---|---|
| `text.label` | every template | all sketches' `text()` helpers |
| `text.wrap` (fits a font, falls back to a smaller one) | `news.headlines` | `news_arduino` |
| `text.scroll` (always, or only when it doesn't fit) | `message.scroll`, `alert` | `hello_world_arduino` (frame-synced) |
| `text.relative_time` ("12m ago") | `news.headlines` | `news_arduino` |
| `text.rotator` (cycles values) | `weather.today` detail line | `weather_arduino` |
| `temperature` (colored by value, degree mark) | `weather.today`, `weather.forecast` | `weather_arduino` |
| `weather.icon` (animated or static, any size) | `weather.today`, `weather.forecast` | `weather_arduino` |
| `clock.digital` | `clock.cities`, `weather.today` | `planner_arduino` |
| `clock.analog` | `clock.cities` | new |
| `image.asset` (RGB565 logo) | `news.headlines` | `news_arduino` |
| `bar.timer` | `news.headlines` | `news_arduino` |
| `bar.color` (solid block) | `alert` | new |
| `status.dot` | `monitor.site` | `monitor_arduino` |
| `calendar.page` | parked (`planner.day`) | `planner_arduino` |

### Milestones

1. **marquee-templates skeleton:** definition schemas, the seven contracts ported from the
   API's `docs/templates`, `components.yaml` v1, the default theme, Python generators
   (`uv`), CI that checks the definitions, that `generated/` is current, and that the
   generated C++ compiles. **Done 2026-11-29** (layouts not yet).
2. **Firmware skeleton:** `build.sh`, config and secrets → headers, display init, status
   screen, Wi-Fi + NTP, HTTPS with PSRAM TLS (production is HTTPS). **Done 2026-11-29**;
   on the panels since 2026-11-30.
3. **API client:** playlist, views, interruptions, assets; ETags; generous timeouts; 401 /
   429 handling; serial logging. **Done 2026-11-29.**
4. **Player:** placeholder rendering (template name + countdown), real durations,
   prefetch, stale and skip rules, interruptions cutting in, brightness 0. **Done 2026-11-29** (tested on a desktop
   computer, with real components in place of placeholders; on the panels since 2026-11-30).
5. **Components and generated layouts**, simplest first to prove the pipeline end to end:
   `message.scroll` and `alert`, then `clock.cities`, `weather.today`, `weather.forecast`,
   `monitor.site`, `news.headlines`. **Done 2026-11-29**, with `repeat`, `sequence` and
   `choose` in the layout format, and the logo cache (every preview matches the
   firmware's components; on the panels since 2026-11-30). `calendar.page` and `text.rotator` wait
   for a layout that uses them.
6. **API adoption:** the API uses the generated PHP from a marquee-templates tag in place
   of the hand-written contract parts of `app/Templates`.
7. **Hardening:** memory watermark in the status line, Wi-Fi and API outage recovery, long
   soak test. **Done 2026-11-30** on the desktop: watchdog, backoff, Wi-Fi resets and
   last-resort restarts with the reason kept, memory and stack watermarks, clearer status
   screen, and a six-hour soak test (an 18-hour run held steady at 10 to 14 live blocks).
   On the panels: 25 hours without a restart (2026-12-01), free memory steady at about
   55 KB (lowest 49.6 KB).

The previewer (firmware components compiled to WebAssembly, on the API's roadmap) builds
on the same generated code later.

### Open questions

- **Layout expressions:** settled for now: conditions (`when` / `unless`, comparisons
  between values, lists for "all of them"), `choose` to pick between children, formats
  for text, and keyed lookups. Anything more should become a component input.
- **What the generated PHP covers:** the API's template classes also hold web UI
  concerns (`presentSettings()`, summaries, field names). Likely a generated base class
  per template plus a hand-written subclass.
- **Interruption polling while dark:** also skip polls while brightness is 0? (The
  interval itself is a build setting; see section 3.)
- **Buttons:** done: UP and DOWN go to the next and previous item.
- **Other display sizes on real panels:** done 2026-12-01, by setting `panels_x` to 3, 2
  and 1 on the four-panel build. Changes from it: four city clocks on three panels use the
  2 x 2 grid (layouts can test `content.cities.count`); news on two panels is the headline
  alone, full width, and on one panel the headline scrolls up (`text.scroll_up`); site
  names scroll on one panel. Still open: on two and three panels the site monitor's
  UP/DOWN column is sized for response times, so long names scroll even with times off.
  Two rows of panels (`panels_y`) not tried.
- **News logos on the server:** the API keeps converted logos on the server's local disk,
  which Laravel Cloud probably wipes on deploys (seen 2026-12-01: 404 for both logos).
  Move them to object storage, and rebuild a missing bitmap from its original.
- **Transitions between playlist items:** a cut for now?
- **Prototype retirement:** keep the `MatrixTest` sketches as references once their
  drawing code moves into components?
- **Provisioning:** build-time `secrets.toml` now; a setup portal later?

