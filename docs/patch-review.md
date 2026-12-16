# patch-review: integration + compile-check-by-reading of the whole bbchromium series

Reviewer role "review". Tag 159.0.8154.59. NOBODY compiled anything. Every statement below is one of:
"applies cleanly" (git apply, executed), "symbol verified" (found in the tree at this tag, file cited), or UNVERIFIED.
The words "it compiles" are not used anywhere in this file.

## 1. Integration result (executed)

* `patches/series` = `series.core` + `series.canvas` + `series.gpu` + `series.system`, names unchanged, 13 lines:
  01-core-profile, 02-switch-forwarding, 03-ua-headers, 04-navigator, 10-canvas, 11-rects, 20-webgl, 21-webgpu,
  22-audio, 30-screen, 31-timezone, 32-fonts, 33-media.
* Fresh sparse worktree of the tag (core.autocrlf=false), `files/` copied over, all 13 patches applied with
  `git apply` (not just --check) in series order, one commit each: 13/13 OK. 48 files change (38 modified, 10 new).
* Each patch alone on a pristine worktree (+ `files/`): `git apply --check` 13/13 OK.
* No file is touched by two patches (checked on the `diff --git` headers), so the patches are order-independent for
  APPLYING. Dependencies for BUILDING: every patch that includes `bb_profile.h` needs `files/` (header) AND
  01-core-profile (it adds `bb/bb_profile.cc` / `bb_profile.h` to the BUILD.gn lists); 10-canvas, 11-rects, 20-webgl,
  22-audio each need their own `files/` pair + the BUILD.gn / build.gni line that is inside the same patch.
* Line endings: all patches and files are LF. Windows checkouts with `core.autocrlf=true` have CRLF working files and
  fail or warn; `scripts/sync.ps1` sets it to false and `apply-patches.ps1` warns.
* BB-BEGIN / BB-END balanced in all 48 files (executed count).
* `scripts/core-tests/run-hash-test.bat` was re-run after my edits: PASS, pinned Hash32 values unchanged.

## 2. What I checked (compile-check by reading) and found

Method: for each hunk and each new file, every include path, class, method, enum, macro, constant and signature was
looked up with `git show HEAD:<path>` / `git grep HEAD -- <dir>` in the tag. DEPS include rules were read for each
directory that receives `bb_profile.h` (chrome/browser, components/embedder_support, content/browser, blink/common,
renderer/core, renderer/modules, renderer/platform/fonts): all allow `third_party/blink/public/common`.

Symbols verified (file in tree at the tag):
* base: `Base64UrlDecode(string_view, Base64UrlDecodePolicy, std::string*)` + `IGNORE_PADDING` (base/base64url.h);
  `JSONReader::ReadDict(string_view,int,size_t)` (base/json/json_reader.h); `DictValue::{FindInt,FindDouble,FindString,
  FindDict,FindList,FindBool,size}`, `ListValue::{empty,size}`, `Value::GetIfDouble` (base/values.h);
  `CommandLine::InitializedForCurrentProcess`; `NoDestructor(T&&)`; `JoinString(span<const std::string>, string_view)`;
  `flat_set(container&&)` + `contains` (flat_tree.h); `UNSAFE_BUFFERS` (compiler_specific.h).
* net / chrome / components: `HttpUtil::GenerateAcceptLanguageHeader` (net/http/http_util.h:256);
  `GetFormFactorsClientHint` is declared in `components/embedder_support/user_agent_utils.h:43` (so using it before its
  definition in the .cc is legal); `GetUserAgentMetadata(bool = false)` header default kept; `UserAgentMetadata`
  fields (brand_version_list, brand_full_version_list, full_version, platform, platform_version, architecture, model,
  mobile, bitness, wow64, form_factors) and `UserAgentBrandVersion(const string&, const string&)`
  (public/common/user_agent/user_agent_metadata.h).
* Blink core: `String::FromUtf8(string_view)`, `AtomicString::FromUtf8(span<const uint8_t>/string_view)`,
  `AtomicString -> const String&` implicit conversion, `String::FoldCase`; `NotShared` has `explicit operator bool`,
  `operator->`; `DOMArrayBufferView::ByteSpanMaybeShared` (core/typed_arrays/dom_array_buffer_view.h:117);
  `ImageData::{GetSkColorType,IsBufferBaseDetached,RawByteSpan,width,height}`; `StaticBitmapImage::Create(sk_sp<SkData>,
  const SkImageInfo&, const gfx::HDRMetadata&, ImageOrientation)`, `GetHdrMetadata`, `Orientation`;
  `cc::PaintImage::{readPixels,GetSkImageInfo,IsPaintWorklet,explicit operator bool}` (via the blink alias header
  platform/graphics/paint/paint_image.h); `ImageEncoderUtils::GetColorInfoForEncoder(SkColorInfo, HDRMetadata)`;
  `DOMRect::{setX,setY,FromRectF}`, `DOMRectReadOnly::{x,y,width,height}`, `DOMRectList::{length,item,DOMRectList(Rects)}`;
  `AudioBuffer::{getChannelData(unsigned),numberOfChannels}`; `WebGLImageConversion::{PixelStoreParams,
  ComputeImageSizeInBytes}` (public, PLATFORM_EXPORT class); `WebGLRenderingContextBase::GetPackPixelStoreParams`;
  `DrawingBuffer::Size()`; `FontCache` statics `menu_/small_caption_/status_font_family_name_` (private, accessible from
  a static member; declared only under IS_WIN, used only under IS_WIN), `AdjustFamilyNameToAvoidUnsupportedFonts`
  (platform/fonts/alternate_font_family.h:44), `AlternateFontName::kLocalUniqueFace`, `FontPlatformData::Typeface`,
  `SkTypeface::createFamilyNameIterator/LocalizedString` (same usage as font_platform_data.cc:171), `base::as_byte_span(SkString)`
  (same usage), `FontEnumerationTable` is a protobuf (`family()` is std::string); `BatteryStatus()` default ctor
  (charging, level 1, discharging Infinity); mojom `MediaDeviceType::{kMediaAudioInput,kMediaVideoInput,kMediaAudioOutput}`.
