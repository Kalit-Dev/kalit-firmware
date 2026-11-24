#!/usr/bin/env bash
# DEVELOPMENT rejimi: flash encryption yoqiladi, lekin qayta flash qilish mumkin ('--encrypt' bilan).
# JTAG / UART-yuklash O'CHIRILMAYDI. HARDWARE'DA SINALMAGAN (docs/SECURITY-HARDENING.md, "Tekshirilmagan").
# QAYTARIB BO'LMAYDI: (1) BLK1'ga kalit yoziladi va himoyalanadi, (2) FLASH_CRYPT_CONFIG=0xF, (3) FLASH_CRYPT_CNT=1.
# Standart: DRY-RUN. Bajarish: --execute --i-understand-this-is-irreversible --port PORT
cd "$(dirname "$0")/../.."
source scripts/secure/_lib.sh
usage() { echo "Foydalanish: $0 [--port PORT] [--key FILE] [--execute] [--i-understand-this-is-irreversible]; avval: pio run -e esp32secure"; }
parse_common "$@"; need_port
banner_irreversible
echo "== 0. Oldindan shart: docs/SECURITY-HARDENING.md 'Go/No-Go' ro'yxati, 00_check.sh natijasi, kalit zaxirasi rejasi."
[ -f "$BUILD_DIR/firmware.bin" ] || echo "!! $BUILD_DIR/firmware.bin yo'q: avval 'pio run -e esp32secure'."

echo "== 1. Kalit generatsiyasi (lokal; mavjud bo'lsa ustidan yozilmaydi)."
if [ -e "$KEY_FILE" ]; then
  echo "Kalit mavjud: $KEY_FILE (qayta ishlatiladi)"
else
  run_safe mkdir -p "$(dirname "$KEY_FILE")"
  run_safe espsecure generate_flash_encryption_key "$KEY_FILE"
  echo "!! $KEY_FILE'ni DARHOL OFFLINE zaxiralang (kamida 2 joy). Git'ga qo'ymang. Yo'qolsa plata qayta flash bo'lmaydi."
fi

echo "== 2. Lokal shifrlash (qaytariladigan): har bir rasm o'z manzili bilan shifrlanadi."
ENC="$BUILD_DIR/encrypted"
BOOT_APP0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
run_safe mkdir -p "$ENC"
run_safe espsecure encrypt_flash_data --keyfile "$KEY_FILE" --address 0x1000  -o "$ENC/bootloader.bin" "$BUILD_DIR/bootloader.bin"
run_safe espsecure encrypt_flash_data --keyfile "$KEY_FILE" --address 0x8000  -o "$ENC/partitions.bin" "$BUILD_DIR/partitions.bin"
run_safe espsecure encrypt_flash_data --keyfile "$KEY_FILE" --address 0xe000  -o "$ENC/boot_app0.bin"  "$BOOT_APP0"
run_safe espsecure encrypt_flash_data --keyfile "$KEY_FILE" --address 0x10000 -o "$ENC/firmware.bin"   "$BUILD_DIR/firmware.bin"

echo "== 3. Butun flash'ni o'chirish (eski ochiq vault qoldig'i qolmasin)."
run_burn esptool_py erase_flash

echo "== 4. eFuse: flash encryption kaliti (BLK1). Asbob uni avtomatik o'qishdan/yozishdan himoyalaydi."
run_burn espefuse burn_key flash_encryption "$KEY_FILE"
echo "== 5. eFuse: FLASH_CRYPT_CONFIG=0xF."
run_burn espefuse burn_efuse FLASH_CRYPT_CONFIG 0xF

echo "== 6. Oldindan shifrlangan rasmlarni oddiy yozish (CNT hali 0: baytlar shundayligicha yoziladi)."
run_burn esptool_py write_flash 0x1000 "$ENC/bootloader.bin" 0x8000 "$ENC/partitions.bin" 0xe000 "$ENC/boot_app0.bin" 0x10000 "$ENC/firmware.bin"
echo "   (kvault va nvs_keys YOZILMAYDI: bo'sh qoladi; firmware birinchi yuklanishda kalitni o'zi yaratadi.)"

echo "== 7. eFuse: FLASH_CRYPT_CNT=1 (toq = shifrlash YOQILDI)."
run_burn espefuse burn_efuse FLASH_CRYPT_CNT 1

echo "== 8. Tekshirish: serial monitor'da 'PROTECT flash_enc=1 nvs_enc=1' chiqishi kerak."
echo "   Keyingi flash (dev): lokal shifrlash (2-qadam) + oddiy write_flash, yoki 'esptool write_flash --encrypt'."
[ "$EXECUTE" = 1 ] || echo "(DRY-RUN tugadi. Hech narsa bajarilmadi.)"
