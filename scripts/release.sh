#!/usr/bin/env bash
# Release bundle assembly (macOS/Linux). NEVER flashes and never opens a serial port.
# Usage: scripts/release.sh [--env esp32dev|esp32c3|all] [--skip-build]
#   Default env: esp32dev. `all` builds every supported board.
#   Per env: `pio run -e <env>`, then collects into release/kalit-fw-v<kFirmware>-<env>/ (+ .zip)
#            (binaries, SHA256SUMS, README.txt with the esptool command).
#   --skip-build: only collect from an existing .pio/build/<env>.
set -euo pipefail
cd "$(dirname "$0")/.."

SKIP_BUILD=0
ENVS="esp32dev"
while [ $# -gt 0 ]; do
  case "$1" in
    --skip-build) SKIP_BUILD=1 ;;
    --env) shift; ENVS="${1:-}" ;;
    -h|--help) sed -n 2,8p "$0"; exit 0 ;;
    *) echo "Unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
[ "$ENVS" = all ] && ENVS="esp32dev esp32c3"

VER=$(sed -n 's/.*kFirmware = "\([^"]*\)".*/\1/p' lib/kalit_core/device.h)
[ -n "$VER" ] || { echo "kFirmware not found (lib/kalit_core/device.h)" >&2; exit 1; }

BOOT_APP0=$(find "$HOME/.platformio/packages" -path '*framework-arduinoespressif32*' -name boot_app0.bin 2>/dev/null | head -n1 || true)
[ -n "$BOOT_APP0" ] || { echo "boot_app0.bin not found under ~/.platformio/packages" >&2; exit 1; }

# boot_app0 goes to the otadata partition, the app to the first ota_0 partition (both from partitions.csv).
OFF_APP=$(awk -F'[ ,\t]+' '$1=="app0"{print $4}' partitions.csv)
OFF_OTA=$(awk -F'[ ,\t]+' '$1=="otadata"{print $4}' partitions.csv)
[ -n "$OFF_APP" ] && [ -n "$OFF_OTA" ] || { echo "cannot read offsets from partitions.csv" >&2; exit 1; }

for ENV in $ENVS; do
  case "$ENV" in
    # Classic ESP32: bootloader at 0x1000.
    esp32dev) CHIP=esp32;   OFF_BOOT=0x1000; FREQ=40m; LABEL="ESP32 DevKit" ;;
    # ESP32-C3 (Super Mini): bootloader at 0x0. EXPERIMENTAL until tested on hardware.
    esp32c3)  CHIP=esp32c3; OFF_BOOT=0x0;    FREQ=80m; LABEL="ESP32-C3 Super Mini (tajribaviy)" ;;
    *) echo "Unsupported env: $ENV (use esp32dev, esp32c3 or all)" >&2; exit 2 ;;
  esac

  [ "$SKIP_BUILD" = 1 ] || pio run -e "$ENV"

  BUILD=".pio/build/$ENV"
  for f in bootloader.bin partitions.bin firmware.bin; do
    [ -f "$BUILD/$f" ] || { echo "$BUILD/$f missing: build first" >&2; exit 1; }
  done

  NAME="kalit-fw-v$VER-$ENV"
  OUT="release/$NAME"
  rm -rf "$OUT"; mkdir -p "$OUT"
  cp "$BUILD/bootloader.bin" "$BUILD/partitions.bin" "$BUILD/firmware.bin" "$BOOT_APP0" "$OUT/"

  CMD="esptool.py --chip $CHIP --baud 460800 write_flash -z --flash_mode dio --flash_freq $FREQ --flash_size 4MB $OFF_BOOT bootloader.bin 0x8000 partitions.bin $OFF_OTA boot_app0.bin $OFF_APP firmware.bin"
  {
    echo "Kalit firmware v$VER ($ENV: $LABEL)"
    echo
    echo "Fayllar: bootloader.bin, partitions.bin, boot_app0.bin, firmware.bin, SHA256SUMS"
    echo "Tekshirish:  shasum -a 256 -c SHA256SUMS      (Linux: sha256sum -c SHA256SUMS)"
    echo
    echo "Flash (portni o'zingiznikiga almashtiring, buyruqni shu papkadan bajaring):"
    echo "  $CMD --port /dev/cu.usbserial-XXXX"
    echo
    echo "Eslatma: vault (nvs, kvault) bo'limlari yozilmaydi, lekin partitions.bin almashadi."
    echo "Batafsil: docs/FLASHING.md"
  } > "$OUT/README.txt"

  ( cd "$OUT" && { shasum -a 256 *.bin 2>/dev/null || sha256sum *.bin; } > SHA256SUMS )
  ( cd release && rm -f "$NAME.zip" && zip -qr "$NAME.zip" "$NAME" )

  echo "== $OUT"
  ls -l "$OUT"
  echo "== release/$NAME.zip"
done
