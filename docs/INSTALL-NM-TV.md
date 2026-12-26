# Installing GlucoCube on the NM-TV-154

This guide covers the **NM-TV-154**, a 1.54" ESP32 desk display sold as a **"Bit Coin Miner NM-TV"**. The unit we tested: <https://www.amazon.com/dp/B0FKBDXXM3> It ships with NMMiner firmware. The first install is over USB from a browser. After that, GlucoCube updates over WiFi.

![The NM-TV-154 running GlucoCube: the touch spot is on top of the case, LEDs above and below the screen](img/nm-tv.png)

> **Not a medical device.** GlucoCube can show old, delayed or missing data. Keep using your CGM app and its alarms. Never use the display for treatment decisions.

## What you need

- The NM-TV-154, from Amazon: <https://www.amazon.com/dp/B0FKBDXXM3>
- A **USB-C data cable**. Some cables only carry power; if no port shows up in step 2, try another cable.
- A computer with **Chrome or Edge**. The browser flasher does not work in Safari or Firefox.
- From the [releases page](../../../releases/latest), the file **`glucocube-nm-tv-<version>.bin`**. This is the complete image for the first install.
- 2.4 GHz WiFi, and either:
  - the **Dexcom Share** login of the person wearing the sensor (their own Dexcom account, not a Follow account), with Share turned on; or
  - a **Nightscout** site, or **Gluroo** Global Connect: the URL and access token. In Gluroo: Menu > Settings > Global Connect (Nightscout).

