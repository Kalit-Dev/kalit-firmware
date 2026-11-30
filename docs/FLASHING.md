# Kalit firmware: flash qilish va chiqarish (FLASHING)

Firmware versiyasi: **1.4.0** (`lib/kalit_core/device.h`, `Device::kFirmware`). Platforma: klassik ESP32 DevKit (4 MB flash).

## 1. Talablar

- ESP32 DevKit (CP2102 USB-UART ko'prigi bilan), **data** USB kabel (faqat zaryad kabeli ishlamaydi).
- Variant A (manbadan): Python 3 va [PlatformIO](https://platformio.org) (`pip install platformio` yoki `brew install platformio`).
- Variant B (tayyor bundle'dan): faqat `esptool` (`pip install esptool`).
- Native testlar uchun (ixtiyoriy): OpenSSL dev sarlavhalari (macOS: `brew install openssl@3`; Debian/Ubuntu: `libssl-dev`).

## 2. Manbadan flash qilish

```bash
pio run -e esp32dev               # kompilyatsiya
pio run -e esp32dev -t upload     # flash (USB orqali)
pio device monitor -b 115200      # log, "KALIT READY" chiqishi kerak
```

Portni PlatformIO o'zi topadi. Bir nechta qurilma bo'lsa: `pio run -e esp32dev -t upload --upload-port /dev/cu.usbserial-XXXX`.
Flash oldidan serial monitorni va brauzerdagi Kalit extension ulanishini yoping (port bir vaqtda bitta dastur uchun).

## 3. Release bundle'dan flash qilish (esptool)

Bundle'ni yig'ish (hech narsa flash qilinmaydi):

```bash
scripts/release.sh            # build + yig'ish
scripts/release.sh --skip-build   # mavjud build'dan yig'ish
```

Natija `release/kalit-fw-v<versiya>-<env>/` (va shu nomli `.zip`) ichida, masalan `release/kalit-fw-v1.4.0-esp32dev/`: `bootloader.bin`, `partitions.bin`, `boot_app0.bin`, `firmware.bin`, `SHA256SUMS`, `README.txt`.
Yuklab olingan bundle'ni avval tekshiring: `shasum -a 256 -c SHA256SUMS` (Linux: `sha256sum -c SHA256SUMS`).

Offsetlar (`partitions.csv` va klassik ESP32 qoidasi bo'yicha):

| Fayl | Offset | Manba |
|---|---|---|
| `bootloader.bin` | `0x1000` | ESP32 uchun qat'iy |
| `partitions.bin` | `0x8000` | ESP32 uchun qat'iy |
| `boot_app0.bin` | `0xe000` | `otadata` bo'limi |
| `firmware.bin` | `0x10000` | `app0` (ota_0) bo'limi |

```bash
cd release/kalit-fw-v1.4.0-esp32dev
esptool.py --chip esp32 --port /dev/cu.usbserial-XXXX --baud 460800 \
  write_flash -z --flash_mode dio --flash_freq 40m --flash_size 4MB \
  0x1000 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

(Yangi esptool'da `esptool` va `write-flash` yozuvi ham ishlaydi.) Bu buyruq `nvs` va `kvault` bo'limlariga yozmaydi, ya'ni mavjud vault saqlanadi.
Agar `partitions.csv` o'zgargan versiyadan yangilayotgan bo'lsangiz, bo'limlar siljishi mumkin: bunday holda `esptool.py erase_flash` qiling (**vault o'chadi**) va qaytadan onboarding qiling.

## 4. Birinchi yoqilish (onboarding)

1. Flash'dan keyin OLED'da boot ekrani (KALIT, progress chizig'i), so'ng "KALIT / Tayyor" ko'rinadi. Serial logda `PROTECT ...` va `KALIT READY` qatorlari bor.
2. Chrome'da Kalit extension'ni oching va qurilmani Serial orqali ulang (extension DevKit auto-reset'ini kutadi).
3. Pairing: qurilma OLED'da (va serial logda `PAIR CODE ##`) 2 xonali kodni ko'rsatadi; extension 3 ta variant beradi. OLED'dagi kodni kompyuterda 30 s ichida tanlang (mos kod bo'lmasa "Hech biri mos emas" ni tanlang). To'g'ri tanlovdan keyin OLED'da `YANGI KOMPYUTER` chiqadi: 10 s ichida qurilma tugmasini **qisqa** bosing, shundan keyingina kompyuter ulanadi ("Ulandi"). Uzun bosish rad etadi; vaqt tugasa ham hech narsa saqlanmaydi. Siz boshlamagan ulash so'rovini tasdiqlamang.
4. Extension onboarding'da master parol o'rnatiladi (qadamlar extension UI'da), keyin yozuv qo'shish mumkin. 10 ta noto'g'ri master parol vault'ni zavod holatiga qaytaradi. Tugma bilan ham tozalash mumkin: README, "Tugma bilan zavod holatiga qaytarish" (barcha ma'lumot o'chadi).

## 5. Versiyani ko'rish

- **Extension**: Settings, "Umumiy" (General) tabida "Firmware" qatori (qurilma holatidagi `firmware` maydoni).
- **Protokol**: handshake'dagi `fw` maydoni (extension ichida `deviceInfo.fw`).
- **OLED va serial**: hozirgi firmware versiyani OLED'da yoki serial logda chiqarmaydi (faqat `KALIT READY`). Ishonchli yo'l: extension Settings yoki bundle papkasi nomi `kalit-fw-v<versiya>-<env>`.

## 6. Benchmark (`esp32bench`)

```bash
pio run -e esp32bench -t upload && pio device monitor -b 115200
```

Har 10 s takrorlanadi; har o'lchov 3 marta (min/avg ms): PBKDF2 mbedtls / dasturiy / HW, `PBKDF2 MATCH` o'z-tekshiruvi, X25519, HKDF, ChaCha20-Poly1305, SHA-256, heap/stack. Monitorni extension ulanishidan oldin yoping. Benchmark'dan keyin oddiy firmware'ni qayta yuklang (`pio run -e esp32dev -t upload`).

O'lchangan natija (ESP32 DevKit, 100 000 iteratsiya PBKDF2-HMAC-SHA256):

| Yo'l | Vaqt |
|---|---|
| mbedtls (umumiy) | 10.4 s |
| dasturiy (midstate, default) | 3.4 s |
| HW SHA (`-DKALIT_PBKDF2_HW`) | 3.4 s |

Default (dasturiy midstate) qoldirilgan; tanlash bayroqlari va tafsilot: README "Performance".

## 7. Muhitlar (envs)

| Env | Vazifa |
|---|---|
| `esp32dev` | Asosiy firmware (DevKit). Vault oddiy `nvs` bo'limida. |
| `esp32secure` | `esp32dev` + `-DKALIT_SECURE_STORAGE`: vault shifrlangan NVS (`kvault`, kalitlar `nvs_keys`). Flash encryption yoqilmagan bo'lsa ishga tushmaydi (fail-closed). Faqat [SECURITY-HARDENING.md](SECURITY-HARDENING.md) bo'yicha; `scripts/secure/` skriptlari eFuse kuydiradi (qaytarilmaydi), standart holatda DRY-RUN. |
| `esp32bench` | Tezlik benchmark'i (`src/bench_main.cpp`), qurilmada oddiy firmware yo'q. |
| `native` | Apparatsiz Unity testlar, OpenSSL kriptosi: `pio test -e native`. |
| `native_mono` | Xuddi shu testlar, ESP32'dagi Monocypher yo'li bilan: `pio test -e native_mono`. |
| `native_app` | Interop binari (`.pio/build/native_app/program`), extension repo'sidagi interop testi uchun. |

## 8. Ulanish (pinlar)

Haqiqiy qiymatlar `include/pins.h`dan. To'liq sxema README'ning "Pinout va ulanish sxemasi" bo'limida.

| Funksiya | GPIO |
|---|---|
| Tashqi tugma (ixtiyoriy, GND ga, aktiv LOW) | GPIO27 |
| Onboard tugma (BOOT, doim ishlaydi) | GPIO0 |
| Tashqi LED (ixtiyoriy, 330 Ω orqali GND ga) | GPIO26 |
| LED (onboard, doim ishlaydi) | GPIO2 |
| Buzzer (ixtiyoriy, GND ga) | GPIO25 |
| OLED SDA (SSD1306, I2C, odatda `0x3C`) | GPIO21 |
| OLED SCL | GPIO22 |
| OLED VCC / GND | 3V3 / GND |

GPIO0 strapping pin: yoqish/reset paytida bosib turmang, aks holda ESP32 download rejimiga tushadi. SH1106 modul bo'lsa `platformio.ini`ga `-DKALIT_OLED_SH1106` qo'shing.

## 9. macOS: CP2102 muammosi

Belgilari: `pio device monitor`, `esptool` yoki upload'da `termios.error: (22, 'Invalid argument')`. Sabab: macOS 27 ichki CP210x drayveri `tcsetattr` chaqiruvini rad etadi. Tartib bilan sinab ko'ring:

1. USB kabelni chiqarib qayta ulang.
2. Portni ushlab turgan dasturlarni yoping (Chrome/Kalit extension'ning Serial ulanishi, boshqa monitor). Extension qo'lda uzilganda portni bo'shatadi.
3. Silicon Labs **CP210x VCP** drayverini o'rnating (Silicon Labs saytidan).
4. Mac'ni qayta ishga tushiring.

## 10. CI

`.github/workflows/ci.yml`: har push/PR'da `pio test -e native`, `-e native_mono`, `esp32dev`/`esp32secure`/`esp32bench`/`native_app` build'lari, `kFirmware` va README versiyasi mosligi tekshiruvi. `esp32dev` binarlari (`firmware.bin`, `bootloader.bin`, `partitions.bin`, `boot_app0.bin`) artifact sifatida yuklanadi.

## 8. ESP32-C3 Super Mini (tajribaviy)

Env: `esp32c3`. **Apparatda hali sinalmagan**, shuning uchun release'da "tajribaviy" deb belgilangan. Farqlari:

- **Pinlar** (`include/pins.h`): tugma BOOT (GPIO9) va tashqi GPIO3, LED GPIO8 (aktiv LOW) va tashqi GPIO10 (aktiv HIGH), buzzer GPIO6, OLED SDA GPIO4 / SCL GPIO5 (GPIO8/9 band).
- **USB:** native USB-Serial/JTAG (CDC), CP2102 chipi yo'q. Port nomi odatda `/dev/cu.usbmodem...`.
- **Yuklash:** `scripts/release.sh --env esp32c3`, so'ng `release/kalit-fw-v<ver>-esp32c3/README.txt` dagi esptool buyrug'i (bootloader `0x0` ga yoziladi, klassik ESP32'da `0x1000`). Yuklash rejimi: BOOT tugmasini bosib turib USB ulang.
- **Tezlik:** bitta yadro (160 MHz), master parolni ochish klassik ESP32'dan sekinroq bo'lishi mumkin. O'lchash: `pio run -e esp32c3bench -t upload && pio device monitor`.
- Barcha envlarni birga yig'ish: `scripts/release.sh --env all`.
