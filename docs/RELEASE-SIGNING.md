# Release imzosi (extension ichidan firmware yangilash uchun)

Extension firmware'ni GitHub release'dan yuklab, brauzerdan flash qiladi (Web Serial + esptool-js). Flash'dan oldin:

1. `SHA256SUMS.sig` — `SHA256SUMS` faylining **Ed25519** imzosi — extension ichiga qadalgan ochiq kalit bilan tekshiriladi.
2. Har bir yuklangan fayl `SHA256SUMS` dagi SHA-256 bilan solishtiriladi.
3. `*-flash.json` (chip, versiya, offsetlar) ham `SHA256SUMS` ichida, ya'ni imzolangan.

Birortasi mos kelmasa, qurilmaga hech narsa yozilmaydi.

## Release assets (bitta tag ostida)

`release/assets/` (`scripts/release.sh` yig'adi, CI imzolaydi va yuklaydi):
`<env>-bootloader.bin`, `<env>-partitions.bin`, `<env>-boot_app0.bin`, `<env>-firmware.bin`, `<env>-flash.json`,
`SHA256SUMS`, `SHA256SUMS.sig`. Fayl nomlari versiyasiz (extension `releases/latest/download/...` dan oladi), versiya `flash.json` ichida.

## Bir martalik sozlash

```bash
node scripts/gen-signing-key.mjs ~/kalit-release-key.pem   # oflayn; private key'ni zaxiralang
```

- Private key (PEM) -> GitHub repo secret `KALIT_RELEASE_SIGNING_KEY`. Repoga **hech qachon** qo'shmang.
- Chiqqan 64 belgili hex ochiq kalit -> `kalit-extension/src/shared/api/firmware/signing-key.ts` (`RELEASE_PUBLIC_KEY_HEX`),
  keyin extension'ni qayta chiqaring. Kalit qo'yilmaguncha extension yangilashni rad etadi (fail-closed).

## Qo'lda imzolash (CI'siz)

```bash
scripts/release.sh --env all
node scripts/sign-release.mjs release/assets --key ~/kalit-release-key.pem
```

## Cheklovlar

- Private key sizib chiqsa, hujumchi har qanday firmware'ni "rasmiy" qilib imzolay oladi. Kalitni almashtirish = yangi extension
  versiyasi (eski extension'lar eski kalitga ishonadi).
- Extension eski versiyaga qaytarishni (downgrade) rad etadi, lekin bu faqat extension tomonida; qurilma o'zi versiyani tekshirmaydi.
- Flash encryption / secure boot yoqilgan qurilmada oddiy (shifrlanmagan) yozuv ishlamaydi: bu yo'l faqat hozirgi dev-grade qurilmalar uchun.
