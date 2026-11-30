# Kalit — firmware

**Kalit** — parollaringizni brauzerda emas, o'zingizning **ESP32 qurilmangizda** saqlaydigan apparat parol menejeri.
Bu repo uning qurilma dasturi (PlatformIO, Arduino framework, C++). Brauzer tomoni:
[kalit-extension](https://github.com/Kalit-Dev/kalit-extension). Protokol spetsifikatsiyasi (yagona manba)
**extension repo'sining `docs/` papkasida** turadi. 

> **Holat: dev-grade, fw 1.4.0.** Kompilyatsiya, native testlar va tezlik benchmark'i klassik ESP32 DevKit'da
> bajarilgan; to'liq extension oqimi haqiqiy qurilmada hali to'liq sinalmagan. Standart build'da flash encryption va
> secure boot **yo'q**. **Haqiqiy, muhim parollar uchun ishlatmang.** Aloqa faqat USB orqali; Bluetooth ko'zda tutilmagan.

## Mundarija

- [Kalit — firmware](#kalit--firmware)
  - [Mundarija](#mundarija)
  - [Nima qiladi](#nima-qiladi)
  - [Qo'llab-quvvatlanadigan platalar](#qollab-quvvatlanadigan-platalar)
  - [Tezkor boshlash](#tezkor-boshlash)
  - [Apparat va ulanish](#apparat-va-ulanish)
    - [Klassik ESP32 DevKit sxemasi](#klassik-esp32-devkit-sxemasi)
    - [OLED ekran](#oled-ekran)
  - [Xavfsizlik](#xavfsizlik)
    - [Juftlash](#juftlash)
    - [Tugmasiz autofill](#tugmasiz-autofill)
  - [Protokol imkoniyatlari](#protokol-imkoniyatlari)
  - [Testlar](#testlar)
  - [Loyiha tuzilmasi](#loyiha-tuzilmasi)
  - [Kripto tanlovlari](#kripto-tanlovlari)
  - [Tezlik](#tezlik)
  - [Cheklovlar](#cheklovlar)
  - [Hujjatlar](#hujjatlar)

## Nima qiladi

- **Parollarni saqlaydi.** Vault 256 yozuvgacha: veb parollar, maxfiy yozuvlar, maxfiy eslatmalar va TOTP (2FA) seed'lari.
  Master parol PBKDF2-HMAC-SHA256 orqali kalitga aylantiriladi, yozuvlar ChaChaPoly bilan shifrlanadi. Flash'da master
  parol ham, ochiq parollar ham yo'q.
- **Sezgir amallarni tugma bilan tasdiqlatadi.** Parolni berish, saqlash, o'chirish, yangilash, 2FA kodi va yangi
  kompyuterni ulash qurilmadagi tugma bosilgandan keyingina bajariladi (10 soniya, so'ng rad). Standart holatda har bir
  autofill ham tugma so'raydi; foydalanuvchi buni alohida veb yozuv uchun o'chirishi mumkin
  ([Tugmasiz autofill](#tugmasiz-autofill), xavfi shu yerda). Import, zaxira va tiklash bitta tasdiq bilan ishlaydi.
- **Kompyuter bilan shifrlangan kanal orqali gaplashadi.** USB-UART (115200) ustida `Noise_XX_25519_ChaChaPoly_SHA256`,
  xabarlar CBOR, kadrlar `0x00 | COBS(data‖CRC16) | 0x00`. Host Noise static kaliti bilan tanilib, 4 tagacha host pin qilinadi.
- **Parolni o'zi yaratadi va tekshiradi.** Parol, PIN yoki so'zlardan iborat parol qurilmada yaratiladi; zaif va takroriy
  parollar ham qurilmada aniqlanadi. Ochiq parol qurilmadan chiqmaydi.
- **Zaxira va import.** Shifrlangan zaxira (alohida paroli bilan) va ommaviy import: har biri bitta tugma tasdig'i bilan.
- **O'zini himoya qiladi.** 10 ta noto'g'ri master paroldan so'ng zavod holatiga qaytadi (vault, hostlar va qurilma kaliti
  o'chadi); [tugma bilan](#tugma-bilan-zavod-holatiga-qaytarish) ham tozalash mumkin. Faolsizlikdan keyin avtomatik qulflanadi (standart 5 daqiqa, OLED'da "Qulflandi").

## Qo'llab-quvvatlanadigan platalar

| Plata | Env | Holat |
|---|---|---|
| ESP32 DevKit (klassik, 4 MB) | `esp32dev` | Asosiy, sinalgan |
| ESP32 DevKit, himoyalangan saqlash | `esp32secure` | Opt-in, apparatda **sinalmagan** ([SECURITY-HARDENING](docs/SECURITY-HARDENING.md)) |
| ESP32-C3 Super Mini | `esp32c3` | Tajribaviy, apparatda sinalmagan ([FLASHING §8](docs/FLASHING.md)) |
| ESP32-S3 | — | Rejada (`platformio.ini` da izohli env); native USB va pin xaritasi keyin |
| Production PCB (ESP32-S3-MINI-1, USB-C, LiPo, OLED) | — | Dizayn paketi: [`hardware/`](hardware/README.md), zakazga hali tayyor emas |

Klassik ESP32 va C3'da USB OTG yo'q, shuning uchun HID klaviatura yoki USB disk rejimi faqat S3'da mumkin.

## Tezkor boshlash

Talablar: ESP32 DevKit, **data** USB kabel (faqat zaryad kabeli ishlamaydi), Python 3 va
[PlatformIO](https://platformio.org) (`pip install platformio` yoki `brew install platformio`).

```bash
pio run -e esp32dev               # kompilyatsiya
pio run -e esp32dev -t upload     # flash (USB orqali)
pio device monitor -b 115200      # log: "KALIT READY"
```

- Bir nechta qurilma bo'lsa: `--upload-port /dev/cu.usbserial-XXXX`.
- Serial monitorni va brauzerdagi Kalit ulanishini flash oldidan **yoping**: port bir vaqtda bitta dastur uchun.
- DevKit'da port ochilganda avto-reset bo'ladi; extension buni kutadi va handshake'ni bir marta qayta urinadi.

Tayyor release bundle'dan (faqat `esptool` bilan) flash qilish, bundle yig'ish (`scripts/release.sh`), macOS drayver
muammosi va C3 yo'riqnomasi: **[docs/FLASHING.md](docs/FLASHING.md)**.

> **Eski 1.0.0 qurilma:** vault endi doim `kvault` bo'limida turadi va `partitions.csv` o'zgargan. 1.0.0 dan o'tishda
> vault ko'chirilmaydi, to'liq flash (`partitions.bin` bilan) kerak. Avval zaxira (EXPORT) oling.

> **1.4.0 dan oldin saqlangan 2FA kalitlari:** eski firmware'dagi xato tufayli qo'lda (yozuv qo'shish yoki tahrirlashda)
> saqlangan 2FA kaliti buzilgan bo'lishi mumkin. Yangilagandan so'ng bunday yozuvlarning kodlarini tekshiring; noto'g'ri
> bo'lsa, kalitni qayta kiriting. Yangilanishning o'zi saqlangan yozuvni tuzatmaydi.

> **Downgrade (1.4.0 dan pastga):** Eski firmware'ga qaytishdan oldin barcha yozuvlarda tasdiqni qayta yoqing, aks holda
> ro'yxat, zaxira, master parolni almashtirish va audit buziladi. Tasdig'i o'chirilgan bitta yozuv ham yetarli: eski
> firmware uni o'qiy olmaydi (ro'yxatda ko'rinmaydi, o'chirib bo'lmaydi). Zaxiradan tiklashda eski firmware tasdig'i
> o'chirilgan har bir yozuvni rad etadi (`INVALID_STATE`); extension tiklashni birinchi shunday yozuvda to'xtatadi, ya'ni
> undan keyingi yozuvlar ham tiklanmaydi.

## Apparat va ulanish

Konfiguratsiya: **ESP32 DevKit + OLED (SSD1306, I²C, 128×64, 0.96")**. Tasdiq uchun onboard BOOT tugmasi va LED yetarli; tashqi tugma, LED va buzzer ixtiyoriy.

| Funksiya | Klassik ESP32 | ESP32-C3 Super Mini | Izoh |
|---|---|---|---|
| Tashqi tugma (ixtiyoriy) | GPIO27 | GPIO3 | Pin va GND orasiga. `INPUT_PULLUP`, bosilganda LOW |
| Onboard tugma | GPIO0 (BOOT) | GPIO9 (BOOT) | Doim ishlaydi, tashqi tugma bilan parallel |
| Tashqi LED (ixtiyoriy) | GPIO26 | GPIO10 | Pin → 330 Ω → LED → GND (aktiv HIGH) |
| Onboard LED | GPIO2 | GPIO8 (aktiv LOW) | Doim ishlaydi. Tasdiq kutilganda ikkala LED miltillaydi, tugmasiz autofill'da bir marta yonadi |
| Buzzer (ixtiyoriy) | GPIO25 | GPIO6 | Yoqilganda qisqa ohang, tasdiq kutilganda har soniyada ikki marta chiyillash, rad etilganda pastga tushuvchi ohang, tugmasiz autofill'da bitta qisqa chiyillash. PWM |
| OLED SDA | GPIO21 | GPIO4 | I²C data |
| OLED SCL | GPIO22 | GPIO5 | I²C clock |
| OLED VCC / GND | 3V3 / GND | 3V3 / GND | 3.3 V (5 V emas) |
| UART0 TX / RX | GPIO1 / GPIO3 | — | USB-UART ko'prigiga; boshqa narsa ulamang |

Tugma boshqaruvi: **qisqa** bosish = qabul, **uzoq** (≥ 0.8 s) = rad. Birinchi 0.5 soniyadagi bosishlar e'tiborsiz
(guard). OLED I²C manzili odatda `0x3C` (ba'zi modullarda `0x3D`). Pull-up yo'q modullarda SDA/SCL ga 4.7 kΩ ni 3V3'ga
qo'shing. SH1106 modul bo'lsa `platformio.ini` ga `-DKALIT_OLED_SH1106` qo'shing. Pinlar: `include/pins.h`.

### Tugma bilan zavod holatiga qaytarish

> **Diqqat:** barcha yozuvlar, 2FA kalitlari, eslatmalar, ulangan kompyuterlar va qurilma kaliti butunlay o'chadi.
> Qaytarib bo'lmaydi. Kerak bo'lsa avval zaxira nusxa oling.

Kompyutersiz ham, qulflangan yoki ochiq holatda ishlaydi:

1. Tugmani bir marta **qisqa** bosing.
2. 1 soniya ichida yana bosib, **5 soniya ushlab turing**. OLED'da `FACTORY RESET` chiqadi.
3. Tugmani **qo'yib yuboring**.
4. Qabul qilish: tugmani yana bosib **3 soniya ushlang** (LED uzluksiz yonadi). Rad etish: qisqa bosing (3 soniyadan
   oldin qo'yib yuborish ham rad). 10 soniya ichida javob bo'lmasa hech narsa o'chmaydi.

Qabul qilinsa `Tozalanmoqda...`, keyin `Tozalandi` chiqadi: vault bo'limi flash'dan jismonan o'chiriladi va yangi
qurilma kaliti yaratiladi. Extension'da "Qurilma kaliti o'zgargan" chiqsa, "Qurilmani unutish" ni bosib qayta ulang.
Tasdiq ekrani ochiq paytda (boshqa amal kutilayotganda) bu harakat ishlamaydi; kutilayotgan kod tanlash (pairing)
bekor qilinadi.

### Klassik ESP32 DevKit sxemasi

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
 │                            │          ┌─────────┐
 │                     GPIO27 ●──────────┤  TUGMA  ├───────┐
 │                            │          └─────────┘       │
 │                        GND ●────────────────────────────┤
 │                            │       ┌───────┐   ┌─────┐  │
 │                     GPIO26 ●───────┤ 330 Ω ├───┤ LED ├──┤
 │                            │       └───────┘   └─────┘  │
 │                            │          ┌─────────┐       │
 │                     GPIO25 ●──────────┤ BUZZER  ├───────┘
 │                            │          └─────────┘
 └────────────────────────────┘
```

Sim ro'yxati:

```
 OLED GND ──► ESP32 GND            Tugma uchi 1 ──► ESP32 GPIO27
 OLED VCC ──► ESP32 3V3            Tugma uchi 2 ──► ESP32 GND
 OLED SCL ──► ESP32 GPIO22         LED anod (+) ──► 330 Ω ──► ESP32 GPIO26
 OLED SDA ──► ESP32 GPIO21         LED katod (-) ─► ESP32 GND
                                   Buzzer (+) / S ──► ESP32 GPIO25
                                   Buzzer (-) ──────► ESP32 GND
```

**Buzzer:** piezo (passiv) buzzer to'g'ridan-to'g'ri ulanadi. Magnitli buzzer GPIO'dan ko'p tok oladi: tranzistor orqali
ulang. 3 pinli modulda signal pini GPIO'ga, VCC 3V3'ga; "low level trigger" modul mos emas (kutish holatida chalib turadi).

Ba'zi OLED modullarida pin tartibi `VCC GND SCL SDA`, boshqalarida `GND VCC SCL SDA`: modul ustidagi belgiga qarang,
sxemadagi tartibga emas.

**Strapping pinlar (muhim):**

- **GPIO0:** reset paytida LOW bo'lsa ESP32 *yuklash (download) rejimiga* tushadi. Yoqilayotganda yoki reset bo'layotganda
  tugmani bosib turmang, aks holda firmware ishga tushmaydi (`waiting for download`).
- **GPIO2:** boot paytida LOW yoki ulanmagan bo'lishi kerak (onboard LED shunday).
- **GPIO1 / GPIO3** (UART0) kadrlar va log kanali; boshqa maqsadga ishlatilmaydi.
- GPIO21/22 strapping pin emas, shuning uchun OLED boot'ga xalaqit bermaydi.

### OLED ekran

Minimal va jiddiy UI (U8g2, 400 kHz I²C):

- **Boot:** KALIT yozuvi, yupqa progress chizig'i va bosqich nomi.
- **Kutish:** "KALIT / Tayyor". Burn-in himoyasi: har 30 s da yozuv bir necha pixelga siljiydi, 60 s dan keyin ekran xira bo'ladi.
- **Tasdiq:** sarlavhada amal nomi va qolgan soniyalar, pastda vaqt chizig'i. Sayt nomi ASCII'ga tozalanadi, domen oxiri doim ko'rinadi.
- **Juftlash:** avval "KODNI TANLANG", 2 xonali kod katta raqamlarda, 30 s taymer (tugma bu bosqichda o'qilmaydi);
  to'g'ri tanlovdan keyin "YANGI KOMPYUTER", shu kod va 10 s ichida tugma tasdig'i.
- **Tasdiqni o'chirish:** "TASDIQSIZ QILISH", sayt va yozuvdagi login.
- **Tugmasiz autofill:** "AVTO TO'LDIRISH", sayt va login, taxminan 3 s.
- **Natija:** ikonka (galochka, X, soat) va matn.

Haqiqiy ekranda hali sinalmagan: shrift o'lchamlari kod bo'yicha hisoblangan.

## Xavfsizlik

| Himoya | Tavsif |
|---|---|
| Vault shifrlash | Master parol → PBKDF2-HMAC-SHA256 (`KALIT_KDF_ITER`, standart 100 000) → ChaChaPoly. |
| Urinishlar cheklovi | 10 noto'g'ri master paroldan keyin zavod holati. |
| Tugma tasdig'i | Fill, save, delete, update, TOTP, yangi host va boshqa sezgir amallar. Istisno: foydalanuvchi tasdig'ini o'chirgan veb yozuvlarda autofill ([Tugmasiz autofill](#tugmasiz-autofill)) va import sessiyasidagi qo'shishlar. |
| Auto-lock | `KALIT_AUTOLOCK_MS` (standart 300 000 = 5 daqiqa, 0 = o'chiq). Har qanday so'rov taymerni nolga qaytaradi. |
| Host pin | 4 tagacha host, yangisi faqat tugma bilan; 5-chisi tasdiqlansa eng eskisi chiqariladi. `REVOKE_HOST` bilan bekor qilinadi. |
| Himoyalangan saqlash | `esp32secure`: shifrlangan NVS (`kvault`, kalitlar `nvs_keys`); flash encryption yoqilmagan bo'lsa fail-closed. **Opt-in, sinalmagan.** |

### Juftlash

Yangi kompyuter ikki bosqichda ulanadi:

1. **Kod tanlovi.** `PAIR_HOST` dan keyin qurilma OLED'da 2 xonali kod ko'rsatadi, extension uchta variant (1 haqiqiy +
   2 tasodifiy) va "Hech biri mos emas" tugmasini chiqaradi, tanlov `PAIR_VERIFY {match}` bilan keladi. Bu bosqichda
   tugma o'qilmaydi. `match=false` bo'lsa `USER_REJECTED`; 30 s ichida tanlov bo'lmasa `TIMEOUT`.
2. **Tugma.** `match=true` hostni hali pin qilmaydi: OLED'da `YANGI KOMPYUTER` va kod chiqadi (`CONFIRM_PENDING`,
   10 s). Faqat **qisqa** bosish hostni saqlaydi; uzun bosish `USER_REJECTED`, vaqt tugashi `TIMEOUT` beradi va hech
   narsa saqlanmaydi. Joy to'la bo'lsa eng eski host faqat shu tasdiqdan keyin chiqariladi.

Jismoniy bosishsiz yangi host ulanmaydi.

**Ma'lum cheklovlar (egasining ongli qarori):**

- Kod atigi 2 xonali (~6.6 bit, 100 variant): MITM'dan himoya foydalanuvchining OLED bilan solishtirishiga tayanadi
  (1/100 ehtimol bilan MITM kodi tasodifan mos kelishi mumkin).
- Tanlov natijasini host xabar qiladi va qurilma uni tekshira olmaydi: faol MITM yoki buzilgan dastur tugma bosqichigacha
  o'zi yetib bora oladi. Siz boshlamagan ulash so'rovini yoki kodi mos kelmagan so'rovni **tasdiqlamang**: ekranni
  o'qimay bosilgan tugma begona hostni ulaydi.
- Ulanish vault'ni qulflamaydi: vault ochiq bo'lsa, ishonchli host uni master parol so'ramasdan ishlatadi.
- Begona ulanishdan shubhalansangiz, `LIST_HOSTS` / `REVOKE_HOST` bilan olib tashlang.
- Qurilma kodni diagnostika logiga `PAIR CODE ##` deb yozadi, lekin haqiqiy qurilmada port extension'da band bo'lgani
  uchun uni serial monitorda ko'rib bo'lmaydi: kodni faqat OLED'dan solishtiring.

### Tugmasiz autofill

Ko'p ishlatiladigan veb yozuvda autofill tasdig'ini o'chirish mumkin. Standart holat va barcha eski yozuvlar: tasdiq
**so'raladi**. Qarorni extension emas, qurilma qabul qiladi.

`GET_CREDENTIAL` parolni tugmasiz faqat hamma shart bajarilsa beradi: vault ochiq, host ishonchli, yozuv veb, domen mos,
yozuvda tasdiq o'chirilgan (`fillConfirm: false`), so'rovda `purpose: "fill"` bor va oldingi tugmasiz fill'dan kamida
3 s o'tgan. Bittasi bajarilmasa odatdagi tugma tasdig'i so'raladi.

- **Signal:** har tugmasiz berilgan parolda OLED'da `AVTO TO'LDIRISH`, sayt va login (taxminan 3 s), bitta qisqa
  chiyillash va LED bir marta yonadi (buzzer yoki ekran yo'q bo'lsa, borlari ishlaydi). Boshqa buyruqning tasdiq ekrani
  bu xabarni almashtirishi mumkin.
- **O'chirish** tugma bilan, alohida `TASDIQSIZ QILISH` ekranida (sayt va login). Mavjud yozuvda u boshqa o'zgarish bilan
  birga kelmaydi; maxfiy yozuvda va import sessiyasidagi `ADD_ENTRY` da mumkin emas (`INVALID_STATE`). Qayta yoqish
  oddiy yangilash tasdig'i bilan.
- **Tiklash** (`RESTORE_*`) zaxiradagi tasdig'i o'chirilgan yozuvlarni shu holatda yaratadi: ular uchun alohida
  `TASDIQSIZ QILISH` ekrani chiqmaydi, yagona tasdiq — `RESTORE_BEGIN` tugmasi. Mavjud takror yozuv o'zgarmaydi.
- **Umumiy hosting** (`github.io` kabi Public Suffix List private suffiksi) yozuvida tasdiqni o'chirishni faqat
  extension rad etadi; qurilma suffiks ro'yxatini bilmaydi va bunday so'rovni boshqa yozuvdek `TASDIQSIZ QILISH`
  ekranida qabul qiladi.
- Sozlama faqat autofill'ga ta'sir qiladi: 2FA kodi, eslatma, maxfiy yozuv, saqlash, yangilash va o'chirish avvalgidek
  tugma so'raydi (import sessiyasidagi qo'shishlardan tashqari).

**Xavf.** Ishonchli host kalitini o'g'irlagan yoki ishlab turgan ulanishni egallagan zararli dastur, vault ochiq turganda,
tasdig'i o'chirilgan barcha yozuvlar parolini tugmasiz (3 soniyada bittadan) olishi mumkin: u `purpose: "fill"` va
yozuvning o'z sayt manzilini yuboradi, so'rovlari esa auto-lock taymerini ham yangilab turadi. `purpose` va domen
tekshiruvi bundan himoya qilmaydi; signal faqat sezdiradi, to'xtatmaydi. Saqlangan domenning istalgan subdomeni ham
tugmasiz fill oladi (extension Public Suffix List bo'yicha ijarachi hostlarda tugma so'ratadi, lekin ro'yxatda
belgilanmaganlarini ajrata olmaydi). Saqlangan saytning o'z origin'idagi zararli sahifa extension'ning inline menyu
siljishi tekshiruvini aylanib o'tishi mumkin (menyuni o'zi iframe'ga joylab yoki siljishni tekshiruvdan yashirib). Bank,
asosiy pochta kabi muhim yozuvlarda tasdiqni yoqiq qoldiring. Tasdig'i yoqiq yozuvlar uchun parol avvalgidek faqat tugma
bilan beriladi.

Flash encryption va secure boot, tahdid modeli (A–D) va "Go/No-Go" ro'yxati: **[docs/SECURITY-HARDENING.md](docs/SECURITY-HARDENING.md)**.
Release imzolash (extension'dagi yangilash uchun Ed25519): **[docs/RELEASE-SIGNING.md](docs/RELEASE-SIGNING.md)**.

## Protokol imkoniyatlari

To'liq shartnomalar extension repo'sidagi `docs/protocol-v*.md` fayllarida. Qisqacha:

| Buyruq(lar) | Vazifasi | Tasdiq |
|---|---|---|
| `GET_CREDENTIAL {purpose?}` | Parol (autofill va ko'rsatish) | tugma; tasdig'i o'chirilgan yozuvda `purpose: "fill"` bilan [tugmasiz](#tugmasiz-autofill) |
| `REVEAL_SECRET`, `GET_NOTE`, `GET_TOTP` | Maxfiy yozuv, eslatma, 2FA kodi (HMAC-SHA1, 30 s, 6 raqam) | har safar tugma |
| `ADD_ENTRY`, `UPDATE_ENTRY`, `DELETE_ENTRY` | Yozuv qo'shish, o'zgartirish (sayt o'zgarmas), o'chirish; `fillConfirm` sozlamasi | tugma (`ADD` import sessiyasida tugmasiz); tasdiqni o'chirish `unconfirm` ekranida |
| `CHANGE_MASTER` | Master parolni almashtirish; barcha yozuvlar qayta shifrlanadi (staging + commit flag: tok o'chsa ham vault butun) | tugma |
| `IMPORT_BEGIN` / `IMPORT_END` | Ommaviy import (1..256 yozuv) | bitta tugma, qolganlari tugmasiz |
| `EXPORT_*` / `RESTORE_*` | Shifrlangan zaxira (PBKDF2 200 000 + ChaCha20-Poly1305) va tiklash | bitta tugma |
| `LIST {cursor?}` | Sahifalangan ro'yxat (bir javobda ≤ 16 yozuv) | yo'q |
| `LIST_HOSTS`, `REVOKE_HOST` | Pin qilingan hostlar; bekor qilish | ro'yxat tugmasiz, bekor qilish tugma bilan |
| `PAIR_HOST`, `PAIR_VERIFY` | [Juftlash](#juftlash) | kod tanlovi, keyin tugma |

Boshqa tafsilotlar:

- **Sessiyalar:** import, eksport va restore bir vaqtda ochilmaydi; har biri 120 s dan, `LOCK`, uzilish yoki zavod holati
  bilan tugaydi. Eksport davomida yozuvlarni o'zgartiruvchi buyruqlar `BUSY` qaytaradi.
- **Zaxira shifrlash:** ochiq parol qurilmadan chiqmaydi; host faqat shifrlangan bloblarni uzatadi, `index` va `count`
  AAD'da (almashtirish, takrorlash, tushirib qoldirish aniqlanadi). Noto'g'ri passphrase `BAD_PASSWORD` beradi va master
  urinish hisoblagichiga tegmaydi.
- **Zaxirada tasdiq sozlamasi:** tasdig'i o'chirilgan yozuvda ixtiyoriy `"c": 0` bor (boshqalarida kalit yo'q, eski
  zaxiralar o'zgarishsiz tiklanadi). Tiklash sozlamani saqlaydi, faqat yangi yozuv qo'shadi (takror yozuv o'zgarmaydi) va
  `RESTORE_BEGIN` tugmasi bilan tasdiqlanadi.
- **TOTP:** seed vault yozuvi ichida shifrlanadi va qurilmadan chiqmaydi (`LIST` da faqat `hasTotp`). RTC yo'q: vaqtni
  host beradi; qurilma uni tasdiq ekranida ko'rsatadi (`HH:MMZ`), orqaga ketishni va 2023 dan oldingi vaqtni rad etadi.
- **updatedAt:** `ADD_ENTRY` / `UPDATE_ENTRY` / `RESTORE_ENTRY` ixtiyoriy `now` (unix soniya) qabul qiladi.
- **Sig'im:** 256 yozuv; `site`, `username` ≤ 256, `title` ≤ 64, parol ≤ 512 bayt.

## Testlar

Apparatsiz ishlaydi:

```bash
pio test -e native         # OpenSSL kriptosi bilan
pio test -e native_mono    # ESP32'da ishlatiladigan Monocypher kriptosi bilan (xuddi shu testlar)
pio run -e native_app      # interop binari: .pio/build/native_app/program
```

Extension repo'sidagi `pnpm test` shu binarni (`../kalit-firmware` yoki `$KALIT_FIRMWARE_DIR`) topsa, haqiqiy
TS ↔ C++ interop testini ishga tushiradi; topmasa o'tkazib yuboradi. Noise qatlami rasmiy `cacophony` test vektori va
TS tomonidan yaratilgan transkript bilan bayt-ma'noda tekshiriladi.

OpenSSL yo'li: `OPENSSL_DIR` env, aks holda Homebrew `openssl@3`, aks holda `/usr` (`scripts/native_openssl.py`).

## Loyiha tuzilmasi

```
lib/kalit_core/     apparatdan mustaqil mantiq: cobs, noise_xx, crypto*, cbor, domain, vault, confirm, device
lib/kalit_hal/      interfeyslar (Link, Rng, Store, Button, Clock, Led, Log)
lib/kalit_esp32/    ESP32 HAL (UART, NVS, tugma, LED, buzzer, RNG, OLED)
lib/kalit_native/   native HAL (stdio, fayl Store): interop va testlar uchun
lib/monocypher/     Monocypher 4.0.2 (BSD-2/CC0): X25519, ChaCha20, Poly1305
src/main.cpp        ESP32 kirish nuqtasi · src/main_native.cpp: native binar
src/bench_main.cpp  tezlik benchmark'i (`esp32bench` env)
include/pins.h      plata pinlari (klassik ESP32 / C3)
test/               Unity testlari: cobs, noise, codec, vault, device, textfit, pbkdf2
scripts/            release.sh, imzolash (sign-release, gen-signing-key), secure/
hardware/           production PCB dizayni
```

## Kripto tanlovlari

- ESP32'ning tayyor (prebuilt) Arduino mbedtls'ida ChaCha20/Poly1305 o'chirilgan, shuning uchun X25519 va ChaChaPoly
  **Monocypher** orqali (RFC 8439 AEAD'ni o'zimiz yig'amiz); SHA-256 va HMAC esa mbedtls (apparat tezlatilgan).
- PBKDF2 `lib/kalit_core/pbkdf2_esp32.cpp` da: ipad/opad midstate'lari bir marta hisoblanadi, har iteratsiya aynan 2
  SHA-256 bloki; natija standart PBKDF2 bilan bit-ma'noda bir xil.
- Tasodifiylik: `esp_fill_random`; `bootloader_random_enable()` SAR ADC shovqinini yoqadi (Wi-Fi/BT o'chiq bo'lsa ham
  haqiqiy tasodifiylik uchun).

## Tezlik

Master parolni ochish (`UNLOCK`) — **bitta** PBKDF2-HMAC-SHA256, `KALIT_KDF_ITER` (100 000) iteratsiya = 200 000 SHA-256
bloki; qurilmadagi vaqtning deyarli hammasi shunga ketadi. `CHANGE_MASTER` ikkita KDF (eski parolni tekshirish va yangisi).

Klassik ESP32 DevKit'da o'lchangan (PBKDF2, 100 000 iteratsiya): mbedtls **10.4 s**, dasturiy midstate **3.4 s**,
apparat SHA **3.4 s**. Standart yo'l dasturiy midstate; birinchi chaqiruvda 3 iteratsiyali o'z-tekshiruv mbedtls bilan
solishtiriladi va mos kelmasa avtomatik mbedtls'ga qaytadi.

PBKDF2 yo'lini tanlash (`build_flags`): standart = dasturiy midstate; `-DKALIT_PBKDF2_HW` = ESP32 HW SHA;
`-DKALIT_PBKDF2_MBEDTLS` = umumiy mbedtls. O'lchash:

```bash
pio run -e esp32bench -t upload && pio device monitor -b 115200     # C3 uchun: esp32c3bench
```

Iteratsiyalar soni vaqt va xavfsizlikka (oflayn brute-force narxiga) chiziqli ta'sir qiladi. Kamaytirish tezlashtiradi,
lekin qurilma o'g'irlansa parolni topishni arzonlashtiradi. Hozirgi 100 000 ni faqat o'lchovdan keyin va ongli ravishda o'zgartiring.

## Cheklovlar

- **To'liq sinalmagan:** UART, NVS, tugma, PBKDF2 vaqti va `bootloader_random_enable` birinchi to'liq flash'dan keyin
  apparatda tekshirilishi kerak. OLED va C3 ham sinalmagan.
- Standart `esp32dev` build'da flash encryption, secure boot va NVS shifrlash yo'q; yon kanal (side-channel) himoyasi ham
  yo'q. `esp32secure` himoyalangan saqlashni ixtiyoriy beradi (apparatda sinalmagan, flash encryption eFuse'larini qo'lda
  kuydirish kerak). Hozircha kechiktirilgan.
- Pairing kodi (SAS) 2 xonali va tanlov natijasi qurilmada tekshirilmaydi: oxirgi himoya foydalanuvchining ekranni o'qib
  bosishi ([Juftlash](#juftlash)).
- Tasdig'i o'chirilgan yozuvlar parolini egallangan yoki o'g'irlangan ishonchli host tugmasiz olishi mumkin
  ([Tugmasiz autofill](#tugmasiz-autofill)).
- Vault qurilmaning o'zida ishlaydi: RTC yo'q, shuning uchun vaqtni host beradi.

## Hujjatlar

[FLASHING](docs/FLASHING.md) · [SECURITY-HARDENING](docs/SECURITY-HARDENING.md) · [RELEASE-SIGNING](docs/RELEASE-SIGNING.md) ·
[Hardware (PCB)](hardware/README.md) · [kalit-extension](https://github.com/Kalit-Dev/kalit-extension)
