# BrowserBest Chromium ("bbchromium") - patchlangan Chromium 159

Bu papka Chromium'ning o'z (patchlangan) nusxasini qurish uchun hamma narsani o'z ichiga oladi.
**Hali kompilyatsiya qilinmagan**: bu kompyuterda (34 GB disk, 7.6 GB RAM) Chromium qurib bo'lmaydi.

## Nima bor

| Papka / fayl | Vazifasi |
|---|---|
| `ENGINE.md` | Shartnoma: bitta `--bb-profile=<base64url(JSON)>` kaliti, JSON sxemasi, qatlamlar, qoidalar |
| `patches/` | 13 ta patch (`series` tartibida), Chromium `159.0.8154.59` ustida `git apply` bilan tekshirilgan |
| `files/` | Yangi C++ fayllar (profil parseri, canvas/rect/audio shovqini, WebGL identifikatori) |
| `scripts/` | `sync.ps1` (manba), `apply-patches.ps1`, `build.ps1`, `package.ps1`, `args.gn`, CI bosqichlari |
| `.github/workflows/` | GitHub Actions orqali bosqichma-bosqich qurish (zaxira yo'l) |
| `docs/BUILD.md` | Talablar, narxlar, tavsiya (1-bo'limni o'qing) |
| `docs/REBASE.md` | Har 2 haftada yangi Chromium'ga ko'chirish tartibi |
| `docs/patch-review.md` | Mustaqil tekshiruv: nimalar tekshirildi, birinchi build'da nima buzilishi mumkin (xato -> qayerga qarash jadvali) |
| `docs/review2-infra.md` | 2-tekshiruv (qurish infratuzilmasi): args.gn, PowerShell skriptlar, gclient oqimi, workflow'lar, package.ps1 ro'yxati - nima topildi/tuzatildi/tekshirilmadi; 5-bo'lim: mustaqil qayta tekshiruv (CRLF patch'lar, workflow chiqish kodi, plugin xatolari haqidagi tuzatish) |
| `docs/patch-*.md` | Har bir patch guruhining dizayni va cheklovlari |
| `docs/gpu-table.json`, `docs/fonts-windows.json` | Haqiqiy GPU (ANGLE/D3D11) va Windows shrift jadvallari (Rust ilovasiga kompilyatsiya qilingan) |
| `chromium/` | Faqat o'qish uchun: Chromium 159.0.8154.59 manbasining kerakli qismi (sparse) |

## Patchlar nima qiladi (hammasi mahalliy C++, JavaScript inyeksiyasiz)

01-02 profil parseri va kalitni renderer/GPU jarayonlariga uzatish; 03 User-Agent, `sec-ch-ua*`, `Accept-Language`;
04 `navigator.*` (oynada ham, worker'da ham); 10-11 canvas va element o'lchamlari shovqini (faqat o'qishda);
20-22 WebGL/WebGPU/audio; 30 ekran; 31 vaqt mintaqasi (ICU + V8); 32 shriftlar ro'yxati; 33 media qurilmalar + batareya.
Kalit berilmasa dvigatel oddiy Chromium kabi ishlaydi.

## Tekshirilgan / tekshirilmagan

* TEKSHIRILGAN: 13/13 patch toza `git apply` bilan qo'llanadi (mustaqil ikki marta), BB-BEGIN/BB-END juftlari teng, har bir
  include/belgi/BUILD.gn qatori Chromium manbasida grep bilan topilgan, Rust generatori C++ parser qoidalariga mos (testlar).
* TEKSHIRILGAN (2-tekshiruv, haqiqatan ishga tushirilgan): `apply-patches.ps1` (PowerShell 5.1 va 7, 13/13 patch + qayta ishga tushirish `[already ]`),
  `build.ps1` / `package.ps1` soxta gn/autoninja va sun'iy `out` bilan (chiqish kodlari 0 / 7 / 124), barcha skriptlar ikkala PowerShell'da parse qilinadi.
  Daraxtda o'qilgan: args.gn nomlari va kombinatsiya, `package.ps1` ro'yxati `chrome.release` bilan moslangan, "Google API keys missing" paneli mantiqi.
* TEKSHIRILMAGAN: **kompilyatsiya** (clang xatolari bo'lishi kutiladi: `docs/patch-review.md` 3-4 bo'limlari), ishga tushish,
  vaqt mintaqasi patchi V8 keshi bilan (birinchi sinov: yangi profilda `Intl.DateTimeFormat().resolvedOptions().timeZone`),
  `sync.ps1` / `install-winsdk.ps1` / GitHub workflow'lar (hech kim ishga tushirmagan; binar fayl yuklaydi), `package.ps1` ro'yxatidagi har bir fayl haqiqatan chiqadimi.
* DIQQAT: `windows-2025-vs2026` runner yorlig'i 2026-12-01 dan eskirish (deprecation) jarayonida (runner-images #15373); ishonchli yo'l - ijaraga olingan VM (`docs/BUILD.md` 7.1).
* ISBOTLANMAGAN: identifikator YouTube ko'rishlari sonini o'zgartiradi. Bu faqat profillarni bir-biridan ajratadi.

## Qurish (qisqa)

1. Windows Server VM ijaraga oling (32 vCPU, 64 GB RAM, 300 GB SSD), `docs/BUILD.md` 0 va 6-bo'limlar.
2. `scripts\sync.ps1` -> `scripts\apply-patches.ps1` -> `scripts\build.ps1` -> `scripts\package.ps1`.
3. Zip'ni oching: `C:\BrowserBest\engine\bbchromium\` (yoki BrowserBest Sozlamalarida yo'lni ko'rsating).
4. Profil muharririda: Identifikatsiya -> Brauzer yadrosi -> "BrowserBest Chromium".
