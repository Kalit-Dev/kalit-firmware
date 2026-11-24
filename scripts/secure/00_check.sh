#!/usr/bin/env bash
# Faqat O'QISH: chip, eFuse holati, kodlash sxemasi (coding scheme), revision. Hech narsa yozmaydi.
# Foydalanish: scripts/secure/00_check.sh --port /dev/cu.usbserial-XXXX --execute
cd "$(dirname "$0")/../.."
source scripts/secure/_lib.sh
usage() { echo "Foydalanish: $0 [--execute] --port PORT   (read-only; --execute'siz faqat buyruqlar chop etiladi)"; }
parse_common "$@"; need_port
echo "== Read-only tekshiruv. E'tibor bering:"
echo "   CODING_SCHEME (NONE=256-bit kalit; 3/4=192-bit), FLASH_CRYPT_CNT, FLASH_CRYPT_CONFIG,"
echo "   BLK1 (flash enc. kaliti) bo'sh bo'lishi, DISABLE_DL_*, JTAG_DISABLE, chip revision (v3 = Secure Boot V2 mumkin)."
run_safe python3 "$ESPTOOL_DIR/esptool.py" --port "$PORT" chip_id
run_safe python3 "$ESPTOOL_DIR/espefuse.py" --port "$PORT" summary