* GL constants: every `GL_*` name in bb_webgl_identity.cc occurs in the existing webgl1/webgl2 `.cc` (0 missing, executed
  grep). Every pname in the tables really reaches the intended helper (`GetIntParameter` / `GetInt64Parameter` /
  `GetFloatParameter` / `GetWebGL{Int,Float}ArrayParameter`): read in the case labels of getParameter().
* GN args (scripts/args.gn): all 19 names exist as `declare_args()` members (multi-line definitions such as `use_thin_lto`,
  `dcheck_always_on` checked by hand); `v8_symbol_level`/`ffmpeg_branding` live in DEPS repos (not checkable here, UNVERIFIED).
  SDK 10.0.28000.0 (vs_toolchain.py:63, setup_toolchain.py:24, windows_version.cc:31) and the pinned depot_tools revision
  (DEPS:2229) match sync.ps1 / install-winsdk.ps1.

Semantics checked by reading the surrounding code: getImageData/toDataURL/toBlob noise works on a PRIVATE copy
(ImageData; a fresh `SkData` copy), never on a snapshot that may be shared with the canvas (the accelerated/shared
snapshot is only read via `readPixels`); keys use ABSOLUTE canvas coordinates so sub-rectangle reads equal the full read;
`ComputeImageSizeInBytes` stride/padding/skip logic matches the layout used by `PerturbReadPixels` (no OOB `subspan`);
`OfflineAudioContext::OnChunkRendered` is the single point before both the promise and the `complete` event see the buffer
(each render target passes it once, so no double scaling); timezone funnel `SetIcuTimeZoneAndNotifyV8` is the only
place that adopts a zone; device memory clamps (2..32 GB on desktop, approximated_device_memory.cc:77-85) agree with
the parser (ENGINE.md section 1 still says 0.25..8: stale, the code is right).

### Defects found and fixed

| # | file | before | after | why |
|---|---|---|---|---|
| 1 | `scripts/build.ps1` (Start-Process -PassThru, around line 120) | `$proc.ExitCode` read after `WaitForExit()` without caching the handle | `$null = $proc.Handle` right after Start-Process | In Windows PowerShell 5.1 `ExitCode` of a `-PassThru` process whose handle was not cached is `$null`; under StrictMode `$null -ne 0` is true, so a SUCCESSFUL build would be reported as `autoninja failed with exit code ` and CI stage would exit 1. |
| 2 | 9 new files in `files/` (all except bb_profile.h) | no license header | `// Copyright 2026 The Chromium Authors` + BSD line | ENGINE/review requirement; Chromium presubmit rejects files without it. `bb_profile.h` is binding and was not edited (see open questions). |

No C++ hunk needed a regeneration: I found no symbol, signature, constness, namespace, include or DEPS error in the patches
or the new files by reading. That is a statement about my reading, not a compile result; see section 3.

## 3. Remaining risks, most dangerous first

Compile-time (UNVERIFIED, in order of "most likely to produce a first-build error"):

1. `files/.../bb_canvas_noise.cc` (whole file) - the densest use of Skia/cc API: `SkImageInfo::Make(w,h,ct,at,sk_sp<SkColorSpace>)`,
   `SkColorInfo::refColorSpace()`, `SkImageInfo::ByteSizeOverflowed`, `SkData::MakeZeroInitialized`. Skia is a DEPS repo and is NOT in
   the sparse clone, so these names were matched only against their uses in image_data_buffer.cc / static_bitmap_image.cc (same
   calls, same argument shapes). Also `UNSAFE_BUFFERS(base::span(ptr, size))`: if the compiler rejects CTAD here use
   `base::span<uint8_t>(ptr, size)` inside UNSAFE_BUFFERS.
2. `files/.../bb_webgl_identity.{h,cc}` - includes `third_party/angle/include/GLES3/gl3.h` (ANGLE is a DEPS repo; the tree only
   proves `GLES3/gl31.h` and `GLES2/gl2ext.h` exist because existing headers include them; gl31.h includes gl3.h). Every GL_ name
   is used elsewhere in blink, but whether gl3.h or gl2ext.h defines e.g. `GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT` is not proven by me.
   If a constant is undeclared: add the missing `#include` (gl2ext.h) in the .cc, do not change the table.
3. `font_cache.cc` anonymous namespace (`BbFontAllowlist`, `BbIsTypefaceHidden`): `base::flat_set<std::string>(std::move(names))`
   (constructor verified) and `for (const AtomicString* p : {a, b, c})` over three `AtomicString*` statics (needs
   `<initializer_list>`, normally transitive). `SkTypeface::LocalizedStrings::unref()` is used exactly as in font_platform_data.cc:171-181.
4. `third_party/blink/renderer/core/timezone/timezone_controller.cc` - `icu::TimeZone::getCanonicalID(UnicodeString, UnicodeString&, UBool&, UErrorCode&)`
   copied from the existing `CanonicalEquals`; `US_INV` already used in the file. Low.
5. `components/embedder_support/user_agent_utils.cc` - `static` function defined inside `namespace embedder_support` but outside
   its anonymous namespace; the public `GetUserAgentMetadata` keeps its declaration from the header. Low.
6. `-Werror`-class warnings: `args.gn` sets `treat_warnings_as_errors=false`, so new warnings cannot fail the build.

Behaviour (visible only at run time), ordered by impact on the stated goal (stable per-profile identity):

1. `31-timezone.patch` `TimeZoneController::TimeZoneController` (core/timezone/timezone_controller.cc, ~line 145): the pin is correct only
   if no V8 isolate has cached a zone before `CoreInitializer::Initialize` runs `TimeZoneController::Init()` (core_initializer.cc:173).
   V8's DateCache is lazy (first Date/Intl use), so this is expected to hold, but it is UNVERIFIED. First test: `new Date().getTimezoneOffset()`
   and `Intl.DateTimeFormat().resolvedOptions().timeZone` in a fresh profile before any DevTools action. If wrong: after the pin also call
   `ForEachMainThreadIsolate(&NotifyTimezoneChangeToV8)` once the scheduler exists (e.g. at the end of `Init()`).
2. `Intl` default LOCALE (`Intl.DateTimeFormat().resolvedOptions().locale`, `toLocaleString()` without arguments, `Intl.NumberFormat`) is the browser
   UI locale, not `navigator.language` (patch-core.md note 4). Not patched. The manager MUST pass `--lang=<primary profile language>`; otherwise
   navigator.language "de-DE" vs Intl locale "en-US" is a one-line inconsistency. Same for the `Accept-Language` pref (patch-core.md: write
   `intl.accept_languages` into the profile).
