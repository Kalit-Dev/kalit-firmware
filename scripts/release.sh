#!/usr/bin/env bash
# Release bundle assembly (macOS/Linux). NEVER flashes and never opens a serial port.
# Usage: scripts/release.sh [--skip-build]
#   Default: `pio run -e esp32dev`, then collect into release/kalit-fw-v<kFirmware>/
#            (binaries, SHA256SUMS, README.txt with the esptool command).
#   --skip-build: only collect from an existing .pio/build/esp32dev.
set -euo pipefail
cd "$(dirname "$0")/.."

SKIP_BUILD=0
for a in "$@"; do
  case "$a" in
    --skip-build) SKIP_BUILD=1 ;;
    -h|--help) sed -n 2,6p "$0"; exit 0 ;;
    *) echo "Unknown argument: $a" >&2; exit 2 ;;
  esac
done

VER=$(sed -n 's/.*kFirmware = "\([^"]*\)".*/\1/p' lib/kalit_core/device.h)
[ -n "$VER" ] || { echo "kFirmware not found (lib/kalit_core/device.h)" >&2; exit 1; }

[ "$SKIP_BUILD" = 1 ] || pio run -e esp32dev

BUILD=.pio/build/esp32dev
BOOT_APP0=$(find "$HOME/.platformio/packages" -path '*framework-arduinoespressif32*' -name boot_app0.bin 2>/dev/null | head -n1 || true)
[ -n "$BOOT_APP0" ] || { echo "boot_app0.bin not found under ~/.platformio/packages" >&2; exit 1; }
for f in bootloader.bin partitions.bin firmware.bin; do
  [ -f "$BUILD/$f" ] || { echo "$BUILD/$f missing: build first" >&2; exit 1; }
done

# Offsets: bootloader 0x1000 and partition table 0x8000 are fixed for classic ESP32;
# boot_app0 goes to the otadata partition, the app to the first ota_0 partition (both from partitions.csv).
OFF_APP=$(awk -F'[ ,\t]+' '$1=="app0"{print $4}' partitions.csv)
OFF_OTA=$(awk -F'[ ,\t]+' '$1=="otadata"{print $4}' partitions.csv)
[ -n "$OFF_APP" ] && [ -n "$OFF_OTA" ] || { echo "cannot read offsets from partitions.csv" >&2; exit 1; }

OUT="release/kalit-fw-v$VER"
rm -rf "$OUT"; mkdir -p "$OUT"
cp "$BUILD/bootloader.bin" "$BUILD/partitions.bin" "$BUILD/firmware.bin" "$BOOT_APP0" "$OUT/"

CMD="esptool.py --chip esp32 --baud 460800 write_flash -z --flash_mode dio --flash_freq 40m --flash_size 4MB 0x1000 bootloader.bin 0x8000 partitions.bin $OFF_OTA boot_app0.bin $OFF_APP firmware.bin"
cat > "$OUT/README.txt" <<TXT
Kalit firmware v$VER (esp32dev)

Fayllar: bootloader.bin, partitions.bin, boot_app0.bin, firmware.bin, SHA256SUMS
Tekshirish:  shasum -a 256 -c SHA256SUMS      (Linux: sha256sum -c SHA256SUMS)

Flash (ESP32 DevKit; portni o'zingiznikiga almashtiring, buyruqni shu papkadan bajaring):
  $CMD --port /dev/cu.usbserial-XXXX

Eslatma: vault (nvs, kvault) bo'limlari yozilmaydi, lekin partitions.bin almashadi.
Batafsil: docs/FLASHING.md
TXT

( cd "$OUT" && { shasum -a 256 *.bin 2>/dev/null || sha256sum *.bin; } > SHA256SUMS )

echo "== $OUT"
ls -l "$OUT"
echo "== SHA256SUMS"
cat "$OUT/SHA256SUMS"