Installing GlucoCube replaces NMMiner. NMMiner publishes its own firmware and flasher on [its GitHub page](https://github.com/NMminer1024/NMMiner) if you ever want it back.

![The install in five steps: plug in, open the flasher, erase and flash at 0x0, set it up, later updates over WiFi](img/usb-flash.png)

## Step 1: Plug in

Connect the NM-TV to the computer with the USB-C data cable. The board has a CH340 USB-serial chip. macOS 11 and later and Windows 10 and later include its driver. If no new port appears, install the CH34x driver from the chip maker, WCH.

## Step 2: Open the flasher and connect

1. In Chrome or Edge, open Espressif's browser flasher: **https://espressif.github.io/esptool-js/**
2. Set the baud rate to **115200**. The faster speeds are not reliable with this board's USB chip.
3. Click **Connect** and choose the USB serial port (it may be listed as "USB Serial" or "CH340"). The log shows `Chip is ESP32-D0WD-V3` and the board's MAC address.

## Step 3: Erase, then flash

1. Click **Erase Flash** and wait for it to finish. This clears NMMiner and its settings.
2. In the flash table, set **Flash Address** to **`0x0`** and choose `glucocube-nm-tv-<version>.bin`.
3. Click **Program**. At 115200 baud this takes about a minute and a half.
4. When it finishes, click **Disconnect**, then unplug the NM-TV and plug it back in.

<details>
<summary>The same from a terminal, with esptool</summary>

```sh
pip install esptool
esptool.py --chip esp32 --port <port> --baud 115200 erase_flash
esptool.py --chip esp32 --port <port> --baud 115200 write_flash 0x0 glucocube-nm-tv-<version>.bin
```

On a Mac the port is like `/dev/cu.usbserial-1430`; on Windows, `COM3`.
</details>

## Step 4: Set it up

On its first start, GlucoCube opens a setup hotspot and shows how to join it:

![GlucoCube's first-start screen: a QR code to join GlucoCube-Setup, its password, and 192.168.4.1](screens/09-setup.png)

1. Point your phone's camera at the QR code on the screen and tap the WiFi prompt, or join the WiFi network **GlucoCube-Setup** with the password shown under the code. Each GlucoCube makes its own password. The settings page usually opens by itself. If it doesn't, open `http://192.168.4.1`.
2. Choose your WiFi network and enter its password.
3. Choose the glucose source and enter the Dexcom Share login, or the Nightscout/Gluroo URL and token. For Nightscout/Gluroo, also enter your correction factor, carb ratio, carb absorption time and scheduled basal. **Enter your own**: the defaults are one person's pump profile. Not on a pump, or not counting carbs? Set **Active carbs**, **Insulin on board** or the **forecast** to Hide.
4. Choose units, clock format, time zone, brightness and glucose limits, then tap **Save and restart**.

Once it is on your WiFi, the screen shows its settings address, such as `http://192.168.1.50`. It also answers at `http://glucocube-<id>.local` on most networks. Set a **settings password** on the settings page so others on your WiFi can't change it.

## Using it

Touch the **spot on top of the case**:

![Tap switches between the large view and the normal view; holding for 2 seconds switches between the normal view and the carbs and IOB view](img/touch-gestures.png)

- **Tap:** the large value, readable across the room ↔ the normal view.
- **Hold for 2 seconds:** a big value with the trend arrow and large **active carbs** and **IOB** tiles ↔ the normal view. This view needs Nightscout or Gluroo. With only one of the two turned on, it fills the width; with both hidden, holding shows the large value.

The graph shows carbs and boluses on one scale, so you can see whether each bolus covered its meal:

![A small snack and a 60 g meal: carb bars rise from the bottom and bolus bars hang from the top, on one gram scale](img/graph-scale.png)

The LEDs above and below the screen are wired straight to power and stay on; no firmware can switch them off.

## Updating

Later versions install over WiFi, with no cable:

1. Download **`glucocube-nm-tv-<version>-update.bin`** from the releases page. Use this smaller file here, not the complete image, and not the `.bin.gz` file for the Smart Weather Clock.
2. Open `http://<display's address>/update`, choose the file and upload it. The display restarts in about 20 seconds and keeps its settings.

From the release after 0.2.0-beta5 on, the update page has a **Download and install** button whenever a newer version is out: the browser downloads the right file, checks it against its published checksum and installs it, with nothing to find or save. It needs a browser with internet access. The page also shows the board and version, lists every file in a release with a check mark on the one to use, and links straight to the newest one on GitHub. It refuses a file built for the other board, or the complete USB image, before anything is written.

From the release after 0.2.0-beta6 on, the display can also update itself. It's off unless you turn it on under **Updates** on the settings page. When on, it checks the project site each time it starts, and once a day at an hour you choose (noon unless you change it), or only at start-up. It installs a newer version only after the download matches its published checksum. Glucose is not shown for a minute or two while it updates, so pick a time when someone is awake and has another way to see glucose. If a download fails, the current version keeps running and that version is not tried again for a day. `http://<display's address>/api/status` shows the result of the last check.

If an update over WiFi ever fails and the display won't start, repeat steps 1 to 3 over USB. Skip the erase to keep your settings.

## Troubleshooting

- **No port in the flasher:** try another USB-C cable (many carry power only), another USB port, or install the CH34x driver.
- **Flashing stops with an error:** set the baud rate to 115200 and try again.
- **Screen stays dark after flashing:** unplug it and plug it back in.
- **"Can't join WiFi" on the screen:** the WiFi password was wrong, or the network is 5 GHz only. After 3 minutes without WiFi it opens the **GlucoCube-Setup** hotspot again, so you can fix it from a phone.
- **Upside-down picture or wrong colours:** you may have a different board revision. Open an issue with a photo.

## Hardware notes

| | |
|---|---|
| Chip | ESP32-D0WD-V3, 4 MB flash |
| Screen | 1.54" 240 × 240 IPS, ST7789 (SPI: SCLK 14, MOSI 13, CS 15, DC 2; reset tied to EN) |
| Backlight | GPIO19, PWM, active low |
| Panel power | GPIO21, low = on |
| Touch | Capacitive pad on GPIO32 (touch channel T9) |
| USB | CH340 USB-serial, USB-C |
| LEDs | Wired to power; not controllable |
| Partitions | `min_spiffs`: two 1.9 MB app slots for updates over WiFi, 128 KB for settings |
