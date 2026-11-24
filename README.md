# kalit-firmware

Kalit hardware parol menejerining firmware'i (PlatformIO, Arduino framework). Hozir **klassik ESP32 DevKit**, keyin **ESP32-S3**.
Chrome extension: [kalit-extension](https://github.com/Kalit-Dev/kalit-extension). Protokol spetsifikatsiyasi (`docs/protocol-v0.2.md`) **extension repo'sida** turadi (yagona manba).

> **Holat: dev-grade, fw 1.3.0.** Standart build'da flash encryption va secure boot yo'q; himoyalangan saqlash (`esp32secure`) ixtiyoriy va apparatda hali sinalmagan ([docs/SECURITY-HARDENING.md](docs/SECURITY-HARDENING.md)). Kompilyatsiya, native testlar va benchmark (`esp32bench`) DevKit'da bajarilgan; to'liq extension oqimi haqiqiy qurilmada hali to'liq sinalmagan. Haqiqiy parollar uchun ishlatmang.

Flash qilish, release bundle, benchmark va macOS drayver muammosi: **[docs/FLASHING.md](docs/FLASHING.md)**. Himoyalangan saqlash (opt-in): **[docs/SECURITY-HARDENING.md](docs/SECURITY-HARDENING.md)**.

Asosiy buyruqlar:

```bash
pio run -e esp32dev -t upload     # flash
pio test -e native                # testlar (native_mono ham)
scripts/release.sh                # release/kalit-fw-v<versiya>/ bundle (flash qilmaydi)
```

## Nima qiladi

- USB-UART (115200) orqali `Noise_XX_25519_ChaChaPoly_SHA256` kanali, xabarlar CBOR, kadrlar `0x00 | COBS(data‖CRC16) | 0x00`.
- Host Noise static key bilan aniqlanadi; qurilma 4 tagacha hostni pin qiladi. Har bir fill/save/delete **BOOT tugmasi** bilan tasdiqlanadi. Pairing tugmasiz: foydalanuvchi 2 xonali kodni kompyuterda tanlaydi, host `PAIR_VERIFY {match:true}` yuborsa qurilma darhol pin qiladi (pastga qarang). Qurilma foydalanuvchi tanlovini o'zi tekshira olmaydi: **MITM yoki buzilgan host jismoniy ishtiroksiz (tugmasiz) o'zini pin qila oladi.** Vault'ga kirish baribir master parolni, har fill/save/delete esa tugma bosishni talab qiladi.
- Vault: master parol → PBKDF2-HMAC-SHA256 → ChaChaPoly bilan shifrlangan yozuvlar (NVS). Flash'da master parol va ochiq parollar yo'q.
- **Himoyalangan saqlash (opt-in, `esp32secure`):** vault shifrlangan NVS bo'limida (`kvault`, kalitlar `nvs_keys`); flash encryption yoqilmagan bo'lsa fail-closed. Standart `esp32dev` bunday emas. Tafsilot: docs/SECURITY-HARDENING.md.
- 10 noto'g'ri master parol → zavod holati (vault, hostlar va qurilma kaliti o'chadi).
- **Boshqaruv buyruqlari (v0.2.0):** `CHANGE_MASTER` (barcha yozuvlar qayta shifrlanadi; staging + commit flag, tok o'chsa ham vault butun qoladi), `UPDATE_ENTRY` (sayt o'zgarmas), `LIST_HOSTS`, `REVOKE_HOST`. Rollar yo'q: pin qilingan har host chaqira oladi. `CHANGE_MASTER`/`UPDATE_ENTRY`/`REVOKE_HOST` tugma tasdig'ini talab qiladi; `LIST_HOSTS` tasdiqsiz va vault qulflangan holatda ham ishlaydi. Shartnoma: `docs/protocol-v0.3.md` (extension repo'sida).
- **Ommaviy import (v0.4.0):** `IMPORT_BEGIN {count: 1..32}` bitta tugma tasdig'i ("`N ta yozuv`", OLED sarlavhasi `IMPORT`) bilan sessiya ochadi; sessiya ichida `count` tagacha `ADD_ENTRY` (web/secret) tugmasiz o'tadi. Sessiya tugaydi: `count` ta muvaffaqiyatli add, 120 s, `IMPORT_END {} -> {added}` (idempotent, tasdiqsiz), `LOCK`, ulanish uzilishi/qayta ulanish, factory reset. Muvaffaqiyatsiz add hisobga olinmaydi. `count` bo'sh joydan oshsa yoki sessiya allaqachon ochiq bo'lsa `INVALID_STATE`. Faqat `ADD_ENTRY` yengillashadi: `GET_CREDENTIAL`, `REVEAL_SECRET`, `UPDATE_ENTRY`, `DELETE_ENTRY`, `CHANGE_MASTER`, `REVOKE_HOST` har doim o'z tugma bosishini talab qiladi (`PAIR_HOST` tugmasiz, kod tanlovi bilan).
- **Shifrlangan zaxira (v0.5.0, protokol v0.6):** `EXPORT_BEGIN {passphrase 10..128 bayt} -> {count, salt(16), iter=200000}` BITTA tugma tasdig'i ("`N ta yozuv`", OLED `ZAXIRA`) bilan barcha yozuvlarni (web va secret) qamraydi; keyin `EXPORT_GET {index} -> {blob}` har yozuv uchun tugmasiz, `EXPORT_END {}`. Kalit = PBKDF2-HMAC-SHA256(passphrase, salt, iter); blob = ChaCha20-Poly1305(nonce = 4 nol || u64 BE index, AAD = "KALITBK1" || u32 BE count || u32 BE index) ustida CBOR `{s,u,p,t,k}`; ochiq parol qurilmadan chiqmaydi, host faqat shifrlangan bloblarni uzatadi (index/count AAD'da: almashtirish, takrorlash, tushirib qoldirish autentifikatsiyada qo'lga tushadi). Eksport sessiyasi 120 s, `EXPORT_END`/`LOCK`/uzilish/wipe bilan tugaydi, shu vaqt `ADD/UPDATE/DELETE_ENTRY` va `CHANGE_MASTER` `BUSY`. `RESTORE_BEGIN {passphrase, salt, iter 100000..1000000, count 1..32}` (bitta tasdiq, OLED `TIKLASH`) -> `RESTORE_ENTRY {index, blob} -> {result: "added"|"duplicate"}` (kind+site+username bir xil = dublikat, o'tkazib yuboriladi; secret uchun title ham) -> `RESTORE_END -> {added, skipped}` (sessiyasiz `{0,0}`). Noto'g'ri passphrase/buzilgan blob = `BAD_PASSWORD`, sessiyani yopadi va master urinish hisoblagichiga tegmaydi. Import, eksport va restore sessiyalari bir vaqtda ochilmaydi. Eng katta blob: 1127 bayt.

- **Sig'im va sahifalash (v0.7, fw 1.1.0):** vault 256 yozuvgacha (har yozuv NVS'da alohida `eNN` kalitda; `kvault` bo'limi 512 KB). `LIST {cursor?}` bir javobda <= 16 yozuv + `next` (cursor) qaytaradi; host `next` yo'qolguncha so'raydi. `IMPORT_BEGIN`/`RESTORE_BEGIN` count 1..256.
- **updatedAt:** `ADD_ENTRY`/`UPDATE_ENTRY`/`RESTORE_ENTRY` ixtiyoriy `now` (unix soniya) qabul qiladi va yozuvga yozadi; yo'q bo'lsa 0 (UPDATE'da o'zgarmaydi).
- **Qurilma auto-lock:** `KALIT_AUTOLOCK_MS` (standart 300000 = 5 daqiqa, 0 = o'chiq) davomida so'rov bo'lmasa vault qulflanadi, sessiyalar yopiladi, host'ga `LOCKED` hodisasi yuboriladi, OLED'da "Qulflandi".
- **MUHIM (partitions.csv o'zgardi):** vault endi doim `kvault` bo'limida (standart build ham). Eski 1.0.0 qurilmada vault ko'chirilmaydi va to'liq flash (partitions.bin bilan) kerak; avval zaxira (EXPORT) oling.

- **Pairing kodini tasdiqlash (protokol v0.11, fw 1.3.0):** `PAIR_HOST` tugma so'ramaydi. Qurilma OLED'da 2 xonali SAS'ni ko'rsatadi ("KODNI TANLANG", pastda "Kompyuterda tanlang", 30 s taymer chizig'i), tugma **o'qilmaydi** va `CONFIRM_PENDING {action:"pair", code, phase:"verify", timeoutMs:30000}` yuboradi. Extension 3 ta kod (1 haqiqiy + 2 tasodifiy) va "Hech biri mos emas" ni ko'rsatadi, tanlovni `PAIR_VERIFY {match}` bilan yuboradi. `match=true` = host **darhol** pin qilinadi (tugma bosqichi yo'q; 5-host eng eskisini chiqaradi), OLED'da "Ulandi"; `match=false` = `USER_REJECTED`, hech narsa pin qilinmaydi; 30 s ichida tanlov bo'lmasa `TIMEOUT`. Hodisalar/javoblar tartibi: `CONFIRM_DONE`, `PAIR_VERIFY {}`, keyin `PAIR_HOST` natijasi. Pairing kutilayotganda `GET_STATUS` va `PAIR_VERIFY` dan boshqa buyruqlar `BUSY`; yangi handshake kutilayotgan pairing'ni bekor qiladi. Eski extension (PAIR_VERIFY'siz) bilan pairing ishlamaydi. **Cheklov:** `match` ni qurilma bilan Noise sessiyasini tutgan tomon yuboradi — extension va qurilma orasidagi faol MITM yoki buzilgan host `match:true` ni o'zi yuborib, jismoniy ishtiroksiz pin qila oladi (egasining ongli qarori). Vault baribir master parolsiz ochilmaydi va har fill/save/delete tugma talab qiladi; begona hostni `LIST_HOSTS`/`REVOKE_HOST` bilan olib tashlang. Tafsilot: `docs/protocol-v0.11.md` (extension repo'sida).
- **TOTP / 2FA kodlari (protokol v0.9):** login yozuviga `totp` seed biriktiriladi (10..64 bayt, vault yozuvi ichida ChaChaPoly bilan shifrlangan; qurilmadan hech qachon chiqmaydi, `LIST`da faqat `hasTotp`). `GET_TOTP {id, origin?, now}` tugma tasdig'idan keyin HMAC-SHA1/30 s/6 raqamli kodni qaytaradi. RTC yo'q: vaqtni host beradi; qurilma vaqtni tasdiq ekranida ko'rsatadi (`HH:MMZ`), orqaga ketishni rad etadi (eng katta tasdiqlangan vaqt, flash'ga soatiga bir marta) va 2023 dan oldingi vaqtni qabul qilmaydi. Seed shifrlangan zaxiraga (`o` kaliti) kiradi. Tafsilot: `docs/protocol-v0.9.md` (extension repo'sida).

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
> - **Tasdiq:** sarlavhada amal nomi va qolgan soniyalar, pastda yupqa qolgan vaqt chizig'i (yagona animatsiya). Sayt nomi ASCII'ga tozalanadi va o'rtasi qisqartiriladi (domen oxiri doim ko'rinadi).
> - **Pairing:** verify ekrani: "KODNI TANLANG", 2 xonali kod katta raqamlarda, pastda "Kompyuterda tanlang" va 30 s taymer (tugma o'qilmaydi). Kompyuterda to'g'ri kod tanlangach qisqa "Ulandi" xabari va bosh ekran (tugma bosqichi yo'q).
> - **Natija:** statik ikonka (galochka, X, soat) + matn.
>
> Haqiqiy ekranda hali sinalmagan (shrift o'lchamlari kod bo'yicha hisoblangan). Modul SH1106 bo'lsa `platformio.ini` da `-DKALIT_OLED_SH1106` qo'shing. ESP32-S3 uchun pin xaritasi alohida bo'ladi.

**Production PCB (ESP32-S3-MINI-1, USB-C, LiPo, OLED):** [`hardware/`](hardware/README.md) (v0 dizayn paketi, hali zakazga tayyor emas).

Tasdiq 10 s ichida, birinchi 0.5 s dagi bosishlar e'tiborsiz (guard). Pairing'da tugma umuman ishlatilmaydi: verify bosqichi 30 s, tanlov kompyuterda; `match:true` kelishi bilan host pin qilinadi. Extension "Kod mos kelmadi" degan bo'lsa-yu, OLED'da "Ulandi" chiqsa — bu MITM belgisi: `REVOKE_HOST` bilan begona hostni olib tashlang. Qurilma pairing kodini (2 xona) tashxis log'iga `PAIR CODE ##` deb yozadi (native build'da stderr). Haqiqiy qurilmada port extension'da band bo'lgani uchun serial monitor bilan kodni ko'rib bo'lmaydi; extension bu qatorni o'z konsoliga chiqarmaydi — kodni faqat OLED'dan solishtiring.

