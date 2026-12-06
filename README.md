# Van Monitor

ESP32-S3 monitoring application for a campervan, built on the [embedded-framework](./framework) submodule.

## Hardware

Two boards are supported, chosen at build time (menuconfig: **Van Monitor → Target board**).
Pins for each live in `components/board/Board.hpp`.

| | ESP32-S3-Touch-LCD-2 (default) | ESP32-S3-Touch-LCD-3.5 |
|---|---|---|
| Display | ST7789T3 — 240 × 320, SPI | ST7796S — 320 × 480, SPI |
| Touch | CST816D — I²C | FT6336U — I²C |
| LCD / touch reset | GPIO0 (shared) | TCA9554 expander EXIO1 (shared) |
| IMU | QMI8658 — I²C | QMI8658 — I²C |
| Water sensor input | GPIO10 (ADC1) | IO17 (ADC2, header J8 pin 15) |

- LCD-2: https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-2 (sourced via SpotPear)
- LCD-3.5: https://docs.waveshare.com/ESP32-S3-Touch-LCD-3.5 — not the similarly named
  ESP32-Touch-LCD-3.5, which uses an original ESP32 and a different pinout.
- Schematics for both are in `docs/`.

## Features

### Implemented

- **Internal temperature** — ESP32-S3 internal sensor exposed at `GET /app/api/temperature` → `{"celsius": 42.5}`
- **Embedded web UI** — served from LittleFS; root `/` redirects to `/app/ui/`
- **Touch display UI** — LVGL dark-theme UI; three pages: Dashboard, Calibrate, System. Same layout on both boards, scaled to the panel
  - Frame buffers in PSRAM; DMA buffers in internal SRAM
  - Auto-dims after 30 s inactivity; brightens on touch
- **Tilt / level display** — crosshair widget on the Dashboard shows van pitch and roll in real time
  - Dot colour: green ≤ 1°, amber 1–3°, red > 3°; degree readouts below the widget
  - **Zero calibration** — hold the Zero button (1.5 s) on the Calibrate screen to store the current orientation as level; one press calibrates whichever axis the device is currently dominant on. Zero the device in two different orientations (e.g. portrait mount and flat) and it will work correctly in any installed orientation.
- All framework features: Wi-Fi provisioning, mDNS, OTA with rollback, per-device TLS, NVS-backed network store

### Planned

1. **Water level sensor** — 4–20 mA current loop, 0–2 m range, shunt resistor to ADC
   - 2-point calibration (Empty / Full buttons at known states)
   - Formula: `level_m = (voltage - 0.6) / 2.4 * 2.0`
2. **Venus OS MQTT** — subscribe to battery SOC and solar yield from a Venus OS broker (port 1883)
   - Publish water level; send keepalive every ~60 s to `R/<portal_id>/keepalive`
3. **OTA pull** — pull firmware from GitHub Releases, triggered via MQTT topic

## Repository layout

```
CMakeLists.txt          Top-level ESP-IDF project
partitions.csv          Flash partition table (source of truth)
sdkconfig               Committed build configuration for the LCD-2 (source of truth)
sdkconfig.lcd35         Committed build configuration for the LCD-3.5
sdkconfig.defaults      Regeneration baseline
sdkconfig.defaults.lcd35  LCD-3.5 overlay (board choice + extra fonts)
version.txt             Semver string read by ESP-IDF into PROJECT_VER

components/
  board/Board.hpp       Per-board pins and hardware facts (selected by Kconfig)
  display/              LVGL display stack: DisplayContext, Theme, screens, drivers
docs/                   Board schematics

framework/              Embedded-framework git submodule
  components/           Framework components (auth, OTA, Wi-Fi, HTTP, …)
  docs/                 Framework documentation

main/                   Application code
  app_main.cpp          Entry point
  ApplicationContext     Wires app handlers into the framework
  LoggingConfig          Per-tag log level setup
  app/
    TemperatureHandler   GET /app/api/temperature
  app_files/
    AppFileTable         Embedded file registry
    files/               Web UI assets (HTML, CSS, JS, favicon)
```

## Partition layout

```
nvs         data  nvs       0x009000    24 KB   NVS key-value store
otadata     data  ota       0x00F000     8 KB   OTA boot-slot selection
factory     app   factory   0x020000     4 MB   Factory image (USB flash only)
ota_0       app   ota_0     0x420000     4 MB   OTA slot 0
ota_1       app   ota_1     0x820000     4 MB   OTA slot 1
assets_fs   data  littlefs  0xC20000     2 MB   Embedded web UI and static assets
```

## Getting started

See [`framework/docs/new-machine-setup.md`](framework/docs/new-machine-setup.md) for a full guide to cloning, IDE import, build, and flash.

### Clone (with submodule)

```sh
git clone --recurse-submodules <repo-url>
```

Or if already cloned:

```sh
git submodule update --init --recursive
```

### Build

| Board | Command | Output |
|---|---|---|
| ESP32-S3-Touch-LCD-2 (default) | `idf.py build` | `build/` |
| ESP32-S3-Touch-LCD-3.5 | `idf.py -B build-lcd35 -DBOARD=lcd35 build` | `build-lcd35/` |

Each board has its own build directory, so both can be built side by side. The
post-build step copies `my_app.bin` to `my_app-<version>.bin` in that directory.

### Flash

```sh
# LCD-2
idf.py -p /dev/ttyACM0 flash monitor

# LCD-3.5
idf.py -B build-lcd35 -DBOARD=lcd35 -p /dev/ttyACM0 flash monitor
```