3. `33-media.patch` `BatteryManager::DidUpdateData` (modules/battery/battery_manager.cc, ~line 106): the constant "AC power" status is applied
   whenever ANY valid profile exists (`if (bb::GetProfile())`), not when a schema key says so. This violates "absent key = real value" (ENGINE.md
   section 1). There is no battery key in bb_profile.h, which I may not edit. Left as is; see open questions.
4. Noise consistency surfaces not covered (documented by the authors, repeated because they are the first thing a self-test finds):
   `IntersectionObserverEntry`/`ResizeObserverEntry` rects, SVG `getBBox`, `getBoxQuads` do not carry the rect offset (11-rects), so
   `getBoundingClientRect()` differs by <=1e-4 px from them. WebGL `readPixels` uses `kSaltWebGl`, `toDataURL` of the same WebGL canvas uses `kSaltCanvas`:
   the same pixels read two ways differ in a few LSBs. Neither affects stability across sessions or isolation between profiles.
5. `32-fonts.patch`: system fallback (DirectWrite / `FallbackFontForCharacter`) still returns real installed fonts for characters the allowlist fonts
   lack; only by-name lookups, `local()`, `queryLocalFonts` and the `GetDWriteFallbackFamily` hint are filtered. `IsFamilyHiddenByProfile` allocates
   (FoldCase + Utf8) on every by-name lookup in allowlist mode (profile only; vanilla path unchanged). The `essential` list (Arial, Times New Roman,
   Courier New, Consolas, Segoe UI, Impact, Comic Sans MS, Cambria Math, Microsoft Sans Serif) is always visible: a profile whose generator
   expects them to be absent will see them.
6. `22-audio` `bb_audio::PerturbValue` recomputes the per-profile gain (one `Hash32` chain) on EVERY element in the two byte-analyser loops
   (<= 32768 iterations per call, no allocation). Cheap but avoidable: hoist `ActiveGain()` if profiling ever shows it.
7. `20-webgl` `PerturbReadPixels` keeps premultiplied pixels valid (`colour <= alpha`) by skipping a change that would exceed alpha; for
   `premultipliedAlpha:false` contexts this slightly lowers the noise density. WebGL2 `readPixels` into a bound PIXEL_PACK_BUFFER (offset form) is not
   perturbed (the data never passes through script-visible memory in that call; `getBufferSubData` afterwards is).
8. `30-screen`: `window.outerWidth/outerHeight/innerWidth/screenX/screenY` and `devicePixelRatio` are real (the generator must pick `screen` consistent
   with the host window; patch-system.md section 30).
9. Window-only: `document.lastModified` and some date/time pickers use the OS zone (`base::Time::LocalExplode`), not ICU (patch-system.md).

Infrastructure:

1. `.github/workflows/*.yml`: action majors `checkout@v7`, `upload-artifact@v7`, `download-artifact@v8`, runner label `windows-2025-vs2026`, and
   GitHub's acceptance of a tens-of-GB state artifact are UNVERIFIED (nobody could run Actions; the YAML parses). If a run says "unable to resolve
   action", set the majors to ones that exist (v4/v5 are known good). Hosted runners have limited disk: the preflight throws when no drive has 120 GB.
2. `ci-stage.ps1` state packs everything except `.git` and depot_tools. A later stage may land on a different drive letter than stage 1
   (`BB_ROOT` is chosen by free space); ninja build files contain absolute toolchain paths, so a changed root forces a full rebuild or fails. Keep
   the same drive (self-hosted) if resuming matters. UNVERIFIED whether `lastchange.py` / `gclient`-created files tolerate a missing `.git` on resume.
3. `package.ps1` allow-list of top-level runtime files is UNVERIFIED (the script aborts when `chrome.exe, chrome.dll, resources.pak,
   chrome_100_percent.pak, icudtl.dat, v8_context_snapshot.bin, locales\en-US.pak` are missing and prints what it dropped).

Widevine: `package.ps1` copies a CDM only from the user's local Google Chrome and only without `-NoWidevine`; CI passes `-NoWidevine` and the
finished zip is re-opened and the script fails if any entry matches `WidevineCdm`. The workflows upload `bbchromium-*-win-x64.zip` + `.sha256` only; the
`-LOCAL-widevine.zip` name does not match that glob. Nothing uploads Widevine. `enable_widevine=true` only compiles support in.

## 4. First-build triage guide

