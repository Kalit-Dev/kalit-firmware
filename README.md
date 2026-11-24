# kalit-firmware

Kalit hardware parol menejerining firmware'i (PlatformIO, Arduino framework). Hozir **klassik ESP32 DevKit**, keyin **ESP32-S3**.
Chrome extension: [kalit-extension](https://github.com/Kalit-Dev/kalit-extension). Protokol spetsifikatsiyasi (`docs/protocol-v0.2.md`) **extension repo'sida** turadi (yagona manba).

> **Holat: dev-grade.** Flash encryption va secure boot yo'q, haqiqiy qurilmada hali sinalmagan (quyiga qarang). Haqiqiy parollar uchun ishlatmang.

## Nima qiladi

- USB-UART (115200) orqali `Noise_XX_25519_ChaChaPoly_SHA256` kanali, xabarlar CBOR, kadrlar `0x00 | COBS(data‖CRC16) | 0x00`.
- Host Noise static key bilan aniqlanadi; qurilma 4 tagacha hostni pin qiladi. Har bir pair/fill/save/delete **BOOT tugmasi** bilan tasdiqlanadi.
- Vault: master parol → PBKDF2-HMAC-SHA256 → ChaChaPoly bilan shifrlangan yozuvlar (NVS). Flash'da master parol va ochiq parollar yo'q.
- 10 noto'g'ri master parol → zavod holati (vault, hostlar va qurilma kaliti o'chadi).
- **Boshqaruv buyruqlari (v0.2.0):** `CHANGE_MASTER` (barcha yozuvlar qayta shifrlanadi; staging + commit flag, tok o'chsa ham vault butun qoladi), `UPDATE_ENTRY` (sayt o'zgarmas), `LIST_HOSTS`, `REVOKE_HOST`. Rollar yo'q: pin qilingan har host chaqira oladi. `CHANGE_MASTER`/`UPDATE_ENTRY`/`REVOKE_HOST` tugma tasdig'ini talab qiladi; `LIST_HOSTS` tasdiqsiz va vault qulflangan holatda ham ishlaydi. Shartnoma: `docs/protocol-v0.3.md` (extension repo'sida).

## Apparat

| Narsa | Pin |
|---|---|
| Tasdiq tugmasi | GPIO0 (BOOT): **qisqa** bosish = qabul, **uzoq** (≥0.8 s) = rad |
| LED | GPIO2 (tasdiq kutilganda miltillaydi) |
| OLED (SSD1306, I²C) | SDA=GPIO21, SCL=GPIO22 |

### Pinout va ulanish sxemasi

Konfiguratsiya: **ESP32 DevKit + OLED ekran (SSD1306, I²C, 128×64, 0.96") + tugma**. Boshqa hech narsa kerak emas. Kompyuterga data USB kabel bilan ulanadi.

| Funksiya | GPIO | Yo'nalish | Izoh |
|---|---|---|---|
| UART0 TX | GPIO1 | chiqish | USB-UART ko'prigiga (platada); boshqa narsa ulamang |
| UART0 RX | GPIO3 | kirish | USB-UART ko'prigidan (platada) |
| OLED SDA | GPIO21 | I²C data | Arduino ESP32 default `Wire` pini |
| OLED SCL | GPIO22 | I²C clock | Arduino ESP32 default `Wire` pini |
| OLED VCC | 3V3 | quvvat | 3.3 V (5 V emas) |
| OLED GND | GND | — | |
| Tasdiq tugmasi | GPIO0 | kirish, `INPUT_PULLUP` | aktiv LOW. Onboard BOOT tugmasi shu pinda; tashqi tugmani unga parallel ulash mumkin |
| LED | GPIO2 | chiqish | onboard ko'k LED (platada tayyor, ulash shart emas; tasdiq kutilganda miltillaydi) |

OLED I²C manzili odatda `0x3C` (ba'zi modullarda `0x3D`). Ichki pull-up'lar zaif bo'lgani uchun ko'pchilik OLED modullarida SDA/SCL pull-up (4.7k) o'rnatilgan; yo'q bo'lsa 4.7k rezistorlarni 3V3'ga qo'shing.

```
  Kompyuter (Chrome + kalit-extension)
        ║  USB data kabel (UART0, 115200)
        ▼
 ┌────────────────────────────┐                ┌──────────────────────┐
 │        ESP32 DevKit        │                │  OLED SSD1306 128x64 │
 │                            │                │  I2C, adres 0x3C     │
 │                       3V3  ●────────────────● VCC                  │
 │                       GND  ●────────────────● GND                  │
 │                  GPIO22 SCL●────────────────● SCL                  │
 │                  GPIO21 SDA●────────────────● SDA                  │
 │                            │                └──────────────────────┘
 │                            │
 │   (BOOT)  GPIO0            │          ┌─────────┐
 │           ●────────────────┼──────────┤  TUGMA  ├───────┐
 │                            │          └─────────┘       │
 │                       GND  ●────────────────────────────┘
 └────────────────────────────┘
   GPIO0: ichki pull-up, bosilganda LOW.
   Onboard BOOT tugmasi ham shu pinda (parallel).
```

Aniq sim ro'yxati (sxemadan o'qish qiyin bo'lsa):

```
 OLED GND ──► ESP32 GND
 OLED VCC ──► ESP32 3V3
 OLED SCL ──► ESP32 GPIO22
 OLED SDA ──► ESP32 GPIO21

 Tugma uchi 1 ──► ESP32 GPIO0     (ichki pull-up yoqilgan, rezistor shart emas)
 Tugma uchi 2 ──► ESP32 GND       (bosilganda GPIO0 = LOW)
```

Ba'zi OLED modullarida pin tartibi `VCC GND SCL SDA` bo'ladi, boshqalarida `GND VCC SCL SDA`: modul belgisiga qarang, sxemadagi tartibga emas.

**Strapping pinlar (muhim):**
- **GPIO0**: reset paytida LOW bo'lsa ESP32 *flash (download) rejimiga* tushadi. Yoqilayotganda/reset bo'layotganda tugmani bosib turmang, aks holda firmware ishga tushmaydi (`waiting for download`).
- **GPIO2**: boot paytida LOW yoki ulanmagan bo'lishi kerak (onboard LED shunday).
- **GPIO1/GPIO3** (UART0) kadrlar va log kanali, boshqa maqsadga ishlatilmaydi.
- GPIO21/22 strapping pin emas, shuning uchun OLED boot'ga xalaqit bermaydi.

> OLED (U8g2, `lib/kalit_esp32/oled_display.cpp`), minimal va jiddiy UI, 400 kHz I²C:
> - **Boot:** KALIT yozuvi, yupqa progress chizig'i va bosqich nomi (kalit, hostlar, vault).
> - **Kutish:** statik "KALIT / Tayyor". Burn-in himoyasi: har 30 s da yozuv bir necha pixelga siljiydi, 60 s dan keyin ekran xira bo'ladi. Faqat holat o'zgarganda qayta chiziladi.
> - **Tasdiq:** sarlavhada amal nomi va qolgan soniyalar, pastda yupqa qolgan vaqt chizig'i (yagona animatsiya). Pairing kodi katta raqamlarda. Sayt nomi ASCII'ga tozalanadi va o'rtasi qisqartiriladi (domen oxiri doim ko'rinadi).
> - **Natija:** statik ikonka (galochka, X, soat) + matn.
>
> Haqiqiy ekranda hali sinalmagan (shrift o'lchamlari kod bo'yicha hisoblangan). Modul SH1106 bo'lsa `platformio.ini` da `-DKALIT_OLED_SH1106` qo'shing. ESP32-S3 uchun pin xaritasi alohida bo'ladi.

**Production PCB (ESP32-S3-MINI-1, USB-C, LiPo, OLED):** [`hardware/`](hardware/README.md) (v0 dizayn paketi, hali zakazga tayyor emas).

Tasdiq 10 s ichida, birinchi 0.5 s dagi bosishlar e'tiborsiz (guard). Pairing kodi (4 xona) extension'da ko'rinadi va qurilma uni serial monitorga `PAIR CODE ####` deb yozadi.

## Build va flash

```bash
pip install platformio            # yoki: brew install platformio
pio run -e esp32dev               # kompilyatsiya
pio run -e esp32dev -t upload     # flash (DevKit USB orqali)
pio device monitor -b 115200      # log: "KALIT READY"
```

Eslatma: DevKit'da port ochilganda auto-reset bo'ladi; extension buni kutadi va handshake'ni bir marta qayta urinadi.
Serial monitor'ni extension ulanishidan **oldin** yoping (port bir vaqtda bitta dastur uchun).

`KALIT_KDF_ITER` (platformio.ini): PBKDF2 iteratsiyalari, hozir 100000. Maqsad ≈1 s; qurilmada o'lchab sozlang.

## Testlar (apparatsiz)

```bash
pio test -e native         # OpenSSL kriptosi bilan
pio test -e native_mono    # ESP32'da ishlatiladigan Monocypher kriptosi bilan (xuddi shu testlar)
pio run -e native_app      # interop binari -> .pio/build/native_app/program
```

Extension repo'sidagi `pnpm test` shu binarni (`../kalit-firmware` yoki `$KALIT_FIRMWARE_DIR`) topsa, haqiqiy TS ↔ C++ interop testini ishga tushiradi; topmasa skip qiladi.
Noise qatlami rasmiy `cacophony` test vektori va TS tomonidan yaratilgan transkript bilan bayt-ma'noda tekshiriladi.

OpenSSL yo'li: `OPENSSL_DIR` env, aks holda Homebrew `openssl@3`, aks holda `/usr` (`scripts/native_openssl.py`).

## Tuzilma

```
lib/kalit_core/    apparatdan mustaqil mantiq: cobs, noise_xx, crypto*, cbor, domain, vault, confirm, device
lib/kalit_hal/     interfeyslar (Link, Rng, Store, Button, Clock, Led, Log)
lib/kalit_esp32/   ESP32 HAL (UART, NVS, BOOT tugma, LED, RNG, OLED)
lib/kalit_native/  native HAL (stdio, fayl Store) — interop va testlar
lib/monocypher/    Monocypher 4.0.2 (BSD-2/CC0): X25519, ChaCha20, Poly1305
src/main.cpp       ESP32 kirish nuqtasi · src/main_native.cpp — native binar
test/              Unity testlari (test_cobs, test_noise, test_codec, test_vault, test_device, test_textfit)
```

## Kripto tanlovlari

- ESP32'ning tayyor (prebuilt) Arduino mbedtls'ida ChaCha20/Poly1305 o'chirilgan, shuning uchun X25519 va ChaChaPoly **Monocypher** (RFC 8439 AEAD'ni o'zimiz yig'amiz), SHA-256/HMAC/PBKDF2 esa mbedtls (HW tezlatilgan).
- RNG: `esp_fill_random`; `bootloader_random_enable()` SAR ADC shovqinini yoqadi (Wi-Fi/BT o'chiq bo'lsa ham haqiqiy tasodifiylik uchun).

## Hozircha yo'q / cheklovlar

- **Haqiqiy DevKit'da sinalmagan:** kompilyatsiya va native testlar o'tgan; flash qilingan qurilma xulqi (UART, NVS, tugma, PBKDF2 vaqti, `bootloader_random_enable`) birinchi flash'dan keyin tekshirilishi kerak.
- Flash encryption, secure boot, NVS shifrlash, side-channel himoyasi yo'q (S3 bosqichi).
- Pairing kodi endi OLED'da ko'rinadi, lekin tugma bosish kodni solishtirishga majburlamaydi (kodni foydalanuvchi extension'dagi bilan solishtiradi).
- `updatedAt` doim 0 (RTC yo'q). Vault 32 yozuv, `site+username+title` ≤ 160 bayt.
- ESP32-S3: `platformio.ini` da izohli env bor; native USB CDC va pin xaritasi keyin.