If both boards are plugged in, the second one is usually `/dev/ttyACM1`.

### OTA update

Devices pull updates from the latest GitHub release (see [Releasing](#releasing)), each
fetching the file for its own board. To push a build by hand instead, upload the
binary **for that board** via the firmware page in the web UI, or:

```sh
curl -X POST https://<device>.local/framework/api/firmware/upload \
     -H "Content-Type: application/octet-stream" \
     --data-binary @build/my_app-<version>.bin        # LCD-2
#    --data-binary @build-lcd35/my_app-<version>.bin  # LCD-3.5
```

Don't load the other board's firmware: its pins are wrong for this board, so the
display and touch won't work and it may not boot cleanly. Reflash the right build over USB.


## API routes

| Method | Path | Description |
|---|---|---|
| GET | `/app/api/temperature` | Internal chip temperature in °C |

Framework routes (provisioning, OTA, device info, etc.) are documented in [`framework/docs/api-reference.md`](framework/docs/api-reference.md).

## Adding a new API handler

1. Declare the handler class in `main/app/`.
2. Add it as a member of `ApplicationContext` (after `fw_` in declaration order).
3. Register it in `ApplicationContext::start()` with `fw_.addRoute(...)`.

See `TemperatureHandler` as a reference.

## Maintainers

### Releasing

Releases are built by GitHub Actions (`.github/workflows/release.yml`) when a `v*` tag
is pushed. The workflow checks the tag matches `version.txt`, builds both boards and
publishes:

| Asset | Contents | Pulled by |
|---|---|---|
| `firmware-lcd20.bin` | LCD-2 build | LCD-2 devices on v0.1.5 and later |
| `firmware-lcd35.bin` | LCD-3.5 build | LCD-3.5 devices |
| `firmware.bin` | Copy of the LCD-2 build | LCD-2 devices on v0.1.4 and earlier |
| `version.txt` | Release version | All devices, to decide whether to update |

`firmware.bin` keeps older LCD-2 units able to update: once they are on v0.1.5 or later
they switch to `firmware-lcd20.bin`. It can be dropped from the workflow once no
device is older than that.

Steps:

1. Build and flash both boards and check them on hardware.
2. Bump `version.txt` (e.g. `0.1.5`), commit and push to `main`.
3. Tag and push the tag:

   ```sh
   git tag -a v0.1.5 -m "<summary>"
   git push origin v0.1.5
   ```

### How board selection works

- **Kconfig** — `main/Kconfig.projbuild` defines the *Target board* choice
  (`CONFIG_VAN_MONITOR_BOARD_LCD_2` / `CONFIG_VAN_MONITOR_BOARD_LCD_3_5`).
- **CMake** — `-DBOARD=lcd35` in the top-level `CMakeLists.txt` switches the build to
  `sdkconfig.lcd35` and layers `sdkconfig.defaults.lcd35` on top of `sdkconfig.defaults`.
  No `BOARD`, or `BOARD=lcd2`, uses `sdkconfig`.
- **Pins and hardware facts** — `components/board/Board.hpp`, one block per board: LCD and
  I²C pins, panel resolution and mirroring, IMU mounting, water-sensor ADC channel and
  the OTA asset name. Code reads these instead of hard-coding pins.
- **Drivers** — `DisplayContext.cpp` picks the panel and touch driver per board: ST7789 +
  CST816D on the LCD-2; ST7796 (`espressif/esp_lcd_st7796`) + FT6336U + TCA9554 reset on
  the LCD-3.5. The ST7796 component is always pulled in, so `dependencies.lock` is the
  same for both builds.
- **Layout** — screens are written against 240 × 320. `Theme.hpp` scales every coordinate
  with `SX()` (horizontal), `SY()` (vertical) and `SU()` (square items), and maps
  `FONT_10()`…`FONT_22()` to larger fonts on the LCD-3.5. On the LCD-2 these are the
  identity, so its layout is unchanged. Use them for any new UI.

### Keeping the two sdkconfigs in step

`sdkconfig.lcd35` is `sdkconfig` with only the board choice and three fonts
(Montserrat 18, 20 and 30) changed. After changing a shared setting in menuconfig for one
board, make the same change for the other, then compare them:

```sh
diff <(grep -v '^#' sdkconfig) <(grep -v '^#' sdkconfig.lcd35)
```

Only the board and font lines should differ.

### Board-specific gotchas

- **LCD-2:** GPIO0 is both LCD and touch reset. The LCD driver pulses it; don't configure
  it again in touch or other code.
- **LCD-3.5:**
  - LCD and touch reset are both on TCA9554 EXIO1, so I²C has to start before the panel.
  - The panel needs `LCD_MIRROR_X`. Set it in `disp_cfg.rotation` as well, because
    `esp_lvgl_port` re-applies rotation and mirroring to the panel when the display is added.
  - The IMU is mounted rotated 180°, so raw X and Y are negated (`IMU_ROTATED_180`).
  - The water sensor is on ADC2, which Wi-Fi shares, so reads can time out and are retried.
  - GPIO0 is the BOOT button.

### Updating the framework submodule

The framework is pinned to a release tag. OTA per-board assets need v0.2.30 or later.

```sh
cd framework
git fetch --tags
git checkout v0.2.30
cd ..
git add framework
git commit -m "Bump framework to v0.2.30"
```

Framework release steps are in
[`framework/docs/maintainer-guide.md`](framework/docs/maintainer-guide.md).