| the compiler / linker / gn says | look at |
|---|---|
| `gn gen`: "Unknown/unused build argument" | `scripts/args.gn` line named in the message; `--fail-on-unused-args` is on. Remove it or take the new name from the `declare_args()` of the file cited in args.gn |
| `gn gen`: "Unable to load ... build.gni / BUILD.gn" or "sources not found" | the BUILD.gn / build.gni lines of 01, 10, 11, 20, 22; new files must exist under the same relative path (did `apply-patches.ps1` copy `files\`?) |
| `gn check` / "include not allowed" (`bb_profile.h` or `bb_*_noise.h`) | the DEPS of the directory in the message. blink/common, renderer core/modules/platform, content/browser, chrome, components/embedder_support all allow public/common; modules may include core headers, core must NOT include modules (bb_canvas / bb_geometry live in core on purpose) |
| `fatal error: 'third_party/blink/public/common/bb/bb_profile.h' file not found` | `apply-patches.ps1` was not run, or run with a wrong `-EngineDir` (files copied?) |
| `undefined symbol blink::bb::GetProfile / Hash32 / UnitNoise` (link, chrome.dll / blink_common) | 01-core-profile did not add `bb/bb_profile.cc` to `source_set("common")` (third_party/blink/common/BUILD.gn) or `BLINK_COMMON_EXPORT` missing; check `bb_profile.cc` is in the object list |
| `undefined symbol blink::bb_canvas::MaybeNoise*` / `bb_geometry::*` | `CORE_EXPORT` on the declaration (header) and the .cc listed in core/html/build.gni / core/geometry/build.gni |
| `no member named 'DictValue' / 'FindDouble' ...` in bb_profile.cc | `base/values.h` changed at a newer tag: the aliases were `base::DictValue` / `base::ListValue` at 159 (there is no `Value::Dict` here) |
| `no matching function for call to 'MakeZeroInitialized' / 'ByteSizeOverflowed' / 'Make'` in bb_canvas_noise.cc | Skia API drift: compare with `platform/graphics/image_data_buffer.cc` ImageDataBuffer ctor (same calls) and copy its form |
| `no viable conversion ... span` in bb_canvas_noise.cc / realtime_analyser.cc | `base::span` construction: use the explicit `base::span<uint8_t>(ptr, size)` inside `UNSAFE_BUFFERS` (canvas); `destination.first(len)` needs `len` as `size_t` (audio) |
| `use of undeclared identifier 'GL_...'` in bb_webgl_identity.cc | add `#include "third_party/angle/include/GLES2/gl2ext.h"` / `GLES3/gl3.h` to the .cc; the constant itself is used by webgl_rendering_context_base.cc so it exists somewhere |
| `no member named 'row_length'`, `ComputeImageSizeInBytes` not accessible | `platform/graphics/gpu/webgl_image_conversion.h:113-162`; a newer tag may have changed `PixelStoreParams` |
| `no member named 'ByteSpanMaybeShared'` | `core/typed_arrays/dom_array_buffer_view.h:117`; fall back to `pixels->ByteSpan()` / `BaseAddressMaybeShared()` + `byteLength()` |
| `IsFamilyHiddenByProfile` unknown / "private member" in font_cache*.cc | 32-fonts font_cache.h hunk is inside `public:` after `IsPlatformFontUniqueNameMatchAvailable`; win/skia files call it unqualified from FontCache members |
| `'menu_font_family_name_' undeclared` (non-Windows build) | the loop is under `#if BUILDFLAG(IS_WIN)`; do not build this engine for other OSes without the same guard |
| `redefinition of GetUserAgentMetadata` / `GetFormFactorsClientHint undeclared` | 03-ua-headers: the old function is renamed `GetChromiumUserAgentMetadata` (static), the new public one wraps it; header declares both `GetUserAgentMetadata(bool = false)` and `GetFormFactorsClientHint` |
| `too many initializers` / designated init errors in media_devices.cc, battery_manager.cc | 33-media hunks are tiny; `BatteryStatus()` is the default ctor at modules/battery/battery_status.h:22 |
| ICU: `getCanonicalID` ambiguous | timezone_controller.cc: use the same call shape as `CanonicalEquals` further down the file |
| Runtime: renderer crashes with a `CHECK` in `span::subspan` | `PerturbReadPixels` (webgl) or `ApplyCanvasNoise` (canvas): their arithmetic was checked, but the CHECK is the symptom of a layout mismatch; run a 17x1 `readPixels` with PACK_ALIGNMENT 1/4/8 first |
| Runtime, nothing changes | the switch must reach the process: `chrome.exe --bb-profile=<value> --user-data-dir=...`; `chrome://version` command line; the browser logs `--bb-profile is present but invalid` (WARNING, no value) when the base64url/JSON/`v`/`seed` is wrong |
| Runtime, `navigator.userAgent` changed but a worker or header disagrees | the single source is `embedder_support::GetUserAgent()` / `GetUserAgentMetadata()`; check `--user-agent` is not also passed and the profile's `ua.string` is within 1..512 printable ASCII |
| Runtime, fonts all vanish / UI shows fallback fonts | `fonts.list` is too small or misspelled; mode `allowlist` with an empty/invalid list is downgraded to off by the parser |

## 5. Open questions (need an owner decision; I may not edit bb_profile.h)

1. Battery: add `"battery": {"mode": ...}` (or reuse an existing key) to the schema and header so patch 33 can be inert without it.
2. Add a copyright header to `files/third_party/blink/public/common/bb/bb_profile.h` (binding file, not edited by me).
3. `ENGINE.md` section 1 comment "0.25, 0.5, 1, 2, 4, 8 are what Chromium reports" is stale for desktop at this tag (2..32); the header comment in
   bb_profile.h says the same; the parser and the Rust generator should use {2,4,8,16,32}.

## Second review

Integrator pass over seven reviewer/verifier pairs (core-ua, navigator-screen-media, canvas, gpu, audio-timezone, fonts, infra), tag
159.0.8154.59, state of the tree on 2026-12-14 about 10:25. Detail per group: `docs/review2-<group>.md`. NOBODY compiled Chromium. Statements
below are "executed" (a command was run and its result is quoted), "verified by reading <file:line>" or UNVERIFIED. The earlier sections of
this file are the state of 08:08 and are superseded where this section says so (section SR.4).

### SR.1 Integration result (executed on the final snapshot)

* Pristine sparse worktree of the tag (core.autocrlf=false; sparse set = the 42 paths in `grep '^diff --git' patches/*.patch`), `files/` copied
  over, then ALL 13 patches of `patches/series` applied with `git apply --whitespace=error` (not only --check), one commit each: 13/13 applied.
  Files changed: 52 = 42 modified + 10 new (`files/`), the patches add 900 and remove 17 lines, the 10 new files hold 1730 lines.
  Per patch (files): 01=2, 02=2, 03=5, 04=5, 10=4, 11=4, 20=3, 21=1, 22=5, 30=2, 31=2, 32=5, 33=2.
* Each patch alone against the pristine tag (temporary index, `git apply --cached --check`): 13/13 OK, so the patches stay order-independent for
  applying (they still need 01 + `files/` to BUILD).
* `scripts/apply-patches.ps1 -Src <second pristine worktree>` under Windows PowerShell 5.1.26100: "13 applied, 10 new file(s) copied"; second run
  "13 already applied"; the resulting 52 files are byte-identical to the manual `git apply` tree.
* No file is modified by two patches (duplicate check over the `diff --git` headers: none).
* BB-BEGIN / BB-END: 99 / 99 over the 52 touched files, strictly alternating (no nesting, no END without BEGIN); per patch 02=4, 03=13, 04=10,
  10=7, 11=9, 20=10, 21=1, 22=7, 30=10, 31=7, 32=15, 33=6 (01 has none: two one-line GN entries; the 10 new files are whole-file BB code
  and carry no markers).
* Line endings: `patches/*` (series files included) and every file under `files/` have 0 CR bytes, only ASCII, and end with a newline;
  scripts, workflows, `ENGINE.md`, `README.md` and all docs have 0 CR (two OLD docs, DESIGN-INPUT.md and patch-system.md, contain non-ASCII
  characters inside quoted JS test strings; this section is ASCII).
* Every new .cc/.h is listed in a GN hunk: bb_profile.cc (common/BUILD.gn) and bb_profile.h (public/common/BUILD.gn) in 01; bb_geometry_noise.{cc,h}
  in core/geometry/build.gni (11); bb_canvas_noise.{cc,h} as `canvas/...` in core/html/build.gni (10); bb_audio_noise.{cc,h} in modules/webaudio/BUILD.gn
  (22); bb_webgl_identity.{cc,h} in modules/webgl/BUILD.gn (20). The relative paths resolve to the real file locations.
* Added lines OUTSIDE BB markers (ENGINE.md rule 6, nit, no functional effect): `#include` lines in the four webaudio .cc files, webgl*.cc, gpu_adapter.cc,
  the wrapping `if (!isContextLost()) {` / `}` in webgl2_rendering_context_base.cc, and the GN entries. Left as they are (moving them costs a rebase
  proof per patch).
* `scripts/core-tests/run-hash-test.bat`: PASS (MSVC from VS 18 Insiders vcvars64, /W4 /WX). Pinned values unchanged:
  Hash32(0,0,0)=e4311260, Hash32(1,CANV,0)=29580881, Hash32(1,CANV,1)=8fa2f499, Hash32(1,CANV,0x100000000)=ea3bdbbb; chi2 16.16, avalanche 16.005.
* `scripts/*.ps1` (6 files): Parser::ParseFile 0 errors on Windows PowerShell 5.1.26100.6899 and PowerShell 7.7.1.
  `.github/workflows/build-engine.yml` (9 jobs) and `build-stage.yml` (1 job) load with PyYAML 6.0.3. The script parameters used by the
  workflows and by ci-stage.ps1 (-Stage, -Tag, -Src, -ProprietaryCodecs, -NoWidevine, -AllowMissing, -TimeBoxMinutes) exist in the callee param blocks.

### SR.2 Defects found by the reviewers and FIXED (all re-applied in series order, see SR.1)

| group | id | patch / file | what |
|---|---|---|---|
| core-ua | CU-1 | 03 chrome_content_browser_client.cc | Accept-Language was Generate(join(list)); real Chromium sends Generate(Expand(list)); now wrapped in ExpandLanguageList |
| core-ua | CU-2 | 03 profile_network_context_service.cc | UpdateAcceptLanguage()/ComputeAcceptLanguage() re-sent the REAL intl.accept_languages pref after any pref change; hooked |
| core-ua | CU-3 | 03 chrome_prefetch_service_delegate.cc | isolated prefetch NetworkContext used the real pref; hooked |
| core-ua | CU-4 | 03 prefetch_service/BUILD.gn | added //third_party/blink/public/common:headers to deps of source_set("impl") (gn check hygiene) |
| core-ua | V | 03 | `#include "net/http/http_util.h"` moved inside BB markers (13/13 pairs) |
| nav-screen-media | D1 | 30 screen.cc | BB block moved in front of the text-scale branch: `<meta name=text-scale>` gave pages the REAL screen size on Windows |
| nav-screen-media | D2 | 30 media_values.cc | (color: N) now follows the claimed color_depth (24 -> 8, 30 -> 10); only differs from real on HDR hosts |
| canvas | D1 | files bb_canvas_noise.cc | StaticBitmapImage::Create may return nullptr: fall back to the original image |
| canvas | V1 | files bb_canvas_noise.cc | kRGB_888x_SkColorType accepted (GPU canvases without alpha, e.g. WebGL alpha:false, were encoded un-noised) |
| audio-timezone | A1 | 22 script_processor_node.cc | read-back noise ran inside the buffer lock that the audio thread only try-locks (dropped audio); moved after the lock scope |
| audio-timezone | A2 | files bb_audio_noise.cc | per-profile gain computed once (function-local static) instead of per element |
| audio-timezone | T1 | 31 document.cc | `document.lastModified` used the OS zone; now ICU default zone via ConvertToLocalTime (blink namespace, date_math.h:70) |
| fonts | F1 | 32 font_cache.cc | hidden family now resolves exactly like an uninstalled one including the alias (Helvetica -> Arial) |
| fonts | F2 | 32 font_cache.cc | BbIsTypefaceHidden returns before touching the typeface unless fonts.mode == allowlist |
| gpu | gpu-7 | docs only | ANGLE constants verified at ANGLE 2ec7b6db (47 names, 0 missing); GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT at gl2ext.h:2314 |
| infra | I1 | scripts/sync.ps1 | BLOCKER: DEPOT_TOOLS_UPDATE=0 before the first gclient call skipped the depot_tools bootstrap (no python3, git, gn, ninja); bootstrap\win_tools.bat now runs first |
| infra | CRLF | scripts/apply-patches.ps1 | BLOCKER on CI: autocrlf=true checkouts made every patch fail; patches applied from LF copies, files/ copied with LF |
| infra | I2-I10 | scripts | $PSScriptRoot in param defaults (PS 5.1 -File), exit code of Start-Process, ^ in git.bat, 7z exit code 1, [bool] -ProprietaryCodecs, package allow-list, workflow runner/drive/7z fallbacks, -AllowMissing for CI, -KeepGoing |
| infra | V3 | args.gn, BUILD.md | corrected claim: of the clang plugins only raw_ptr is a hard error (see SR.4) |

### SR.3 Found and NOT fixed (owner decisions or not fixable inside ENGINE.md rules; ranked by effect on the stated goal)

1. Bypasses of read-back noise (rule 5 numbers leave them): canvas `getImageData({pixelFormat:'rgba-float16'|'rgba-float32'})` and float16/HDR canvases;
   `VideoFrame(canvas).copyTo()`, `canvas.captureStream()`, ImageBitmap -> VideoFrame (modules/webcodecs); WebGL2 `readPixels` into a PIXEL_PACK_BUFFER
   then `getBufferSubData`; FLOAT/HALF_FLOAT/UNSIGNED_SHORT `readPixels`; WebGPU read-back (mapAsync); AudioWorkletProcessor.process() inputs,
   MediaStreamTrackProcessor audio (modules/breakout_box), getFrequencyResponse, decodeAudioData; getByteFrequencyData/getByteTimeDomainData are practically
   unperturbed (1e-7 relative before 8-bit quantisation); text metrics other than `width` (actualBoundingBox*, fontBoundingBox*) are exact; ExtendedTextMetrics
   (experimental) widths un-noised; Math.ceil/exact-flush comparisons on noised rect x/y can flip (always +offset, 9.5e-7..9.9e-5).
2. Identity data the schema cannot pin: WebGPU adapter limits/features/subgroup sizes, `webglcontextcreationerror` statusMessage (real PCI ids and GL strings),
   WebGL getShaderPrecisionFormat/getSupportedExtensions, HDR (`(dynamic-range: high)`, `(color-gamut)`), pointer/hover media features and touch events vs
   max_touch_points, window.outer*/inner*/screenX/Y/devicePixelRatio/(resolution), screen.isExtended/getScreenDetails (permission gated), screen change events
   (timing only), system-ui and the OS UI fonts, system font FALLBACK by glyph coverage (win/font_cache_skia_win.cc:159-223 hard-coded lists), weight-suffixed
   family names (Segoe UI Light, Calibri Light, Arial Narrow) are hidden unless listed, DevTools-only setTimezoneOverride with an invalid id returns success.
3. readPixels noise floor of 16 pixels also hits FBO reads and colour-ID picking / GPGPU packed data (about 2.8 percent of RGB bytes change); perturbs the
   script's pre-filled bytes when GL rejects the read (1 LSB, RGB only).
4. Switch size: kMaxSwitchLength = 24000 (header AND Rust MAX_SWITCH_LEN) leaves little room under the Windows CreateProcess limit (32767 chars) once
   ~8 KB of Chromium switches are added to renderer/GPU command lines. Executed estimate (python, generator-shaped JSON for each of the 28 entries of gpus.json,
   full windows11 font list, long timezone id): at most 3772 base64url characters, so a cap of 16000 costs nothing. Recommended cap: 16000 (owner decision).
5. Minor items: language lists > 10 entries are accepted (real Chrome trims to 10), ReduceAcceptLanguage (disabled by default) reads the real pref,
   WebGL-on-WebGPU (off by default) has its own getParameter/readPixels, Windows lists audio devices as [default, communications, real], so
   `audio_inputs:1` shows one virtual entry where real Chrome with one microphone shows 3.

### SR.4 Cross-check of the reports (contradictions and stale statements)

* Plugin severity: the review brief (and the first infra pass) said unsafe-buffers / Oilpan / raw_ptr plugin findings are errors even with
  warnings-as-errors off. The infra verifier read the tree: only the raw_ptr plugin is a hard error (FindBadRawPtrPatterns.cpp:47,138,179,221,305,357,361);
  unsafe-buffers, chromium-style and the Oilpan plugin are `getWarningsAsErrors() ? Error : Warning`. args.gn, BUILD.md and review2-infra.md were corrected.
  The sentence "new warnings cannot fail the build" in section 3 item 6 above is still wrong for raw_ptr: no raw pointer / raw_ref / span CLASS FIELD exists in any
  added code (executed grep over all patch hunks and new files; the only struct is NamedParam in bb_webgl_identity.cc with GLenum + std::string_view).
* `bb_profile.h` has mtime 08:33, i.e. it was edited after sections 1-5 above (08:08), together with the last 33-media change (08:32): it now has the copyright header and
  the corrected device_memory_gb comment (2..32). The canvas report ("still has no copyright header") and the core-ua report ("fix the stale comment") describe the old
  file; both are resolved. kMaxSwitchLength is still 24000. All seven second-round reports state that they did not edit the header.
* File counts in the reports (41, 48, 50, 52) are snapshots taken while patches 03/22/30/31/32 were still changing; the final count is 52 (SR.1).
* Series proofs in the infra report ("snapshot 09:27") predate the 10:05 regeneration of patch 03; SR.1 is the proof for the final state.
* Docs that are stale after the second review and were not owned by any reviewer: patch-core.md (Accept-Language bullets and "Residual Accept-Language sources"),
  patch-gpu.md (22-audio row still describes the in-lock ScriptProcessor hook), patch-system.md (document.lastModified listed as residual leak; battery constant "whenever a
  profile exists"; text-scale meta tag "not overridden"; default audio device order UNVERIFIED -- verified at media/audio/win/audio_manager_win.cc:185-188), and
  section 5 questions 1-3 above (battery: resolved, the hunk only applies with a media section; header copyright and device memory comment: resolved).
* No two reviewers disagree about the same symbol or hunk. The audio-timezone verifier resolved the MediaStreamTrackProcessor question left UNVERIFIED by the first
  audio reviewer (modules/breakout_box/media_stream_track_processor.cc:93-99, 159-176: reachable, un-noised).
* Open items that touch bb_profile.h (binding, NOT edited by anyone): (a) lower kMaxSwitchLength to about 16000; (b) optional new fields (webgpu subgroup sizes /
  limits, PCI ids, hdr, battery key); (c) a key that disables the timezone pin per profile. All are owner decisions; none blocks the first build.

### SR.5 Ranked first-build risks (judgement, not measurement; nothing was compiled)

1. Infra before the first compile: `scripts/sync.ps1` (depot_tools bootstrap, gclient sync, hooks) and `install-winsdk.ps1` have never run; the Windows SDK must be
   10.0.28000.x with the Debugging Tools; `vs_toolchain.py` knows VS 2026/2022/2019/2017 (hosted label `windows-2025-vs2026` is in deprecation, `windows-2025` VS generation
   is moving): prefer a rented VM or a self-hosted runner. `enable_reporting=false` is not a tested Windows configuration (first thing to revert if //net, //content or
   //chrome/browser/net fail; args.gn line 47).
2. First-compile errors in code that was only checked by reading: (a) `bb_canvas_noise.cc` (Skia/cc API: SkImageInfo::Make, ByteSizeOverflowed, SkData::MakeZeroInitialized,
   StaticBitmapImage::Create, PaintImage::readPixels; Skia read at rev 0426edc1); (b) `font_cache.cc` (base::NoDestructor<class holding base::flat_set<std::string>>,
   SkTypeface::createFamilyNameIterator, private static AtomicString* members read from a static member); (c) `timezone_controller.cc` (ICU getCanonicalID/adoptDefault call shapes);
   (d) 03 (renamed static GetChromiumUserAgentMetadata + wrapper; three new chrome/ hunks); (e) bb_webgl_identity.cc (GL constants verified against ANGLE 2ec7b6db).
   Mitigation that costs nothing: build once with `scripts\build.ps1 -KeepGoing 0` (ninja -k 0) so ONE run lists every failing translation unit; use the triage table in section 4.
3. raw_ptr plugin (hard error): none expected, none found; any hit is a class field of raw pointer / raw_ref / span type or a bad cast.
4. Warnings promoted by nothing (treat_warnings_as_errors=false); gn check is not run by build.ps1 (gn gen without --check), so DEPS/dep-rule findings cannot stop the build.
5. Link: is_component_build=false (one chrome.dll), so BLINK_COMMON_EXPORT is cosmetic here; bb_profile.cc is in source_set("common") (01). Low.
6. Run time (first launch): the switch must reach renderer and GPU (02, verified by reading render_process_host_impl.cc / gpu_process_host.cc kSwitchNames); timezone pin ordering
   (31) before the first isolate is proven by reading only; font allowlist breaking text if `fonts.list` lacks the base families; WebGL pinned MAX_* above host capability.

### SR.6 Changes the Rust side (C:\BrowserBest\browserbest\crates\bb-fingerprint, bb-core, manager) must follow (NOT edited here)

1. `lib.rs`: `.take(16)` on the language list should be `.take(10)` (real Chrome trims Accept-Language and navigator.languages to 10). Keep the list in Chrome's expanded form.
2. Manager: pass `--lang=<primary profile language>` AND write the same list into the profile's `intl.accept_languages` pref (Intl default locale, CSS :lang, ReduceAcceptLanguage and
   any pref reader otherwise see the real value); pass `--no-first-run`; never start a second engine process for the same `--user-data-dir` (ProcessSingleton forwards the launch
   and the new `--bb-profile` is ignored).
3. `media`: Rust emits audio_inputs 1 / audio_outputs 1. On Windows one microphone gives 3 audioinput entries with permission (default, communications, device); emit 3 (the
   value is only a LIMIT, without permission the browser already sends 1 per kind) or the host's real counts. video_inputs 0/1 is native-like.
4. `max_touch_points` is hard-coded 0: on a touch-capable host pointer/hover media features and touch events stay real; emit the host's value or accept the tell. `color_depth` is 24:
   an HDR-enabled host still reports (dynamic-range: high) and wide gamut.
5. GPU table values (MAX_TEXTURE_SIZE, MAX_SAMPLES, uniform vector counts ...) are applied as given: only emit values the HOST GPU can satisfy. WebGPU strings device/description are
   empty in `gpu-table.json` and in stock Chromium; the ENGINE.md sample with a non-empty description is wrong (fix the doc, not the engine).
6. Fonts: list weight/stretch suffixed names together with their base family (Segoe UI Light/Semilight/Semibold, Calibri Light, Arial Narrow/Black) if they should be visible; add the CJK/Indic
   default generics for CJK/Indic locales; the Rust ESSENTIAL_FONTS (19 names) already contains the 9 families that C++ never hides.
7. Timezone ids must be IDs the bundled ICU accepts as system ids (the parser only checks the characters); an unknown id leaves the pin inert.
8. Brand list: ua.rs adds "Google Chrome" to a non-branded engine (sites then assume Google Chrome with Widevine; the CDM only exists if copied). Owner decision.
9. ENGINE.md section 0 ("no phone-home") vs `enable_widevine=true` (widevine.gni:42 compiles the CDM component installer in; the component updater contacts Google unless the manager
   disables it or the build uses enable_widevine=false): owner decision.
10. If kMaxSwitchLength is lowered to 16000 in the header, `MAX_SWITCH_LEN` (lib.rs:36) must change with it.

### SR.7 Still UNVERIFIED after the second review

Any real compile, link, `gn gen`, `gn check`, clang-plugin or -Wunsafe-buffer-usage run of the 52 files; the DEPS repos that are not in the clone (Skia, ANGLE, V8, ICU, absl, perfetto,
partition_alloc) beyond the headers read at the pinned revisions (Skia 0426edc1, ANGLE 2ec7b6db, V8 f2f87d77, ICU d3c612f4); run time of every hook (nothing was executed in a real renderer);
the timezone pin before the first isolate; font DirectWrite name tables for local() typefaces; users of the OS zone or of embedder_support::GetUserAgent outside the checked-out directories;
`sync.ps1`, `install-winsdk.ps1`, both workflows and GitHub's acceptance of a tens-of-GB state artifact; the contents of the allow-list in package.ps1 (what the build really emits);
YouTube playback (reasoned only: no hook sits on a decode, MediaSource or audible-graph path); behaviour of Windows hosts with HDR or touch.

### SR.8 Process notes for the next person who uses the reference clone

* A `git commit` inside a worktree of the blobless clone can start `git maintenance run --auto`, which repacks the SHARED object store (`pack-objects --all`, minutes of CPU, rewrites
  packs). Use `git -c maintenance.auto=false -c gc.auto=0 ...` in worktrees. One such repack was started and stopped during this pass; its `.tmp-*-pack-*` files were removed.
* `git sparse-checkout set --no-cone BUILD.gn` (no leading slash) matches EVERY BUILD.gn in the tree (7525 blobs were fetched by mistake once); pass anchored patterns on stdin
  (`/BUILD.gn`, `/chrome/VERSION`) with `--stdin`.
* `git config` inside a worktree writes to the shared config; identities used for scratch commits were removed again.

### SR.9 Owner decisions taken after the second review (2026-12-14)

* Applied on the Rust side (`bb-fingerprint`, `bb-launch`): language list trimmed to 10 entries (`MAX_LANGUAGES`); `media` limits 3 / video 0-1 / 3 (`WINDOWS_AUDIO_ENTRIES`);
  `MAX_SWITCH_LEN` and `BB_PROFILE_MAX` lowered to 16000 together with `kMaxSwitchLength` in `bb_profile.h` (largest generated profile is below 4000 characters).
  Already done earlier: `--lang`, `intl.accept_languages` seeding, `--no-first-run`, one engine process per user-data-dir (the supervisor starts one process per profile).
* `ENGINE.md` sample corrected (empty webgpu device/description, media counts, notes). Stale docs `patch-core.md`, `patch-gpu.md`, `patch-system.md` are NOT rewritten:
  where they disagree with SR.2 / SR.4, this file wins.
* Left open on purpose (each needs a first real build to judge): read-back noise bypasses (SR.3 item 1), WebGPU limits/subgroup sizes, HDR/touch hosts
  (`max_touch_points` is always claimed as 0; `color_depth` 24 only together with a `screen`, and the default does not claim a screen), the brand list ("Google Chrome" is claimed
  although no Widevine CDM is shipped), `enable_widevine=true` versus "no phone-home" (the manager does NOT pass --disable-component-update yet: decide after the first real run whether the engine should fetch the Widevine CDM or stay silent).

### SR.10 First real build and acceptance run (2026-12-14 / 2026-12-15)

* GitHub Actions run 49229147675 (3 stages, 14 h 53 m): 13 patches applied cleanly on 159.0.8154.59, `gn gen` OK, 58976 ninja steps with 0 failures, no warning from a `bb_*` file.
  Artifact SHA256 (zip) `701d2f7dfdc24090ef922ee050b128e68778db335fe90fc2f5a07645c832d454`.
* `bb-supervisor --test engine_acceptance` against that build: user agent, UA-CH (JS and headers), languages / Accept-Language, timezone (Europe/Berlin on a host in a different time zone), WebGL, WebGPU,
  canvas stability, fonts allow-list, screen, media and battery match the generated identity in window, iframe and dedicated worker. The one failure of the first run was a wrong
  expectation of the test (media counts are LIMITS, now compared with `check_at_most`), not an engine defect.
* New test `engine_noise_is_stable_for_one_profile_and_differs_between_profiles` (8 profiles, one restarted): canvas noise is stable across restarts and distinct for 8 of 8 profiles.
  **Audio noise is stable across restarts but has only 3 distinct outputs for 8 profiles.** Cause: `bb_audio_noise.cc` multiplies samples by ONE gain within +-1e-7 (ENGINE.md rule 5);
  a float32 sample can only move by whole ULPs (~6e-8 .. 1.2e-7 relative), so the gain collapses to "+1 ULP", "-1 ULP" or "unchanged" per sample. Two accounts therefore often share an
  audio hash. Proposed fix for the next engine revision (needs a full rebuild, so batch it with other fixes): keep the +-1 ULP bound but choose the step per VALUE
  (hash of seed and the float's bits), which stays independent of buffer position and API path. Owner decision; not applied.
* Still unverified: real YouTube / Google sign-in behaviour, HDR / touch hosts, WebGPU limits, long-run stability, behaviour after the next Chromium rebase.

### SR.11 Distribution pass: egress audit, codecs, package contents (2026-12-16)

* **ENGINE.md section 0 ("no phone-home") was NOT true as launched.** Measured on the real 159.0.8154.59 build with one idle profile on a local page
  (`bb-supervisor/tests/engine_egress.rs`): within seconds of the network service starting, the engine talked to 8 Google endpoints (component updater `update.googleapis.com` +
  `edgedl.me.gvt1.com`, extension updater and Web Store metadata for extensions that other programs had registered in `HKCU/HKLM\Software\Google\Chrome\Extensions`, network time
  `clients2.google.com/time`, `accounts.google.com/ListAccounts`, AI-mode eligibility `www.google.com/async/folae`, search preconnects), and at +300 s Safe Browsing.
  The manager (`bb-launch/src/args.rs`) now adds, only together with `--bb-profile`: `--disable-background-networking --disable-component-update --disable-default-apps
  --disable-features=AimEnabled,NetworkTimeServiceQuerying,PreconnectToSearch --enable-features=SkipListAccountsWithoutGaiaCookies`. Each element was ablated (60 s runs): removing any one brings its
  traffic back. After: 0 external TCP, 0 UDP, 0 URL requests in 150 s, 330 s and 420 s idle runs; `engine_acceptance` 4/4; no 56 px infobar (`innerHeight` unchanged).
  Cost: no component updates at all (CRLSet, CT log list, Safe Browsing/hyphenation data age with the build), no Widevine fetch (none is shipped), no AI-mode omnibox entry.
  Open: behaviour after a real Google sign-in and on real sites (Safe Browsing lookups, spellcheck dictionary download) was not measured. SR.9's open question about
  `enable_widevine=true` versus `--disable-component-update` is answered: the manager passes it.
* **Codecs:** this build has `proprietary_codecs=false` (workflow input default): VP8/VP9/AV1/Opus/Vorbis/FLAC/MP3 play, H.264/AAC/HEVC give `MediaError 4`. Anonymous YouTube
  (Big Buck Bunny, VP9/AV1 + Opus) played 15+ s with no consent/ad/bot wall. FFmpeg is still statically linked into `chrome.dll` (LGPL 2.1+): see `ENGINE-SOURCE.txt` of the package.
* **Package pruning** (copy of the build, acceptance 4/4 after each group): dropped VkICD_mock_icd.dll, VkLayer_khronos_validation.dll, 228 `locales/*.pak.info`, eventlog_provider.dll,
  dbgcore/dbghelp/msdia140/symsrv.dll and the five VC++ runtime DLLs (nothing imports them; the Microsoft redistribution rights are unclear): 495 -> 255 files, 565.5 -> 466.6 MiB.
  Not tested: removal of `159.0.8154.59.manifest` (kept), PWA install, notifications, crash-dump symbolisation.
* **Credits:** `chrome://credits` is the 401-byte placeholder (`generate_about_credits` follows `is_official_build`, which is false). The attribution texts of the libraries built into
  `chrome.dll` are therefore not in the package. Fix on the next build: set `generate_about_credits = true` in `args.gn`, or run `tools/licenses/licenses.py credits` in the sync job.
* Not measured: GPU-less machines, Windows 10 older than 22H2, "N" editions (Media Foundation DLLs are delay-loaded), signed binaries (everything is unsigned).
