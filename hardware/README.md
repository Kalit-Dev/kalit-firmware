# Kalit v1 — apparat (PCB)

**Holat: v0 dizayn paketi. Ishlab chiqarishga tayyor EMAS.** Sxema datasheet'lar bilan tekshirilgan va DRC xatosiz
build bo'ladi, lekin trassalash avtomatik (autorouter) va bir nechta narsa qo'lda tekshirilishi shart (pastdagi
"Zakazdan oldin majburiy" bo'limi). Birinchi buyurtma: 5 dona prototip, ishlab chiqarish emas.

ESP32-S3-MINI-1-N8 · USB-C (native USB) · LiPo + zaryad (MCP73831) · 0.96" SSD1306 OLED (FPC, I²C) · BOOT/tasdiq va RESET tugmalari.
Plata 34 × 54 mm, 4 qatlam (JLCPCB 4-layer), antenna yuqori chetda.

Kod sifatida yozilgan (tscircuit): `index.circuit.tsx`, komponent footprint'lari `imports/` (JLCPCB/EasyEDA'dan import).

```bash
cd hardware
npm install
npm run build     # DRC + autoroute
npm run export    # out/ ga: PNG, sxema SVG, Gerber, netlist, KiCad loyihasi (zip)
npx tsci dev      # brauzerda ko'rish/tahrirlash
```

`out/` ichida: `kalit-v1.pcb.png`, `kalit-v1.schematic.svg`, `kalit-v1.gerbers.zip`, `kalit-v1.netlist.txt`.
`npm run export` KiCad loyihasini ham (`kalit-v1.kicad.zip`, ~25 MB, git'ga qo'shilmaydi) yaratadi: layout'ni KiCad'da tuzatish uchun shuni oching.
`BOM.csv` — komponentlar ro'yxati (LCSC kodlari tscircuit tanlagani, JLCPCB'da qayta tekshiring).

## Blok sxema

```
 USB-C ──ESD (USBLC6)──────────────► ESP32-S3 (IO19 D-, IO20 D+)   [native USB CDC / flash]
   │ VBUS 5V
   ├──► MCP73831 ──► VBAT ◄── LiPo (JST-PH)           zaryad 200 mA (PROG 5k)
   ├──► SS14 ──────► VSYS                              USB bor: tizim VBUS'dan
   └──► (Q1 gate)    VBAT ──AO3401A──► VSYS            USB yo'q: tizim batareyadan
                       VSYS ──► AP2112K-3.3 ──► 3V3 ──► ESP32, OLED
```

## Pin xaritasi (ESP32-S3-MINI-1, datasheet v1.7 Table 3-1 bilan tekshirilgan)

| Funksiya | GPIO (modul pin) | Izoh |
|---|---|---|
| USB D− / D+ | IO19 (23) / IO20 (24) | to'g'ridan-to'g'ri, ESD orqali; seriya rezistorsiz |
| Tasdiq/BOOT tugmasi | IO0 (4) | aktiv LOW, tashqi 10k pull-up. Reset paytida bosilsa download rejimi |
| RESET tugmasi | EN (45) | 10k + 1 µF RC kechikish (datasheet §9 tavsiyasi) |
| OLED SDA / SCL | IO8 (12) / IO9 (13) | Arduino-ESP32 S3 default `Wire`; 4.7k pull-up'lar |
| OLED RES# | IO10 (14) | 10k pull-up |
| Status LED | IO2 (6) | yashil, 1k |
| Batareya kuchlanishi | IO1 (5, ADC1_CH0) | 100k/100k bo'luvchi (≈21 µA doimiy sarf), `Vbat = 2 × ADC` |
| UART0 debug | TXD0 (39) / RXD0 (40) | test pad'lar TP1/TP2 |