## Build va flash

```bash
pip install platformio            # yoki: brew install platformio
pio run -e esp32dev               # kompilyatsiya
pio run -e esp32dev -t upload     # flash (DevKit USB orqali)
pio device monitor -b 115200      # log: "KALIT READY"
```

Eslatma: DevKit'da port ochilganda auto-reset bo'ladi; extension buni kutadi va handshake'ni bir marta qayta urinadi.
Serial monitor'ni extension ulanishidan **oldin** yoping (port bir vaqtda bitta dastur uchun).

`KALIT_KDF_ITER` (platformio.ini): PBKDF2 iteratsiyalari, hozir 100000. Qurilmada `esp32bench` bilan o'lchab sozlang (pastdagi "Performance").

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
test/              Unity testlari (test_cobs, test_noise, test_codec, test_vault, test_device, test_textfit, test_pbkdf2)
src/bench_main.cpp tezlik benchmark'i (`esp32bench` env)
```

## Kripto tanlovlari

- ESP32'ning tayyor (prebuilt) Arduino mbedtls'ida ChaCha20/Poly1305 o'chirilgan, shuning uchun X25519 va ChaChaPoly **Monocypher** (RFC 8439 AEAD'ni o'zimiz yig'amiz), SHA-256/HMAC esa mbedtls (HW tezlatilgan). PBKDF2 `lib/kalit_core/pbkdf2_esp32.cpp`da: ipad/opad midstate'lari bir marta hisoblanadi, har iteratsiya aynan 2 SHA-256 bloki (natija standart PBKDF2 bilan bit-ma'noda bir xil).
- RNG: `esp_fill_random`; `bootloader_random_enable()` SAR ADC shovqinini yoqadi (Wi-Fi/BT o'chiq bo'lsa ham haqiqiy tasodifiylik uchun).

## Performance

Master parolni ochish (UNLOCK) = **bitta** PBKDF2-HMAC-SHA256, `KALIT_KDF_ITER` (100000) iteratsiya = 200 000 SHA-256 bloki; qurilmadagi vaqtning deyarli hammasi shu. CHANGE_MASTER ikkita KDF (eski parol tekshiruvi + yangi). Qolgani: Noise XX handshake'dagi X25519 (Monocypher), NVS yozuvlari (urinish hisoblagichi UNLOCK'da 2 marta yoziladi — xavfsizlik uchun shart), 32 gacha yozuvni deshifrlash.

Nima qilingan (xavfsizlik parametrlari o'zgarmagan, natija bit-ma'noda bir xil):
- `pbkdf2_midstate.h`: HMAC midstate'lari oldindan, iteratsiyada 2 blok, ochilgan (unrolled) `-O3` SHA-256 compress. Native testlar (`test_pbkdf2`) uni OpenSSL va RFC vektorlariga qarshi tekshiradi.
- Birinchi chaqiruvda 3 iteratsiyali o'z-tekshiruv mbedtls bilan solishtiriladi; mos kelmasa avtomatik mbedtls'ga qaytadi.
- Monocypher `-O2` bilan kompilyatsiya qilinadi (`lib/monocypher/library.json`), Arduino default'i `-Os`.

PBKDF2 yo'lini tanlash (`build_flags`): default = dasturiy midstate; `-DKALIT_PBKDF2_HW` = ESP32 HW SHA (klassik ESP32 HW'si holatni yozib bera olmaydi, shuning uchun 4 HW blok/iter); `-DKALIT_PBKDF2_MBEDTLS` = eski umumiy mbedtls. Qaysi biri tezroq ekanini qurilmada o'lchang va kerak bo'lsa `platformio.ini`ga bayroq qo'shing.

O'lchash (ESP32 DevKit kerak):

```bash
pio run -e esp32bench -t upload && pio device monitor -b 115200
```

Chiqishda har o'lchov 3 marta (min/avg ms): PBKDF2 mbedtls / dasturiy / HW, `PBKDF2 MATCH` o'z-tekshiruvi, X25519, HKDF, ChaCha20-Poly1305 1 KiB, SHA-256 1 KiB, heap/stack. Har 10 s takrorlanadi. Extension ulanishidan oldin monitorni yoping.

Iteratsiya soni kelishuvi: vaqt `KALIT_KDF_ITER`ga chiziqli; xavfsizlik (oflayn brute-force narxi) ham chiziqli. Kamaytirish tezlashtiradi, lekin qurilma o'g'irlansa parolni topish arzonlashadi (urinish hisoblagichi flash'ni to'g'ridan-to'g'ri o'qiydigan hujumchini to'xtatmaydi). Hozirgi 100000 saqlangan; faqat o'lchovdan keyin va ongli ravishda o'zgartiring.

## Hozircha yo'q / cheklovlar

- **To'liq sinalmagan:** kompilyatsiya, native testlar va `esp32bench` (DevKit'da: PBKDF2 100k iter. mbedtls 10.4 s, dasturiy 3.4 s, HW 3.4 s) bajarilgan; to'liq qurilma xulqi (UART, NVS, tugma, PBKDF2 vaqti, `bootloader_random_enable`) birinchi flash'dan keyin tekshirilishi kerak.
- Standart `esp32dev` build'da flash encryption, secure boot va NVS shifrlash yo'q; `esp32secure` NVS shifrlashni opt-in beradi (flash encryption eFuse'larini qo'lda kuydirish kerak, apparatda sinalmagan: docs/SECURITY-HARDENING.md). Side-channel himoyasi yo'q.
- Pairing kodi (SAS) 2 xona (~6.6 bit, 100 variant) — egasining qarori. Bu zaif: himoya butunlay foydalanuvchining OLED'dagi kodni kompyuterdagi variantlar bilan solishtirishiga tayanadi (1/100 ehtimol bilan MITM kodi tasodifan mos keladi).
- Pairing tanlovi (`PAIR_VERIFY {match}`) host tomonidan xabar qilinadi va **tugma bosqichi yo'q**: qurilma tanlovni tekshira olmaydi, shuning uchun extension va qurilma orasidagi faol MITM yoki buzilgan host `match:true` ni o'zi yuborib, jismoniy ishtiroksiz o'zini pin qila oladi. Himoya — tasodifiy qabul qilishning oldini olish va MITM'ni extension'da aniqlash. Pin qilingan host baribir master parolsiz vault'ni ocha olmaydi va har fill/save/delete tugma talab qiladi. Tanlovni qurilmaning o'zida qilish (kuchliroq variant) hali yo'q.
- `updatedAt` doim 0 (RTC yo'q). Vault 32 yozuv, `site+username+title` ≤ 160 bayt.
- ESP32-S3: `platformio.ini` da izohli env bor; native USB CDC va pin xaritasi keyin.
