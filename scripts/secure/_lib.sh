#!/usr/bin/env bash
# Umumiy yordamchilar. Standart: DRY-RUN (hech narsa bajarilmaydi, faqat buyruqlar chop etiladi).
set -euo pipefail

EXECUTE=0          # --execute: qaytariladigan/lokal qadamlarni bajaradi
IRREVERSIBLE=0     # --i-understand-this-is-irreversible: eFuse kuydirish qadamlariga ruxsat
PORT="${KALIT_PORT:-}"
ESPTOOL_DIR="${ESPTOOL_DIR:-$HOME/.platformio/packages/tool-esptoolpy}"
BUILD_DIR="${BUILD_DIR:-.pio/build/esp32secure}"
KEY_FILE="${KEY_FILE:-secrets/flash_encryption_key.bin}"   # secrets/ .gitignore'da (git'ga qo'ymang)

parse_common() {
  while [ $# -gt 0 ]; do
    case "$1" in
      --execute) EXECUTE=1 ;;
      --i-understand-this-is-irreversible) IRREVERSIBLE=1 ;;
      --port) PORT="$2"; shift ;;
      --key) KEY_FILE="$2"; shift ;;
      -h|--help) usage; exit 0 ;;
      *) echo "Noma'lum argument: $1" >&2; usage; exit 2 ;;
    esac
    shift
  done
}

banner_irreversible() {
  cat >&2 <<'B'
################################################################################
#  OGOHLANTIRISH: quyidagi qadamlar eFuse kuydiradi. Bu QAYTARIB BO'LMAYDI.   #
#  Noto'g'ri qadam platani (brick) butunlay ishdan chiqarishi mumkin.          #
#  Avval FAQAT "sacrificial" (qurbon) plataning o'zida sinab ko'ring.          #
################################################################################
B
}

# run_safe: lokal yoki qaytariladigan buyruq (kalit generatsiyasi, lokal shifrlash, eFuse'ni O'QISH).
run_safe() {
  echo "+ $*"
  if [ "$EXECUTE" = 1 ]; then "$@"; else echo "  (dry-run: bajarilmadi)"; fi
}

# run_burn: eFuse yoki flash'ga yozadi. Faqat --execute VA --i-understand-this-is-irreversible bilan,
# va har bir qadamda interaktiv 'BURN' tasdig'i bilan.
run_burn() {
  echo "+ [IRREVERSIBLE] $*"
  if [ "$EXECUTE" = 1 ] && [ "$IRREVERSIBLE" = 1 ]; then
    if [ -t 0 ]; then
      read -r -p "  Davom etish uchun aynan 'BURN' deb yozing: " ans
      [ "$ans" = "BURN" ] || { echo "Bekor qilindi."; exit 1; }
    else
      echo "Interaktiv terminal kerak (tasdiqlash)." >&2; exit 1
    fi
    "$@"
  else
    echo "  (dry-run: bajarilmadi)"
  fi
}

need_port() {
  if [ -z "$PORT" ]; then
    if [ "$EXECUTE" = 1 ]; then echo "--port yoki KALIT_PORT kerak." >&2; exit 2; fi
    PORT="<PORT>"
  fi
}

# Buyruq sifatida chop etiladigan va bajariladigan funksiyalar (run_* "$@" ni bajaradi).
espefuse() { python3 "$ESPTOOL_DIR/espefuse.py" --port "$PORT" "$@"; }
espsecure() { python3 "$ESPTOOL_DIR/espsecure.py" "$@"; }
esptool_py() { python3 "$ESPTOOL_DIR/esptool.py" --port "$PORT" "$@"; }
