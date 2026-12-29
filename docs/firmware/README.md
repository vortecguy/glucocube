# Update files: NM-TV first install is on the releases page

**NM-TV-154 (ESP32), first install over USB:** don't use the file here. Get the complete image **`glucocube-nm-tv-<version>.bin`** from the [releases page](https://github.com/vortecguy/glucocube/releases/latest) and flash it at address `0x0`, as in the [NM-TV guide](../INSTALL-NM-TV.md). The `-update.bin` file in this folder has no bootloader. Flashed over USB, it leaves the screen black and the board restarting over and over.

| File in this folder | What it's for |
|---|---|
| `glucocube-nm-tv-<version>-update.bin` | Updating an NM-TV that already runs GlucoCube, on its update page |
| `glucocube-<version>.bin.gz` | Smart Weather Clock: first install and updates, on its update page ([guide](../INSTALL-SMART-WEATHER-CLOCK.md)) |
| `latest.json` | The newest version, for the **Download and install** button and automatic updates |
