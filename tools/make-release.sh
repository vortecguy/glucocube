#!/bin/sh
# Builds a GlucoCube release: both firmwares, the release files, and the copy on the project site that
# the update page's "Download and install" button uses.
#
#   tools/make-release.sh
#
# The version comes from platformio.ini. Writes:
#   release/<version>/   the files for the GitHub release (git-ignored)
#   docs/firmware/       latest.json and the two update files, served by GitHub Pages (committed)
# Then commit docs/firmware, push, and publish release/<version>/* with `gh release create`.
set -eu
cd "$(dirname "$0")/.."

PIO=${PIO:-.venv/bin/pio}
[ -x "$PIO" ] || PIO=pio
PY=$(dirname "$PIO")/python
[ -x "$PY" ] || PY=python3
ESPTOOL=~/.platformio/packages/tool-esptoolpy/esptool.py
BOOT_APP0=~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin

V=$(sed -n 's/.*GLUCOCUBE_VERSION=\\"\([^\\]*\)\\".*/\1/p' platformio.ini | head -1)
[ -n "$V" ] || { echo "no GLUCOCUBE_VERSION in platformio.ini" >&2; exit 1; }
if [ "$(sed -n 's/.*GLUCOCUBE_VERSION=\\"\([^\\]*\)\\".*/\1/p' platformio.ini | sort -u | wc -l)" -ne 1 ]; then
    echo "the environments in platformio.ini have different versions" >&2; exit 1
fi
echo "GlucoCube $V"

"$PIO" run -e weather_clock
"$PIO" run -e nm_tv
make -C test/host test

OUT=release/$V
rm -rf "$OUT"
mkdir -p "$OUT"
cp .pio/build/weather_clock/firmware.bin "$OUT/glucocube-$V.bin"
gzip -9 -n -c .pio/build/weather_clock/firmware.bin > "$OUT/glucocube-$V.bin.gz"
cp .pio/build/nm_tv/firmware.bin "$OUT/glucocube-nm-tv-$V-update.bin"
"$PY" "$ESPTOOL" --chip esp32 merge_bin -o "$OUT/glucocube-nm-tv-$V.bin" \
    --flash_mode dio --flash_freq 40m --flash_size 4MB \
    0x1000 .pio/build/nm_tv/bootloader.bin 0x8000 .pio/build/nm_tv/partitions.bin \
    0xe000 "$BOOT_APP0" 0x10000 .pio/build/nm_tv/firmware.bin >/dev/null
zip -qr "$OUT/glucocube-$V-licenses.zip" LICENSE THIRD_PARTY_NOTICES.md LICENSES
(cd "$OUT" && shasum -a 256 ./*.bin ./*.bin.gz ./*.zip | sed 's| \./| |' > SHA256SUMS.txt)

# The stock ElegantOTA page on the clock only has room for about 550 KB.
GZ=$(wc -c < "$OUT/glucocube-$V.bin.gz")
[ "$GZ" -lt 563200 ] || { echo "glucocube-$V.bin.gz is $GZ bytes: too big for the clock's stock update page" >&2; exit 1; }

# The project site keeps only the newest update files.
FW=docs/firmware
rm -rf "$FW"
mkdir -p "$FW"
cp "$OUT/glucocube-nm-tv-$V-update.bin" "$OUT/glucocube-$V.bin.gz" "$FW/"
# Shown under the file list on GitHub: people browse here looking for the first-install image.
cp tools/firmware-README.md "$FW/README.md"
"$PY" - "$V" "$FW" <<'EOF'
import hashlib, json, pathlib, sys
v, fw = sys.argv[1], pathlib.Path(sys.argv[2])
def entry(name):
    data = (fw / name).read_bytes()
    return {"file": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
latest = {"version": v,
          "esp32": entry(f"glucocube-nm-tv-{v}-update.bin"),
          "esp8266": entry(f"glucocube-{v}.bin.gz")}
(fw / "latest.json").write_text(json.dumps(latest, indent=2) + "\n")
EOF

echo
ls -l "$OUT" "$FW"
echo
echo "Next: commit docs/firmware (and the version bump), push, then:"
echo "  gh release create v$V --title \"GlucoCube $V\" --notes-file <notes.md> --latest $OUT/*"
