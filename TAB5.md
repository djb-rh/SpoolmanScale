# SpoolmanScale on the M5Stack Tab5

This branch runs [SpoolmanScale](https://github.com/Niko11111/SpoolmanScale) on an
[M5Stack Tab5](https://docs.m5stack.com/en/core/Tab5) (ESP32-P4, 5" 1280×720 touch screen) with two
off-the-shelf M5 units in place of the bare PN532 and NAU7802 boards: a **Unit RFID2** for the tags and a
**Unit Weight I2C** for the load cell. With a Grove hub the three plug together with ready-made cables.

It is the same firmware as upstream with a second hardware layer underneath. The 480×320 interface is drawn at
exactly twice its size, and the 320 pixels left over on the right become a **side panel** that another machine
on your network can fill with status cards and buttons (see [below](#the-side-panel)).

> [!NOTE]
> This is a personal port, built for and tested on one scale. It is based on upstream **v0.8.3**; upstream's
> `dev` branch has moved on a long way since and this branch has not been rebased onto it yet. Upstream supports
> the WT32-SC01 Plus only, so please bring Tab5 problems to
> [this fork's issues](https://github.com/djb-rh/SpoolmanScale/issues) and not to the upstream project.

## What you need

| Part | Notes |
|---|---|
| M5Stack Tab5 | |
| M5 Unit RFID2 (WS1850S) | I2C address 0x28 |
| M5 Unit Weight I2C | I2C address 0x26; firmware 4 on the one tested |
| Beam load cell | 2 kg tested, wired to the weight unit |
| A way to join the two units to the Tab5 | A passive Grove hub on Port A, or wires to the M5-Bus socket on the back |
| A filament manager on your network | Spoolman is the one tested here. See upstream's [server setup](README.md#server-setup) |

There are no printable parts in this repository. The housing on my own scale is a remix of someone else's
model that is licensed for personal use only, so I cannot share it.

## Wiring

Both units sit on one I2C bus at 100 kHz. The firmware looks for them in two places when it starts and uses
whichever answers, so the same firmware serves both.

### On the M5-Bus socket (the built scale)

The 30-pin socket on the back of the tablet needs **four** connections, and each of them takes one wire from
each unit:

| M5-Bus pin | M5Stack's name | Used as | Wire on each unit's Grove cable |
|---|---|---|---|
| **1** | GND | Ground (pins 3 and 5 are ground too) | black |
| **20** | G4 | SCL, the I2C clock | white |
| **22** | G48 | SDA, the I2C data | yellow |
| **28** | 5V | 5 V out to both units | red |

Nothing else on the socket is connected.

<img src="images/tab5_m5bus_wiring.svg" alt="The Tab5's 30-pin M5-Bus socket with all pins named. Pin 1 is ground, pin 20 (G4) is SCL, pin 22 (G48) is SDA and pin 28 is 5 V out; each goes to both the Unit RFID2 and the Unit Weight I2C." width="900">

- Pin 28 is a 5 V output that the firmware switches on at start-up. It is the same switched rail that feeds
  Port A, and it does not power the tablet.
- Pins 17 and 18 (G31 and G32) are the tablet's own internal bus, with the touch screen on it. Leave them
  unconnected.
- The pin numbers and names are from [M5Stack's pin map](https://docs.m5stack.com/en/core/Tab5), which also
  shows where pin 1 sits on the socket.
- The load cell goes to the weight unit's own terminals, not to the tablet.

### On Port A (the bench)

The red Grove socket on the side carries the same bus: SDA on G53 (yellow), SCL on G54 (white), plus 5 V and
ground. There are two units and one socket, so this needs a Grove hub or a Y cable.

The M5-Bus pins are tried first, then Port A. The start-up log says which one was found:
`I2C_EXT on the M5-Bus plug (G48/G4)` or `I2C_EXT on Port A (G53/G54)`.

## Flashing

Each [release](https://github.com/djb-rh/SpoolmanScale/releases/latest) carries two files:

| File | For | Where it goes |
|---|---|---|
| `SpoolmanScale-Tab5-<version>-full.bin` | A tablet that has never run this firmware | Over USB, at address `0x0` |
| `SpoolmanScale-Tab5-<version>-update.bin` | A scale that already runs it | Over Wi-Fi, or over USB at address `0x10000` |

**First flash, over USB.** You need Espressif's [esptool](https://docs.espressif.com/projects/esptool/)
(`pip install esptool`, version 5 or later). Plug the Tab5 into your computer with a USB-C cable, then:

```bash
esptool --chip esp32p4 write-flash 0x0 SpoolmanScale-Tab5-v0.8.3-tab5.2-full.bin
```

This replaces whatever is on the tablet, M5's demo included, and clears any settings from an earlier
SpoolmanScale. The full file is the four parts PlatformIO writes (boot loader, partition table, boot
selector, firmware) laid end to end at their addresses. I have flashed the four parts separately many times;
I have not yet flashed them as this one file.

**Updates** keep your settings. Over Wi-Fi, switch on maintenance in the scale's web settings and either
upload the update file on the firmware page, or use the script from this repository, which needs nothing but
Python:

```bash
tools/ota_upload.py spoolmanscale.local SpoolmanScale-Tab5-v0.8.3-tab5.2-update.bin
```

The Tab5's Wi-Fi link tends to drop a large upload that arrives in one burst, and the script sends it in
small paced pieces. Run it from a machine on a cable if yours is on poor Wi-Fi. Or over USB:

```bash
esptool --chip esp32p4 write-flash 0x10000 SpoolmanScale-Tab5-v0.8.3-tab5.2-update.bin
```

### Building it yourself

With [PlatformIO](https://platformio.org/); the first build downloads the ESP32-P4 toolchain and takes a
while.

```bash
git clone https://github.com/djb-rh/SpoolmanScale.git
```

```bash
cd SpoolmanScale
```

```bash
pio run -e tab5
```

```bash
pio run -e tab5 -t upload
```

`upload` writes all four parts over USB. On my tablet it once left the USB port unresponsive afterwards, and
pressing the reset button brought it back. The same thing by hand, with the `esptool` that PlatformIO
installed (replace the port with yours):

```bash
~/.platformio/penv/bin/esptool --chip esp32p4 --port /dev/cu.usbmodem101 -b 921600 write-flash 0x2000 .pio/build/tab5/bootloader.bin 0x8000 .pio/build/tab5/partitions.bin 0xe000 ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin 0x10000 .pio/build/tab5/firmware.bin
```

The build also leaves the two release files in `.pio/build/tab5/`: `firmware.factory.bin` is the full file
and `firmware.bin` the update.

**Update via GitHub.** From build 2 (`v0.8.3-tab5.2`) on, the scale's own update check and the
"Update via GitHub" buttons, on the device and in the web interface, look at this fork's releases and fetch
the update file from them. A Tab5 build refuses any release that is not a Tab5 build, so the original
project's images, which are for another chip, cannot get onto it this way.

> [!WARNING]
> **Build 1 (`v0.8.3-tab5.1`) still looks at the original project's releases.** Do not use "Update via
> GitHub" on it, even though it offers an update. Move to build 2 or later with the update file, as described
> above. The upstream Web Flasher does not apply to the Tab5 at all.

Tab5 builds are numbered behind the upstream version they are made from: `v0.8.3-tab5.2` is the second Tab5
build of v0.8.3.

The tablet's Wi-Fi comes from its second chip, an ESP32-C6. The one tested here runs co-processor firmware
2.12.13; I have not tried this build against the older version the tablet shipped with.

## First start

Set-up is the same as upstream: language, Wi-Fi and the server address on the touch screen, then
**Settings → Scale → Calibration** with a known weight. Upstream's
[documentation](https://niko11111.github.io/SpoolmanScale-Docs/) covers all of it; skip the wiring and
enclosure chapters, which are for the other board.

## What is different on the Tab5

Seen working on my scale: start-up, touch, every screen I use, Wi-Fi, Spoolman, reading Bambu Lab tags,
"Create from tag", weighing and calibration, the web interface, updates over Wi-Fi and over USB.

| | On the Tab5 |
|---|---|
| Screen | The 480×320 interface at 2×, sharp, at the left edge. Nothing has been laid out again for the larger panel |
| Side panel | New, in the spare 320×720 on the right |
| Bluetooth label printing | **Not available.** The Bluetooth library upstream uses does not build for the ESP32-P4 |
| SD card logging | **Not available.** The Tab5's card slot is wired differently and is not used; the log goes to internal memory and can be read in the browser as usual |
| Deep sleep | **Not available.** The sleep timeout turns the backlight off and everything keeps running; a touch or a spool set down brings it back |
| Update via GitHub | From this fork's releases, from build 2 on. See the warning above for build 1 |
| Web Flasher | Does not apply; it is for the other board |
| Writing NTAG tags | In the code, **not tested** |
| FilaMan and BamBuddy | Unchanged code, **not tested** on this board |
| MIFARE Classic and NTAG stickers from other makers | **Not tested** |
| Reader reset test in the diagnosis screens | Not applicable: the RFID2 has no reset wire |
| Name on the network | `spoolmanscale.local` as upstream; mDNS announces the model as `M5Stack-Tab5` |

The WT32-SC01 Plus build (`pio run -e wt32-sc01-plus`) still compiles from this branch and is not meant to
behave any differently, apart from the two general changes at the end of this page.

## The side panel

The column on the right shows up to twelve cards: a mark, a title, one or two lines of text, and, where a
card wants one, a button. The scale has no idea what the cards mean. Something else on your network (I use
Home Assistant) pushes them as JSON and decides what is worth showing; on mine that is whether each printer's
bed has been cleared, spools that are running low, and loaded spools that have never been weighed.

Each level has its own shape as well as its own colour, so the cards read the same without colour: a tick in
a circle (`ok`), an exclamation mark in a triangle (`warn`), a cross in a square (`alert`), an "i" in a ring
(`info`).

### Switching it on

The panel accepts cards from **one** address, which you store on the scale. With the configuration switch on
in the scale's web settings:

```bash
curl -X POST -H "Content-Type: text/plain" --data "192.168.1.10" http://spoolmanscale.local/api/panel/source
```

An empty body switches the panel off again. `GET /api/panel/source` shows the address and the age of the
last feed. Once a source is set, the scale keeps its web server listening even with the web interface
switched off, because the feed arrives through it; the pages themselves stay behind their switches.

### The feed

`POST /api/panel` with a JSON body, from the stored address:

```json
{
  "title": "Shop",
  "port": 8123,
  "ttl": 180,
  "items": [
    {
      "title": "Printer 1",
      "text": "Bed NOT ready",
      "sub": "Finished: bracket v3",
      "level": "warn",
      "action": { "label": "Bed cleared", "path": "/api/webhook/your-webhook-id", "confirm": true }
    },
    { "title": "Spool 34", "text": "Low: 54 g left", "sub": "Bambu PLA Black", "level": "alert" }
  ]
}
```

| Field | Meaning |
|---|---|
| `title` | Heading of the column, up to 27 characters |
| `port` | The port buttons call on the source machine. 80 when left out |
| `ttl` | Seconds the feed counts as current; after that the footer changes from "Updated ..." to "No update for N min". 180 when left out, 10 at least |
| `items[].title` | Up to 27 characters |
| `items[].text` | Up to 71 characters, wrapped over two lines |
| `items[].sub` | Up to 71 characters on one line, in the same type; what does not fit is cut with "..." |
| `items[].level` | `ok`, `warn`, `alert` or `info` (the default) |
| `items[].action` | Optional button: `label` (up to 27 characters, "OK" when left out), `path` (must start with `/`, up to 159 characters), `confirm` (ask for a second tap within 5 seconds) |

Text is reduced to plain ASCII and the body may be 8 kB at most. A card with neither title nor text is
skipped, and anything after the twelfth card is dropped. Cards that do not fit on one screen are paged, with
a "N more >" bar at the bottom. Send the whole list every time; each feed replaces the last, and an empty
list shows "All clear".

### Buttons

A pressed button sends `POST http://<source>:<port><path>` with the body `{"source":"side_panel"}` and shows
"Done" or "Failed" (with the HTTP code) for a few seconds. It can only ever call the address the cards came from, so a feed cannot
point the scale at a third machine.

### How far to trust it

The feed is refused from every address but the stored one, and from any request a browser page sent (one
carrying an `Origin` header). That is all the protection there is: no password, no encryption, plain HTTP.
It is meant for a home network you trust, and for buttons whose worst case is harmless.

Two more routes exist for trying a feed out from a desk, both behind the maintenance switch:
`GET /api/panel.bmp` returns a picture of the column (it takes about 14 seconds, and the scale does nothing
else meanwhile), and `POST /api/panel/tap?x=..&y=..` presses a point in it.

### A Home Assistant example

In `configuration.yaml`, a command that sends whatever it is given (the scale's address must be one Home
Assistant can reach):

```yaml
rest_command:
  scale_panel:
    url: "http://192.168.1.50/api/panel"
    method: post
    content_type: "application/json"
    timeout: 5
    payload: "{{ panel | to_json }}"
```

and an automation that builds the cards once a minute and whenever something changes. This one shows a
single helper, with a button that calls a webhook to turn it on:

```yaml
alias: Scale side panel
mode: single
max_exceeded: silent
triggers:
  - trigger: time_pattern
    minutes: "/1"
  - trigger: state
    entity_id: input_boolean.printer_bed_ready
actions:
  - variables:
      panel: >-
        {% set ready = is_state('input_boolean.printer_bed_ready', 'on') %}
        {% set card = {'title': 'Printer', 'text': 'Bed ready', 'level': 'ok'} if ready else
           {'title': 'Printer', 'text': 'Bed NOT ready', 'level': 'warn',
            'action': {'label': 'Bed cleared', 'path': '/api/webhook/your-webhook-id', 'confirm': true}} %}
        {{ {'title': 'Shop', 'port': 8123, 'ttl': 180, 'items': [card]} }}
  - action: rest_command.scale_panel
    data:
      panel: "{{ panel }}"
```

The webhook is a second automation with a webhook trigger (`local_only: true`) that turns the helper on.
Set the scale's source address to Home Assistant's.

## Other changes in this branch

Two changes are not specific to the Tab5:

- **Bambu "TPU for AMS" tags.** "Create from tag" found no density for them and reported "Lookup failed
  (HTTP 0)". This branch falls back to the base material and says so plainly when no density is known.
  Upstream's `dev` handles a missing density differently; the remaining gap there is reported as
  [issue 101](https://github.com/Niko11111/SpoolmanScale/issues/101).
- **`last_weighed` in Spoolman.** After the scale saves a weight to Spoolman it writes the time into the
  spool's extra field `last_weighed` (UTC, ISO 8601), creating the field if it is missing. That is what lets
  something else tell a weighed spool from an estimated one.

## Where the Tab5 code lives

Everything board-specific sits behind `BOARD_TAB5`; the original drivers are fenced off with
`#if !defined(BOARD_TAB5)` and are otherwise untouched.

| File | What it is |
|---|---|
| `src/hardware/display_tab5.cpp` | Screen, touch and backlight through M5Unified and M5GFX |
| `src/hardware/nfc_mfrc522.cpp` | A driver for the RFID2's WS1850S (an MFRC522 work-alike) over I2C |
| `src/hardware/scale_weight_i2c.cpp` | The Weight I2C unit, used as a plain ADC |
| `src/services/ble_service_off.cpp` | Stands in for Bluetooth |
| `src/services/side_panel.*`, `src/hardware/side_panel_tab5.cpp`, `src/web/web_side_panel.*` | The side panel |
| `tools/ota_upload.py` | The paced Wi-Fi uploader |
| `tools/tab5_wiring_svg.py` | Draws the wiring diagram above |
| `tools/tab5_release.sh`, `version_tab5.json` | Stages a release; the version file is what the scales' update check reads |

## Licence and thanks

GPL-3.0, like the project it is built on. All the credit for SpoolmanScale goes to
[Niko11111](https://github.com/Niko11111) and its contributors; if you find the scale useful, the upstream
README says how to support it. The register map for the weight unit comes from M5Stack's MIT-licensed
M5Unit-WeightI2C driver.