Strapping pinlar: IO0 (tugma, pull-up), IO3 (ulanmagan), IO45 va IO46 (ulanmagan, ichki pull-down): boot'ga xalaqit qilmaydi.
IO26 va IO33–IO37 ishlatilmaydi (flash/PSRAM bilan band bo'lishi mumkin).

## Zakazdan oldin majburiy

1. **OLED FPC pin tartibi tasdiqlanmagan.** `J3` ulanishi UG-2864HSWEG01 sinfidagi 30 pinli SSD1306 panel uchun
   xotiradan yozilgan. Internetdan aniq datasheet topa olmadim (UG-2864KSWEG01 SSD1309 ekan). **Panelni tanlab, uning
   datasheet'i bilan 30 pinni birma-bir solishtiring** (VBAT/VDD, BS0–BS2 = I²C, D1+D2 = SDA, D0 = SCL, D/C# = GND → 0x3C,
   IREF/VCOMH/VCC kondensatorlari, R40 = 390k). FPC ulagichning kontakt tomoni (top/bottom) va pin 1 yo'nalishi ham
   panel flex'iga mos bo'lishi kerak (tscircuit `J3`/`J2` uchun "insertion direction" ogohlantirishi beradi).
2. **Layout avtomatik.** `tsci build` autorouter ishlatadi (130 trassa, 79 via). Quyidagilarni KiCad'da qo'lda ko'ring:
   - USB D+/D− juftligi: qisqa, bir xil uzunlik, ~90 Ω differensial, uzilishsiz GND tekisligi ustida.
   - Quvvat trassalari kengligi (VBUS/VSYS/3V3 ≥ 0.3–0.5 mm), 3V3 va VSYS uchun yetarli mis.
   - Qatlam tartibi: top signal / inner1 GND / inner2 signal-quvvat / bottom (GND quyiladi). JLCPCB 4-layer stackup impedansini tekshiring.
   - **Antenna zonasi:** modulning yuqori qismi (antenna) ostida va yonida barcha qatlamlarda mis bo'lmasligi shart. Yon tomonlarga keepout qo'yilgan, lekin modul ostidagi zona (U1 courtyard) router tomonidan to'sib qo'yilmagan, qo'lda tekshiring/to'sing.
3. **Batareya:** himoya sxemasi (PCM) **kerak**; platada yo'q. Faqat ichida himoyasi bor LiPo ishlating. JST-PH polaritesi
   (`J2` pin1 = BAT+) batareya simiga mos bo'lishi shart: arzon batareyalarda teskari bo'ladi, sim o'rnini almashtiring.
   Zaryad toki 200 mA (R20 = 5k): batareya ≥ 400 mAh bo'lsin.
4. **Komponentlar:** LCSC kodlari avtomatik tanlangan. Footprint moslik (copper IoU) 0402 passivlar uchun ~0.72–0.77,
   LED D3 uchun ~0.54 (`C2297`). Aniq LED (0603) tanlang yoki JLCPCB ombor kodini qo'lda belgilang. Mavjudlik
   (availability) ogohlantirishlari oflayn tekshiruvdan, JLCPCB sahifasida stokni tekshiring. Tugma `TS-1187A`:
   diagonal pinlar (A–D) ishlatilgan, to'g'ri.
5. **Mexanika:** OLED paneli platada qayerda turishi (FPC bukilishi, oyna oldida) hali chizilmagan. Korpus bilan birga hal qilinadi.
6. **Firmware:** S3 uchun pin xaritasi va native USB CDC env hali yozilmagan (hozirgi `include/pins.h` klassik ESP32 uchun).
   Kerak: `kPinButton = 0`, `kPinLed = 2`, OLED `SDA = 8`, `SCL = 9`, `RES = 10`, batareya ADC = 1; `platformio.ini` da
   `[env:esp32s3]` (`-DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1`).
7. **Xavfsizlik:** prototipda flash encryption va secure boot yoqilmagan. Ular eFuse (qaytmas): faqat oxirgi bosqichda.

## Tavsiya: zakaz tartibi

5 dona v1 (JLCPCB, 4-layer, PCBA), birinchi flash'dan keyin: USB enumeratsiya, zaryad, 3V3, OLED, tugmalar.
Xatolar v2 ga. Hamma narsa yaxshi bo'lgandan keyingina flash encryption/secure boot.
