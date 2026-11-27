# Kalit — flash himoyasi (SECURITY-HARDENING)

Holat: kod tayyor va kompilyatsiyadan o'tgan; **apparatda SINALMAGAN**. eFuse kuydirish qaytarilmaydi — pastdagi "Go/No-Go" ro'yxatisiz boshlamang.

## 1. Muammo va tahdid modeli

Hozirgi (standart) build vault'ni NVS'da (`nvs` bo'limi, ochiq flash) saqlaydi. Flash dump qo'lga tushsa:

- tuz va tekshiruv qiymati ochiq -> master parolni **oflayn** PBKDF2 (100 000 iter.) bilan taxmin qilish mumkin; 10 urinish cheklovi ishlamaydi (qurilma ishtirok etmaydi);
- urinishlar hisoblagichini qayta yozish mumkin.

Tahdidlar (kuchayish tartibida):

| # | Hujumchi | Standart build | Flash encryption + NVS encryption |
|---|----------|----------------|-----------------------------------|
| A | Flash chip/dump'ni o'qiydi (zaxira nusxa, o'g'irlangan plata, chipni payvandlab olish) | Himoya yo'q | Dump shifrlangan: kalit eFuse'da (o'qib bo'lmaydi). Oflayn taxmin imkonsiz |
| B | Flash'ni o'qiydi VA yozadi (dump'ni qaytarib qo'yadi) | Hisoblagichni nolga qaytaradi | Soxtalashtira olmaydi (kalitsiz), lekin **eski shifrlangan dump'ni qaytarib qo'yishi (replay) mumkin** -> hisoblagich tiklanadi. Bu ESP32'da hal qilinmaydi (monoton hisoblagich yo'q) |
| C | UART/JTAG orqali kod ishlatadi / eFuse o'qiydi | Hammasi ochiq | Release rejimida JTAG va ROM shifrlash/deshifrlash o'chiriladi; qolgan UART ROM rejimi flash'ni deshifrlab bermaydi |
| D | Yon kanallar (power/EM/glitch), dekapsulyatsiya | — | Himoya yo'q; ESP32 buni to'xtatmaydi |

Bu ish A ni to'liq yopadi, B ni qisman (soxtalashtirish yopiladi, replay yopilmaydi), C ni release rejimida qisman.

## 2. Tadqiqot: klassik ESP32 + `framework=arduino` da nima mumkin

