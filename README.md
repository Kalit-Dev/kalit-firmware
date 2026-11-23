# kalit-firmware

Kalit hardware parol menejerining firmware'i (PlatformIO, Arduino framework). Hozir **klassik ESP32 DevKit**, keyin **ESP32-S3**.
Chrome extension: [kalit-extension](https://github.com/Kalit-Dev/kalit-extension). Protokol spetsifikatsiyasi (`docs/protocol-v0.2.md`) **extension repo'sida** turadi (yagona manba).

> **Holat: dev-grade.** Flash encryption va secure boot yo'q, haqiqiy qurilmada hali sinalmagan (quyiga qarang). Haqiqiy parollar uchun ishlatmang.

## Nima qiladi

- USB-UART (115200) orqali `Noise_XX_25519_ChaChaPoly_SHA256` kanali, xabarlar CBOR, kadrlar `0x00 | COBS(data‖CRC16) | 0x00`.
- Host Noise static key bilan aniqlanadi; qurilma 4 tagacha hostni pin qiladi. Har bir pair/fill/save/delete **BOOT tugmasi** bilan tasdiqlanadi.
- Vault: master parol → PBKDF2-HMAC-SHA256 → ChaChaPoly bilan shifrlangan yozuvlar (NVS). Flash'da master parol va ochiq parollar yo'q.
- 10 noto'g'ri master parol → zavod holati (vault, hostlar va qurilma kaliti o'chadi).

## Apparat

| Narsa | Pin |
|---|---|
| Tasdiq tugmasi | GPIO0 (BOOT): **qisqa** bosish = qabul, **uzoq** (≥0.8 s) = rad |
| LED | GPIO2 (tasdiq kutilganda miltillaydi) |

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
lib/kalit_esp32/   ESP32 HAL (UART, NVS, BOOT tugma, LED, RNG)
lib/kalit_native/  native HAL (stdio, fayl Store) — interop va testlar
lib/monocypher/    Monocypher 4.0.2 (BSD-2/CC0): X25519, ChaCha20, Poly1305
src/main.cpp       ESP32 kirish nuqtasi · src/main_native.cpp — native binar
test/              Unity testlari (test_cobs, test_noise, test_codec, test_vault, test_device)
```

## Kripto tanlovlari

- ESP32'ning tayyor (prebuilt) Arduino mbedtls'ida ChaCha20/Poly1305 o'chirilgan, shuning uchun X25519 va ChaChaPoly **Monocypher** (RFC 8439 AEAD'ni o'zimiz yig'amiz), SHA-256/HMAC/PBKDF2 esa mbedtls (HW tezlatilgan).
- RNG: `esp_fill_random`; `bootloader_random_enable()` SAR ADC shovqinini yoqadi (Wi-Fi/BT o'chiq bo'lsa ham haqiqiy tasodifiylik uchun).

## Hozircha yo'q / cheklovlar

- **Haqiqiy DevKit'da sinalmagan:** kompilyatsiya va native testlar o'tgan; flash qilingan qurilma xulqi (UART, NVS, tugma, PBKDF2 vaqti, `bootloader_random_enable`) birinchi flash'dan keyin tekshirilishi kerak.
- Flash encryption, secure boot, NVS shifrlash, side-channel himoyasi yo'q (S3 bosqichi).
- DevKit'da ekran yo'q: pairing kodi tugma bosishni majburan bog'lamaydi (to'liq himoya ekranli S3'da).
- `updatedAt` doim 0 (RTC yo'q). Vault 32 yozuv, `site+username+title` ≤ 160 bayt.
- ESP32-S3: `platformio.ini` da izohli env bor; native USB CDC va pin xaritasi keyin.
