#!/usr/bin/env python3
"""EFF large wordlist (CC BY 3.0 US, https://www.eff.org/dice) -> firmware va extension manbalari.

Ishlatish (kalit/ ildizidan):  python3 kalit-firmware/scripts/gen_wordlist.py
Chiqish:
  kalit-firmware/lib/kalit_core/wordlist.cpp   (7776 x 10 bayt, NUL bilan to'ldirilgan, tartiblangan)
  kalit-extension/src/shared/api/device/wordlist.ts (mock-transport uchun)
"""
import pathlib

root = pathlib.Path(__file__).resolve().parents[2]
src = root / "kalit-firmware/scripts/data/eff_large_wordlist.txt"
words = [line.split("\t")[1] for line in src.read_text().splitlines() if line.strip()]
assert len(words) == 7776 and words == sorted(words) and all(w.isascii() and 3 <= len(w) <= 9 for w in words)

cpp = ['// GENERATSIYA QILINGAN: scripts/gen_wordlist.py. Qo\'lda tahrirlamang.',
       '// EFF Large Wordlist for Passphrases, (c) Electronic Frontier Foundation, CC BY 3.0 US: https://www.eff.org/dice',
       '#include "wordlist.h"', '', 'namespace kalit {', '',
       'const char kWordlist[kWordCount][kWordMax] = {']
for i in range(0, len(words), 6):
    cpp.append("  " + " ".join('{"%s"},' % w for w in words[i:i + 6]))
cpp += ['};', '', '}  // namespace kalit', '']
(root / "kalit-firmware/lib/kalit_core/wordlist.cpp").write_text("\n".join(cpp))

ts = ['// GENERATSIYA QILINGAN: kalit-firmware/scripts/gen_wordlist.py. Qo\'lda tahrirlamang.',
      '// EFF Large Wordlist for Passphrases, (c) Electronic Frontier Foundation, CC BY 3.0 US: https://www.eff.org/dice',
      '/** Faqat mock-transport (testlar) uchun; haqiqiy qurilma shu ro\'yxatni firmware\'da saqlaydi. */',
      'export const WORDLIST: readonly string[] = (',
      '  "' + " ".join(words) + '"',
      ').split(" ");', '']
(root / "kalit-extension/src/shared/api/device/wordlist.ts").write_text("\n".join(ts))
print(len(words), "words")
