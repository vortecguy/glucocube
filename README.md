# GlucoCube

**[Project page](https://vortecguy.github.io/glucocube/)** · [Download](../../releases/latest) · Install guides: [NM-TV-154](docs/INSTALL-NM-TV.md), [Smart Weather Clock](docs/INSTALL-SMART-WEATHER-CLOCK.md) · [Flyer (PDF)](docs/flyer.pdf)

Open-source firmware that turns a 1.54" desk display, the **NM-TV-154** (ESP32, with a touch spot) or the **"Smart Weather Clock"** (ESP8266), into a glucose monitor. It shows the current value, the trend arrow, the change since the last reading, and a 3-hour graph. It reads either **Dexcom Share** directly (no server needed) or a **Nightscout** site, including **Gluroo Global Connect**. From Nightscout or Gluroo it also shows boluses, carbs, active carbs, insulin on board and a one-hour forecast.

<p>
<img src="docs/screens/02-rising.png" width="200" alt="169 mg/dL rising, with a 3-hour graph">
<img src="docs/screens/01-steady.png" width="200" alt="A steady in-range reading with the clock">
<img src="docs/screens/04-falling.png" width="200" alt="53 mg/dL falling fast, shown in red">
<img src="docs/screens/07-stale.png" width="200" alt="A 23-minute-old reading, grayed out and crossed through, with NO NEW BG">
</p>
<p>
<img src="docs/screens/20-gluroo-meal.png" width="200" alt="Gluroo: rising after a meal, 49 g active carbs and 7.5 u on board, forecast line and carb and insulin curves">
<img src="docs/screens/21-gluroo-correction.png" width="200" alt="Gluroo: coming down after a correction bolus, estimate 102">
<img src="docs/screens/22-gluroo-forecast-low.png" width="200" alt="Gluroo: a lot of insulin on board, the forecast runs low">
<img src="docs/screens/23-gluroo-stale.png" width="200" alt="Gluroo: no new reading for 23 minutes, value crossed out, carbs and insulin grayed, gap hatched">
</p>
<p>
<img src="docs/screens/08-large-view.png" width="200" alt="Large view: 169 with the trend arrow and the time">
<img src="docs/screens/29-large-onboard.png" width="200" alt="Carbs and IOB view: 191, 49 g active carbs and 7.5 u insulin on board in big tiles">
<img src="docs/screens/33-scale-small-snack.png" width="200" alt="A 6 g snack and a 0.8 u bolus as bars on a 10 g scale">
<img src="docs/screens/34-scale-60g-meal.png" width="200" alt="A 60 g meal and a matching 12 u bolus drawn the same height">
</p>

> **Not a medical device.** GlucoCube is a hobby project. It is not approved or cleared by any regulator, and it is not affiliated with Dexcom, Gluroo, Nightscout or the clock's maker. It can show old, delayed or missing data. Never use it for treatment decisions or as your only alert. Keep using your Dexcom app and its alarms.

## The devices

Both have a 1.54" 240×240 colour screen and run the same GlucoCube features. The NM-TV adds a touch spot.

### NM-TV-154 (ESP32)

<img src="docs/img/nm-tv.png" width="420" alt="The NM-TV-154 running GlucoCube: touch spot on top of the case, LEDs above and below the screen">

Sold on Amazon as a **"Bit Coin Miner NM-TV"**: <https://www.amazon.com/dp/B0FKBDXXM3>. It is a white desk display with an ESP32, 4 MB of flash, a capacitive touch spot on top of the case and USB-C with a CH340 USB-serial chip. It ships with NMMiner firmware. The first install is over USB from Chrome or Edge; after that GlucoCube updates over WiFi. The LEDs above and below the screen are wired to power and stay on. See the [NM-TV install guide](docs/INSTALL-NM-TV.md).

### Smart Weather Clock (ESP8266)

The **"Smart Weather Clock"** (also sold as "Mini Clock") is an unbranded desk cube, about $11, with an ESP8266, 4 MB of flash, and USB-C for power only. Its stock firmware shows the time, the weather and GIFs.

GlucoCube was tested on two TAPDRA "Mini Clock" units from [Walmart](https://www.walmart.com/ip/seort/5366534943?selectedSellerId=101340848). Their stock firmware has an **ElegantOTA** update page, which is how GlucoCube gets installed, without opening the case. The [install guide](docs/INSTALL-SMART-WEATHER-CLOCK.md) shows how to check that you have the same model.

## What it shows

- The latest value in its range colour: green in range, yellow low or high, red urgent. Values Dexcom reports as out of sensor range show as `LOW` or `HIGH`.
- The trend arrow (double arrows for fast changes) and the change since the previous reading.
- A 3-hour graph with your target range shaded.
- The time, and how old the reading is. Old data never looks current:
  - after 10 minutes the age turns orange;
  - after 15 minutes (adjustable) the value is gray and crossed out, the arrow is hidden, **NO NEW BG** shows how long it has been, and the empty stretch of the graph is hatched;
  - after an hour the value is not shown at all (`---`).

### With Nightscout or Gluroo

- **Carbs** rise from the bottom of the graph as pink bars with their grams and food note; **boluses** hang from the top as blue bars with their size (automatic ones narrower). Both share one scale in grams: a bolus is drawn as the carbs it covers, units × carb ratio. So a bolus that matches its meal is exactly as tall as the meal, and a short blue bar is an under-bolus. Full height is the biggest entry on screen, and never less than 10 g, so a small snack still shows.

  <img src="docs/img/graph-scale.png" width="640" alt="A small snack on the 10 g minimum scale, and a 60 g meal with a matching 12 u bolus and a 15 g apple with only 1.5 u">
- Under the value, a pill shows **active carbs | insulin on board**. IOB is always Gluroo's own figure: the clock never counts it, so the insulin duration is set in one place, Gluroo. The pill turns gray, with **IOB old**, when Gluroo's figure is more than 10 minutes old by Gluroo's own time. A Nightscout site that sends no IOB gets active carbs only, and no estimate or forecast.
- **est** is where BG ends up once the active carbs and insulin have acted: BG + active carbs × correction factor ÷ carb ratio − IOB × correction factor. You can check it by hand.
- The graph runs an hour past now with a dotted **forecast** line. Along the bottom, a pink area shows carbs being absorbed and a blue line shows insulin acting, including basal above or below your scheduled rate. The insulin follows a standard rapid-acting curve, scaled from now on so the insulin still to act equals Gluroo's IOB. Where carbs outpace insulin the gap is bright pink.
- The forecast line and **est** answer different questions, so they rarely match. The line shows the next hour only, following when carbs absorb and when insulin acts. **est** is where BG ends up once all active carbs and insulin have finished, however long that takes. Carbs often act faster than insulin, so the line can run ahead of est, or behind it.
- Gluroo re-sends the last value with fresh timestamps while the phone is away from the sensor. GlucoCube spots these re-posts and ignores them, so a frozen value still counts as old.

> **The forecast and estimate depend on every carb being logged.** Unlogged snacks or drinks make them read low; exercise, illness and stress are not in them. They use the correction factor, carb ratio and basal schedule from the settings page: **enter your own** (the defaults are one person's pump profile). They are a picture, not a dosing tool.

Active carbs, IOB and the forecast (with the estimate) can each be hidden on the settings page, for example on injections rather than a pump, or when not counting carbs. The forecast needs both active carbs and IOB, so hiding either one hides it too. With IOB hidden, the device doesn't fetch it at all.

### Touch (NM-TV)

Touch the spot on top of the case. **Tap** switches between the normal view and the large value. **Hold for 2 seconds** to switch between the normal view and a view with the value, the trend arrow and big **active carbs** and **IOB** tiles (Nightscout/Gluroo).

<img src="docs/img/touch-gestures.png" width="640" alt="Tap: large view and normal view. Hold 2 s: normal view and the carbs and IOB view">

The Smart Weather Clock has no touch or buttons, so it always shows the normal view.

The settings page has a daytime brightness and an optional night dimming schedule. Both apply as soon as you change them.

## Requirements

- 2.4 GHz WiFi, and one of:
- **Dexcom Share:** a Dexcom G6, G7 or ONE+ with **Share turned on** in the Dexcom app and at least one follower invited, plus the **sensor wearer's own Dexcom account** login (the one used in their Dexcom app). Follow app logins do not work.
- **Nightscout, Nocturne or Gluroo:** the site URL and an access token. In Gluroo: Menu > Settings > Global Connect (Nightscout). Nocturne's API tokens (they start with `noc_`) are sent the way Nocturne expects. A Nightscout on your home network can use plain `http://`.

## Installing

Each release has these files:

| File | For |
|---|---|
| `glucocube-nm-tv-<version>.bin` | NM-TV, first install over USB at address `0x0` |
| `glucocube-nm-tv-<version>-update.bin` | NM-TV, updates over WiFi on GlucoCube's `/update` page |
| `glucocube-<version>.bin.gz` | Smart Weather Clock, through the stock or GlucoCube update page |

- **NM-TV:** flash the complete image from Chrome or Edge with Espressif's browser flasher at 115200 baud. The [NM-TV install guide](docs/INSTALL-NM-TV.md) has every step.
- **Automatic updates (NM-TV, after 0.2.0-beta6):** an optional setting lets the display install new releases by itself, at start-up and once a day at an hour you choose. Downloads are checked against the published SHA-256 before they are installed; see the [NM-TV install guide](docs/INSTALL-NM-TV.md#updating).
- **Smart Weather Clock:** upload the `.bin.gz` through the clock's stock update page at `http://<clock's address>/update`. The [clock install guide](docs/INSTALL-SMART-WEATHER-CLOCK.md) walks through every step with screenshots.

Before you start on the Smart Weather Clock:

- There is **no way back to the stock firmware** unless you first back it up over a serial cable. The maker does not publish it.
- The USB-C port only supplies power. If an update ever goes wrong, recovery needs a 3.3 V USB-to-serial adapter wired to pads inside the case (see [Recovery](#recovery)).

## Setting up

1. Point your phone's camera at the QR code on the screen and tap the WiFi prompt, or join the WiFi network **GlucoCube-Setup** with the password shown under the code. Each GlucoCube makes its own password. The settings page usually opens by itself. If it doesn't, open `http://192.168.4.1`.
2. Choose your WiFi network and enter its password.
3. Choose the glucose source. For Dexcom Share, enter the login and pick the account region (United States, or outside). For Nightscout or Gluroo, enter the URL and token, then your correction factor, carb ratio, carb absorption time and scheduled basal.
4. Choose units, clock format, time zone, brightness, glucose limits and when a reading counts as stale, then tap **Save and restart**.

Once the display is on your WiFi, its screen shows its settings address, such as `http://192.168.1.50`. It also answers at `http://glucocube-<chip id>.local` on most networks. The chip ID is shown on the stock update page and in `/api/status`.

To move the clock to a different network, just change networks. After 3 minutes without WiFi, at start-up or later, it opens the **GlucoCube-Setup** hotspot again while it keeps retrying.

## Privacy and security

- Passwords are stored on the clock only. The settings page never sends saved passwords back to the browser.
- The connections to Dexcom and to Nightscout/Gluroo are encrypted, and server certificates are checked against the root certificates those services use (Google Trust Services for Dexcom; Amazon for Gluroo; Amazon, Starfield and Let's Encrypt for other Nightscout hosts).
- Anyone on your WiFi can open the settings page unless you set a **settings password** on it. Setting one is recommended.
- If Dexcom rejects the login (or Nightscout the token), GlucoCube stops trying until the settings change, so it cannot lock the account with repeated attempts.

## Building

Requires [PlatformIO](https://platformio.org/). To keep it inside the project: `python3 -m venv .venv && .venv/bin/pip install platformio`, then use `.venv/bin/pio` (git-ignored; `tools/check.sh` picks it up).

```sh
pio run -e weather_clock      # .pio/build/weather_clock/firmware.bin
gzip -9 -n -c .pio/build/weather_clock/firmware.bin > glucocube.bin.gz
pio run -e nm_tv              # .pio/build/nm_tv/firmware.bin: the NM-TV update file
pio run -e nm_tv -t upload    # first install of the NM-TV over USB
```

The clock's stock update page only has room for the compressed file; GlucoCube's own update page on the clock takes either. The ESP32 update page needs the plain `.bin`.

The complete NM-TV image for address `0x0` combines the bootloader, partition table and app:

```sh
esptool.py --chip esp32 merge_bin -o glucocube-nm-tv.bin --flash_mode dio --flash_freq 40m --flash_size 4MB \
  0x1000 .pio/build/nm_tv/bootloader.bin 0x8000 .pio/build/nm_tv/partitions.bin \
  0xe000 ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin \
  0x10000 .pio/build/nm_tv/firmware.bin
```

`tools/make-release.sh` builds a release: both firmwares, the files for the GitHub release in `release/<version>/`, and `docs/firmware/` (`latest.json` and the two update files, kept for the newest release only). The update page's **Download and install** button reads `docs/firmware` from the project site, since a web page can't fetch GitHub's release downloads but can fetch from GitHub Pages; the button downloads the file in the browser, checks its SHA-256 and uploads it to the device.

The documentation graphics and the flyer are drawn from the previews with headless Chrome: `python3 tools/doc_images.py`; the project page with `python3 tools/site.py`.

Tests and screen previews run on your computer with the firmware's own drawing code (macOS or Linux, C++17 compiler):

```sh
pio pkg install
make -C test/host test        # glucose model, Dexcom and Nightscout parsing, re-posts, basal, forecast, night dimming
make -C test/host preview     # renders every screen to test/host/build/*.png (PNG conversion uses macOS sips)
```

## Recovery

**NM-TV:** repeat the USB install from the [NM-TV install guide](docs/INSTALL-NM-TV.md). Skip the erase to keep the settings.

**Smart Weather Clock:** if the clock stops starting, flash it over the serial pads of its ESP-12 module. Use a 3.3 V adapter, and connect:

- adapter RX to TXD0, and adapter TX to RXD0
- GND to GND
- GPIO0 to GND while powering on

Then run:

```sh
esptool.py --chip esp8266 write_flash 0x0 firmware.bin
```

Power the board from USB or the adapter, not both at once. To keep the stock firmware, back it up before the first install (`esptool.py read_flash 0 0x400000 stock.bin`).

The wiring diagram, the test checklist and the full recovery playbook are in [docs/DEV-TEST-RECOVERY.md](docs/DEV-TEST-RECOVERY.md).

## Credits

- Pin map and stock-firmware notes from [smartclock-oss](https://github.com/michaeldale/smartclock-oss) and [smalltv-mod](https://github.com/giovi321/smalltv-mod).
- Inspired by [Nightscout Clock](https://github.com/ktomy/nightscout-clock) for the Ulanzi TC001.
- Security and reliability work adapted from David Cintron's fork, [loudestnoise/glucocube](https://github.com/loudestnoise/glucocube), with fixes by Ben Derr: the setup hotspot's own password and QR code, refusing requests from other web pages, the wait after a wrong settings password, token checks, Nocturne tokens, Erase all settings, WiFi rejoining and ignoring readings from the future.
- Developed with Claude (Anthropic) as a coding assistant.
- Built with Adafruit GFX, Adafruit ST7789, U8g2 for Adafruit GFX, ArduinoJson and QRCode, on the ESP8266 and ESP32 Arduino cores. Their copyrights and licenses, and those of the fonts, are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

GlucoCube's own code is MIT licensed; see [LICENSE](LICENSE). Bundled third-party components keep their own licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
