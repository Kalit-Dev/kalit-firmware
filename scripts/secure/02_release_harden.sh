#!/usr/bin/env bash
# RELEASE: dev provisioning'dan KEYIN. Yuklash rejimida shifrlash/deshifrlash/kesh va JTAG o'chiriladi,
# FLASH_CRYPT_CNT yozishdan himoyalanadi. QAYTARIB BO'LMAYDI.
# Oqibatlari: 'esptool --encrypt' ishlamaydi; yangilash = lokal shifrlangan rasm + oddiy write_flash (kalit fayli SHART);
# JTAG yo'q; flash encryption'ni endi o'chirib bo'lmaydi. (ESP32 V1 da ROM UART-yuklash rejimini to'liq o'chirib bo'lmaydi.)
cd "$(dirname "$0")/../.."
source scripts/secure/_lib.sh
usage() { echo "Foydalanish: $0 --port PORT [--execute] [--i-understand-this-is-irreversible]"; }
parse_common "$@"; need_port
banner_irreversible
echo "!! Faqat 'PROTECT flash_enc=1 nvs_enc=1' ko'rinib, onboarding/unlock/qayta yuklash SINALGANDAN keyin."
echo "!! Kalit zaxirasi (offline, 2 nusxa) TASDIQLANGAN bo'lsin."
run_safe espefuse summary
run_burn espefuse burn_efuse DISABLE_DL_ENCRYPT
run_burn espefuse burn_efuse DISABLE_DL_DECRYPT
run_burn espefuse burn_efuse DISABLE_DL_CACHE
run_burn espefuse burn_efuse JTAG_DISABLE
run_burn espefuse write_protect_efuse FLASH_CRYPT_CNT
run_safe espefuse summary
[ "$EXECUTE" = 1 ] || echo "(DRY-RUN tugadi. Hech narsa bajarilmadi.)"
echo "Secure Boot bu skriptda YO'Q (Arduino bootloader'i bilan imzo zanjiri to'liq emas; docs'ga qarang)."