Muhit (o'rnatilgan): espressif32 platformasi 8.0.0, Arduino-ESP32 core 3.3.x (ESP-IDF **v5.5.5**), `tool-esptoolpy` 4.5.1 (espsecure/espefuse), build'da esptool 5.4.0. Prebuilt IDF kutubxonalari ("framework-arduinoespressif32-esp32-libs") `sdkconfig`i:

```
# CONFIG_SECURE_BOOT is not set
# CONFIG_SECURE_FLASH_ENC_ENABLED is not set
CONFIG_SECURE_BOOT_V1_SUPPORTED=y   (SOC: V1 bor; V2 faqat chip rev. v3+)
CONFIG_SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS=1
```

`libnvs_flash.a` da `nvs_flash_secure_init_partition`, `nvs_flash_read_security_cfg`, `nvs_flash_generate_keys` **bor** (NVS shifrlash kodi kompilyatsiya qilingan). `esp_flash_encryption_enabled()` va `esp_partition_read_raw()` sarlavhalarda bor va ishlatildi.

| Imkoniyat | Arduino prebuilt bilan | Izoh |
|-----------|-----------------------|------|
| NVS shifrlash (XTS-AES), kalitlar `nvs_keys`da | **Ha** (shu repoda amalga oshirilgan) | Kalit bo'limi (`encrypted` bayrog'i) faqat flash encryption yoqiq bo'lsa himoyalangan. Arduino `Preferences` faqat standart `nvs` bo'limini ochadi va `initArduino()` uni oddiy rejimda `nvs_flash_init()` qiladi (xato bo'lsa **butunlay o'chirib tashlaydi**), shuning uchun vault alohida `kvault` bo'limiga va xom `nvs_*` API'ga ko'chirildi |
| Flash encryption V1 (ESP32) | **Qisman / bootloader'siz "tashqaridan"** | Prebuilt bootloader `CONFIG_SECURE_FLASH_ENC_ENABLED`siz qurilgan: birinchi yuklanishda o'zi shifrlamaydi va release fuse'larini o'zi kuydirmaydi. Shuning uchun eFuse'lar qo'lda kuydiriladi va rasmlar `espsecure`da oldindan shifrlanadi (skriptlar shuni qiladi). Espressif hujjati bu "tashqaridan" yo'lning aniq buyruqlarini bermaydi — shuning uchun apparatda tasdiqlanmagan |
| Flash encryption, to'liq qo'llab-quvvatlangan yo'l | **Yo'q** (bootloader'ni qayta qurish kerak) | `framework = arduino, espidf` + `sdkconfig.defaults` (`CONFIG_SECURE_FLASH_ENC_ENABLED=y`, Development/Release rejimi) yoki Arduino Lib Builder. Bu ancha katta o'zgarish; bu ishda qilinmadi |
| Secure Boot V1 (ESP32) | **Yo'q** | Reflashable digest bootloader'ga qo'shilishi va bootloader secure-boot bilan qurilishi kerak; prebuilt bilan mumkin emas. Bundan tashqari V1 eskirgan, 2 ta kalit variantini cheklaydi |
| Secure Boot V2 (RSA) | **Yo'q** (amalda) | Faqat chip rev. v3+ (ECO3). ROM bootloader imzosini tekshirishi mumkin, lekin ilova imzosini **bootloader** tekshiradi — prebuilt'da bu kod yo'q. Zanjir uzilgan bo'lib qoladi |
| 3/4 kodlash sxemasi | Aniqlash kerak | `CODING_SCHEME=3/4` bo'lsa kalit 192 bit (256 ga kengaytiriladi: entropiya kamayadi). `00_check.sh` ko'rsatadi. Ko'p DevKit'larda NONE |
| OTA | Yo'q | Firmware'da OTA yo'q; release rejimida yangilash = lokal shifrlangan rasm + oddiy `write_flash` (kalit fayli shart) |

Aniq javob: **flash dump'ni foydasiz qilish** (A) klassik ESP32'da Arduino bilan mumkin (eFuse + oldindan shifrlangan rasm), ammo "tashqaridan yoqish" yo'li Espressif tomonidan shu aniq kombinatsiya uchun hujjatlanmagan, shuning uchun majburiy sinov plata kerak. **Imzolangan yuklash (secure boot)** prebuilt bootloader bilan mumkin emas.

## 3. Dizayn (amalga oshirilgan)

- `partitions.csv` (esp32dev, esp32secure): `nvs/otadata/app0/app1/coredump` joyida va o'lchamda o'zgarmagan (app 1280K). Ishlatilmaydigan `spiffs` qisqartirildi, undan `kvault` (0x290000, 32K, shifrlangan NVS) va `nvs_keys` (0x298000, 4K, `encrypted`) ajratildi.
- `-DKALIT_SECURE_STORAGE` (env `esp32secure`): `NvsStore` `kvault`ni `nvs_flash_secure_init_partition` bilan ochadi; kalitlar `nvs_keys`dan (`nvs_flash_read_security_cfg`). Fail-closed qoidalari (`lib/kalit_esp32/esp32_hal.cpp`):
  - `esp_flash_encryption_enabled()==false` -> vault ishga tushmaydi (OLED: `NO FLASH ENC`, serial: `SECURE STORAGE FAILED`), `Device` umuman boshlanmaydi;
  - kalit bo'limi bo'sh (xom o'qish) VA `kvault` bo'sh -> yangi kalit yaratiladi (flash encryption yoqiq bo'lgani uchun shifrlab yoziladi);
  - kalit bo'sh, lekin `kvault` bo'sh emas -> `KEYS LOST` (jimgina yo'q qilinmaydi);
  - kalit noto'g'ri/buzilgan -> `KEY ERR`.
- `-DKALIT_SECURE_DEV_NO_FE` (faqat bring-up, **xavfsiz emas**): flash encryption tekshiruvini o'chiradi; kalit ochiq flash'ga yoziladi. Ishlab chiqarishda ishlatmang.
- Standart build (flag yo'q): `Preferences`, `nvs` — avvalgidek. Native testlar o'zgarmagan. Faqat `main.cpp` boot paytida `PROTECT flash_enc=.. nvs_enc=.. secure_boot=..` qatorini serial'ga yozadi (standart build'da ham).
- GET_STATUS protokoli **o'zgartirilmadi** (kengaytma tomoni tekshirilmadi); holat faqat serial logda.

## 4. KDF'ni kuchaytirish bo'yicha baho (kod o'zgartirilmadi)

Maqsad: dump yetarli bo'lmasligi uchun PBKDF2 natijasini qurilmaga xos sir bilan aralashtirish (`key = HKDF(pbkdf2 || device_secret)`).

- Sir `nvs_keys`/shifrlangan NVS'da bo'lsa, u flash encryption bilan bir xil chegarada: qo'shimcha foyda yo'q.
- Klassik ESP32'da eFuse BLK3 (256 bit) ga tasodifiy sir yozish mumkin; lekin o'qishdan himoyalansa dasturiy ham o'qib bo'lmaydi (HW ishlatmaydi), himoyalanmasa UART ROM orqali `espefuse` o'qiydi. Foyda: faqat "flash chip dump'i, lekin chip yo'q" holati. Kichik, sinash qiyin.
- ESP32-S3: HMAC periferiyasi (eFuse KEY_PURPOSE=HMAC_UP, dasturiy o'qib bo'lmaydi) — haqiqiy yechim: `key = HMAC(efuse_key, pbkdf2_out)`. S3 ga o'tishda qiling.
- Migratsiya (kelajakda): vault formatiga `kdf_version` maydoni; V2 ochish: eski kalit bilan ochish -> yangi kalit bilan qayta shifrlash (`change_master` mantig'i), atomik, **faqat foydalanuvchi master paroli kiritilganda** (jimgina emas). Iteratsiyani oshirish (masalan 100k -> 300k) UX narxi: hozirgi ~vaqtni o'lchang (`esp32bench`).

## 5. Eski vault'ni ko'chirish

`esp32secure` yangi bo'limdan foydalanadi: eski `nvs`dagi vault **ko'chirilmaydi** (Factory holat). Rejim: parollarni kengaytma orqali eksport/qayta kiritish, yoki yangi onboarding. `01_dev_provision.sh` flash'ni to'liq o'chiradi (`erase_flash`) — ochiq vault qoldig'i qolmaydi. Eski plata eFuse kuydirilmasdan oldin to'liq o'chirilishi shart.

## 6. Qadamlar (tartib bilan) — barcha skriptlar DRY-RUN

Skriptlar `scripts/secure/`: avval **hech qanday flag'siz** ishga tushiring (faqat buyruqlarni chop etadi). Bajarish: `--execute`, eFuse/flash yozuvi uchun qo'shimcha `--i-understand-this-is-irreversible` va har qadamda `BURN` deb yozish.

1. `pio run -e esp32secure` (+ `pio test -e native`).
2. `scripts/secure/00_check.sh --port P --execute` — o'qish: chip rev., CODING_SCHEME, FLASH_CRYPT_CNT=0, BLK1 bo'sh, DISABLE_DL_* = 0.
3. **Qurbon plata**da `01_dev_provision.sh` (Development). Kalit faylini darhol offline 2 joyga zaxiralang.
4. Tekshiruv: serial `PROTECT flash_enc=1 nvs_enc=1`; onboarding, unlock, qayta yuklash, 3 marta noto'g'ri parol -> hisoblagich; `esptool read_flash` bilan olingan dump'da `kvault` o'qib bo'lmasligi.
5. Qayta flash sinovi (yangi build -> lokal shifrlash -> write_flash). Plata o'chib-yonganda vault saqlanishini tekshiring.
6. Faqat hammasi o'tgach, ishlab chiqarish plata(lar)ida 3-qadam, so'ng (ixtiyoriy) `02_release_harden.sh`.

### Qaytarib bo'lmaydigan oqibatlar

Development (01): BLK1 kalit abadiy plata bilan bog'langan va o'qib bo'lmaydi (yo'qotsangiz — shifrlangan rasm yoza olmaysiz, plata amalda "qulflanadi"); `FLASH_CRYPT_CONFIG`; `FLASH_CRYPT_CNT`. Rejimni qaytarish (CNT toq<->juft) eFuse bitlarini sarflaydi: jami 7 bit -> shifrlashni o'chirib-yoqish taxminan 3 marta (hujjat: "3 plaintext flashes left"). Dev rejimida `--encrypt` bilan qayta flash cheklanmagan, JTAG ochiq.

Release (02): DL shifrlash/deshifrlash/kesh va JTAG abadiy o'chadi; `FLASH_CRYPT_CNT` yozishdan himoyalanadi -> shifrlashni endi o'chirib bo'lmaydi; `esptool --encrypt` ishlamaydi; har bir yangilash uchun kalit fayli va lokal shifrlash shart. ESP32 V1 da UART ROM yuklash rejimini butunlay o'chirib bo'lmaydi (faqat rev. v3). Disk rasm (bootloader) ham shifrlangan flashlanadi.

### Kalit zaxirasi va tiklash

`secrets/flash_encryption_key.bin` — yagona nusxa yetmaydi: offline 2 joy (masalan shifrlangan USB + qog'ozda/seyfda). Kalit yo'qolsa: dev/release farqsiz yangi firmware yozib bo'lmaydi (plata ishlaydi, lekin yangilanmaydi). Kalit sizib chiqsa: shu platalar flash dump'i endi ochiladi (yangi kalit yaratish eFuse'ni qayta yozib bo'lmagani uchun mumkin emas -> plata almashtiriladi). Vault ma'lumotini tiklash: faqat foydalanuvchi parollarining boshqa joydagi nusxasidan (dump zaxirasi shifrlangan va kalitsiz foydasiz).

## 7. Go / No-Go ro'yxati

- [ ] `pio test -e native`, `-e native_mono`, `pio run -e esp32dev/esp32secure/native_app` o'tdi.
- [ ] Qurbon plata bor (xuddi shu modul/revision), uni yo'qotishga tayyorsiz.
- [ ] `00_check.sh`: CODING_SCHEME aniq; FLASH_CRYPT_CNT=0; BLK1 bo'sh; chip rev. yozib olindi.
- [ ] Kalit fayli yaratildi va 2 joyga offline zaxiralandi (tekshirib o'qildi).
- [ ] Dev rejimida to'liq sikl sinaldi: boot, `flash_enc=1 nvs_enc=1`, onboarding, unlock, qayta yoqish, qayta flash, `read_flash` dump'ida ochiq matn yo'q.
- [ ] Eski ochiq vault'dan ma'lumot ko'chirib bo'lindi.
- [ ] Release uchun: yangilash jarayoni (lokal shifrlash + write_flash) sinaldi va kalit zaxirasi tasdiqlandi.
- [ ] Biror qadam kutilmagan natija bergan bo'lsa — **No-Go**, to'xtang.

## 8. Qolgan xavflar

- **Replay (B)**: shifrlangan dump'ni qaytarib qo'yish urinishlar hisoblagichini tiklaydi. Hujumchi chipni flash-clip bilan tutsa, 9 urinish -> tiklash -> 9 urinish; tezlik faqat KDF vaqti bilan cheklanadi (`UNLOCK` tugma so'ramaydi). Yechim: tashqi monoton hisoblagich/secure element (masalan ATECC608) yoki S3 + eFuse sanagich.
- NVS XTS: tweak = yozuv offseti: bir xil joydagi eski yozuvlarni almashtirish mumkin (kalitsiz o'qib bo'lmaydi).
- KDF narxi: PBKDF2-100k ~ GPU'da arzon, lekin dump foydasiz bo'lsa muhim emas; dump yo'qotilsa (kalit oshkor) zaif parol baribir taxmin qilinadi. Kuchli, uzun master parol (>=12, tavsiya 5+ so'z).
- Yon kanallar/glitch/dekapsulyatsiya: ESP32 himoya bermaydi.
- UART: qurilma serial orqali buyruq qabul qiladi (Noise_XX bilan juftlangan) — jismoniy kirish kengaytma himoyasiga tayanadi. Dev rejimida JTAG ochiq.
- Secure boot yo'q: hujumchi flash'ga **yozsa** (kalitsiz ham) rasmni buzishi (DoS) yoki boshqa chiqarilgan rasmni qaytarishi mumkin; imzolangan yuklash faqat custom bootloader (IDF) bilan.
- Tekshirilmagan (apparat kerak): tashqaridan yoqish ketma-ketligi; `esp_partition_write` shifrlangan bo'limga (kalit generatsiyasi) prebuilt build'da ishlashi; `nvs_keys`ni bo'sh qoldirib birinchi yuklanishda generatsiya; ROM'ning `FLASH_CRYPT_CNT=0` paytida oddiy yozilgan shifrlangan baytlarni keyin to'g'ri deshifrlashi.
