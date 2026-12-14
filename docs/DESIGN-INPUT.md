# DESIGN-INPUT: prior art, detection side, acceptance tests for bbchromium

Role: research. Date: 2026-12-14. Audience: the patch authors (core/navigator/ua/canvas/webgl/audio/rects/fonts/timezone).
Companion data: `gpu-table.json` (28 GPU identities, verified/estimated per value), `fonts-windows.json` (Win10/Win11 default families).

Scope guard (ENGINE.md section 0): nothing here is about faking engagement, CAPTCHAs, verification or ban evasion. The goal is a stable, internally consistent per-profile identity.

## 0. Provenance legend (read first)

* **[SRC url]** = I fetched that file/page in this session and read the relevant lines. **[EMP]** = first-hand capture by the earlier research role on stock Chrome 159 (research/03 section 6.1). **[KNOW]** = recalled knowledge, NOT fetched, treat as UNVERIFIED. **[TREE]** = read with `git show HEAD:<path>` in the 159.0.8154.59 tree.
* Fetched and read: fingerprint-chromium README and its patches at tag 148.0.7778.215 (BSD-3); BotBrowser README + guides (closed core, vague on magnitudes); brave-core `brave_session_cache.cc`, `brave_audio_farbling_helper.cc` + Brave wiki (MPL-2: DESIGN learned, no code copied); Camoucat/Camoufox README; Firefox `RFPTargets.inc`; CreepJS `src/*` modules; ANGLE `renderer11_utils.cpp`; Dawn `gpu_info.json`; Microsoft Windows 10/11 font list pages.
* NOT obtained: Tor Browser design doc (host unreachable from here: everything about Tor below is [KNOW]); FingerprintJS and BrowserLeaks/Pixelscan source (not open or not fetched: [KNOW]/secondary only); BotBrowser core (proprietary).

## 1. Prior-art matrix: what is perturbed, how much, how it is seeded

| Surface | fingerprint-chromium (BSD-3) [SRC github.com/adryfish/fingerprint-chromium @148.0.7778.215 patches/extra/fingerprint/*] | Brave farbling (MPL-2) [SRC brave-core third_party/blink/renderer/core/farbling/brave_session_cache.cc] | Camoucat/Camoufox [SRC github.com/daijro/camoufox README] | Tor/Firefox RFP [SRC gecko-dev RFPTargets.inc; rest KNOW] |
|---|---|---|---|---|
| Seed | `--fingerprint=<int>` read from the command line at each call site; `std::hash<std::string>(seed + salt + coords)` (NOT portable across STL implementations) | per-session token, per eTLD+1, HMAC-SHA256 + LFSR | launcher draws a whole identity (BrowserForge/fpgen), C++ `MaskConfig` reads `CAMOU_CONFIG` | none (fixed values / randomisation per session) |
| Canvas 2D readback | `getImageData`, `toDataURL`/`toBlob` (ImageDataBuffer::PixelData), WebGL `readPixels`: at most clamp(w*h/128, 2, 10) "edge" pixels (differ from right/bottom neighbour, not pure black/white) get the LSB of R,G,B forced to a hash bit of (seed,x,y,channel). Coordinates are relative to the READ buffer (0,0), so a 1x1 read is never touched | content-keyed: HMAC(token, all pixel bytes) -> 32 bytes -> 512 (bit, LFSR-chosen R/G/B channel of LFSR-chosen pixel) XORs of the LSB. Magnitude <= 512 LSB flips per read regardless of size; same content => same output | NO canvas noise on GPU rendering ("noise would only mark the browser as a spoofer"); random readback only when claiming another OS; PNG exports carry a per-session chunk | RFP: canvas extraction prompt / blocked before user input / returns randomised data (`CanvasRandomization`, `CanvasImageExtractionPrompt`, `CanvasExtractionBeforeUserInputIsBlocked`) |
| measureText / text metrics | seeded shift of text width, +-5e-6 (norm*1e-5) | not farbled in the files read (text metrics out of scope there) | untouched ("widths no real machine produces are a fingerprint") | n/a |
| ClientRects | constant per-document (x,y) offset in +-0.001 px added to every `getClientRects`/`getBoundingClientRect` (Element and Range), SKIPPED for position:absolute elements with zero/fixed top+left (keeps simple absolute probes exact) | not farbled in the files read | untouched | RFP rounds/letterboxes window sizes, not rects |
| Audio | OfflineAudioContext constructor: sample rate jittered by +-0.01 (hash of seed+rate); a frame-count noise helper (1..min(1%,1000) frames) exists in the same patch (use not fully inspected). **Likely visible via `context.sampleRate` (UNVERIFIED, see test T7)** | `balanced`: all samples multiplied by one fudge factor 0.999 + U/1000 (so deltas up to 1e-3 relative, zeros stay zero); `maximum`: output replaced by LFSR noise in [0, 0.1) | none: "one value per CPU architecture"; instead the claimed CPU's arithmetic and the identity's sample rate/latency | `AudioSampleRate`, `AudioContext` targets (fixed rate/latency) |
| WebGL | seeded GPU vendor/renderer + whole parameter tables from captured configs (webgl_config_data.h: 13 real Windows captures, see gpu-table.json); readPixels noise as canvas; `getParameter(UNMASKED_*)` busy-waits 16 us to mimic native timing (patch 020) | Farbled extension handler (WebGL extension list/param farbling), readPixels via canvas perturbation | one recorded real GPU config (fpgen) for the claimed OS; WebGPU only if the identity claims the host GPU, else `requestAdapter()` returns null | `WebGLRenderInfo`, `WebGLRenderCapability`, `WebGPULimits` targets |
| Fonts | hashes (seed+family): hides ~2% of non-basic families on the same OS; when `--fingerprint-platform` differs, target-OS families are mapped to host fonts and 95% of other families hidden; "basic" families (Arial, Calibri, Courier New, Segoe UI, Times New Roman, generics...) never touched (patch 006) | balanced/max: families outside a per-language allowlist report absent, except a deterministic 1-in-20 chance per family (PRNG discarded by family hash) | bundled font set of the claimed OS (`font-list-spoofing`, `font-hijacker`, `system-ui-font-spoofing`) | `FontVisibilityBaseSystem/LangPack/RestrictGenerics`: only a base-system (per OS version) + language-pack list is visible; bundled fonts on Tor |
| navigator / UA / UA-CH | seed-derived hardwareConcurrency `((seed%13)+4)*2` (8..32) and deviceMemory from {8,16,32,64} (patches 005/021); UA/brand/platform via switches; plugins fixed; webdriver false | farbles hardwareConcurrency, deviceMemory, plugins, languages, UA (extra spaces) | drawn identity incl. headers, same in workers/iframes; `navigator.webdriver` false | fixed UA/platform/hwc 2 (`NavigatorHWConcurrency`), UTC time (`JSDateTimeUTC`), en-US locale (`JSLocale`) |
| Screen / window | `--fingerprint-screen-width/height/device-scale-factor` switches exist (not inspected) | `FarbleInteger` pointer/screen coordinates +0..8 | display from the drawn identity, same in JS and CSS media features | `ScreenRect`, `ScreenAvailRect`, `WindowOuterSize`, `RoundWindowSize` (letterboxing), `CSSDeviceSize`, `WindowDevicePixelRatio` |
| Timezone | `--timezone`: ICU default set in `TimeZoneController` ctor, `SetIcuTimeZoneAndNotifyV8` and `ChangeTimeZoneOverride` (patch 018) | not farbled | `timezone-spoofing` per realm, workers included | UTC |
| Workers/iframes | same C++ code path in workers (switch is process-wide); not verified end to end | seed shared with top-level eTLD+1 | explicitly "same value everywhere" | n/a |

### 1.1 Known weaknesses of the prior art (each one is a test case below)

1. **fingerprint-chromium**: `std::hash<std::string>` is implementation-defined, so a seed means different noise on different toolchains; hwc 8..32 can exceed the host (probe with N workers, T18); deviceMemory above the host/real value; `sampleRate` jitter is a non-integer (T7); the "hide 2% of fonts" produces font sets no real install has (and breaks the layout of pages that use those fonts); client-rect offset is constant for all elements (differences between rects stay exact, absolute probes are deliberately exempt: a detector can compare an absolute-positioned and a static box); canvas noise is position-dependent only relative to the read window, so sub-rect reads are inconsistent with full reads (T4); only <= 10 pixels change, so a canvas with a flat colour area survives untouched.
2. **Brave**: content-keyed canvas noise is NOT idempotent: read -> redraw -> read changes bytes (exactly what CreepJS `getPixelMods` tests, section 3); audio fudge is up to 1e-3 relative, large enough to compare against known per-CPU constants; Brave is detected as Brave by CreepJS `resistance` anyway (identifying "privacy browser" is itself a signal).
3. **Camoufox position** (documented by its authors): any noise creates values "no real machine produces" (canvas, text widths, audio). That is the strongest argument for keeping our noise minimal, projection-style and reversible-by-design (section 2.1) rather than random.
4. **BotBrowser** (closed): lists exactly the extra surfaces serious detectors probe and that are NOT in ENGINE.md: stack-depth (recursion limit) fingerprint, `performance.now`/timing of 27 operations, JS heap limit, storage quota, worker CPU-affinity vs hardwareConcurrency, WebGL limits clamped to what the host can really allocate (`--bot-webgl=min`). [SRC github.com/botswin/BotBrowser ADVANCED_FEATURES.md]

## 2. Design guidance per surface (what the patch authors should do)

### 2.1 Canvas (modules/canvas, core/html/canvas): use a PROJECTION, key it on absolute canvas coordinates

* Noise must be `p' = (p & 0xFE) | bit(seed, salt, X, Y, channel)` applied to a *selected subset* (about 1 in 16 RGB channels, selected by `Hash32(seed, kSaltCanvas, (X<<20)^Y^ch)`), with X,Y the pixel's coordinates **in the canvas** (not in the read window). Properties this gives: (a) idempotent: `f(f(v)) = f(v)`, so CreepJS's read -> `fillRect(read value)` -> read round trip (same x,y) reports 0 modified pixels; (b) any sub-rect read equals the matching region of a full read (T4); (c) `toDataURL`, `toBlob`, `convertToBlob`, `getImageData`, WebGL `readPixels` and `drawImage(webglCanvas)` -> 2d `getImageData` all apply the SAME function, so paths agree (T1, T5); (d) never touches alpha, never touches alpha==0 pixels, magnitude is exactly <= 1 per channel.
* Apply to bytes returned to script only (copy first); never to the compositor/display path. Do not apply on `willReadFrequently` CPU canvases and GPU canvases differently: both go through the same hook.
* Premultiplied alpha: LSB forcing on partially transparent pixels does not survive the premultiply round trip even in vanilla Chrome (CreepJS uses alpha 255 for its test). Safest rule: perturb alpha==255 pixels only; accept that fully transparent-background text edges stay clean (the opaque parts still change the hash for typical fingerprint scenes).
* Skip images with < 16 pixels and flat single-colour images smaller than 16 px (ENGINE.md rule 5). For large flat images the subset rule still perturbs ~1/16 of channels: this is the bounded, deterministic behaviour tested in T3.
* Do NOT copy fingerprint-chromium's (0,0)-relative coordinates, its "edge pixels only" rule (a flat canvas is then never perturbed) or `std::hash`.
* `measureText`: if kept, shift only by a seed-constant < 1e-5 and make DOM text width and canvas `measureText` agree to the same bound (T6).

### 2.2 WebGL / WebGPU (modules/webgl, modules/webgpu)

* Strings and params come from one profile row of `gpu-table.json`; the generator must emit renderer, vendor, the vendor-dependent numbers (MAX_VERTEX_UNIFORM_VECTORS 4095 NVIDIA vs 4096 Intel/AMD [SRC 13 captures]) and a WebGPU block with `device:""` and `description:""` [EMP; the ENGINE.md sample with a non-empty description contradicts the only first-hand capture].
* Patch point: `getParameter` for UNMASKED_VENDOR/RENDERER, then the numeric pnames listed in `Profile.webgl.params`. WebGL2 contexts and `OffscreenCanvas` in workers go through the same `WebGLRenderingContextBase`; verify `WebGL2RenderingContext` does not have its own override of the same pnames (fingerprint-chromium needed an extra edit in `webgl2_rendering_context_base.cc`).
* Claimed limits must never exceed what the host can really deliver (BotBrowser `--bot-webgl=min` rationale). All FL11 rows share 16384/32767, so any real FL11 host satisfies them.
* Timing: fingerprint-chromium adds a 16 us busy-wait to spoofed `UNMASKED_*` getParameter so it is not "free". A native hook that only swaps a cached string is a few ns; compare with vanilla (T22) and decide if a delay is warranted; if added use a deterministic spin, not a sleep, and never log.
* Rendering stays the host GPU's: a claimed GPU of another vendor than the host cannot change readPixels/timing results. Camoucat documents that results even split by CPU vendor (Intel vs AMD RCPPS/RSQRTPS tables). Residual risk to document in the UI: prefer GPU rows of the host's own vendor class (see section 5).

### 2.3 Audio (modules/webaudio)

* Multiplicative, constant, relative factor only: `x' = x * (1 + e)`, e seed-derived. This keeps exact zeros exact (CreepJS `hasFakeAudio`: oscillator at 0 Hz must render a buffer whose only value is 0), keeps `AnalyserNode` on silence at exactly -Infinity (CreepJS expects 1 unique value), and does not change how many distinct samples there are.
* The factor must be a pure function of (seed, absolute sample index or a constant), never of the read offset: `getChannelData` and `copyFromChannel(dest, ch, startInChannel)` must agree for any offset (CreepJS compares them; T7). Apply on the READ path once (idempotent guard: `getChannelData` returns the same live array each call, so do not multiply in place per call; either perturb a lazily created copy exposed once or keep a per-buffer "already applied" flag).
* **Conflict with ENGINE.md rule 5 (|delta| <= 1e-7 relative):** float32 has 2^-24 ~ 6e-8 relative spacing, so 1e-7 is 1-2 ULP and many samples would round back to the same float: the hash may not change at all. Recommend e in [1e-6, 1e-5] (Brave uses up to 1e-3). Needs an owner decision (open question 3).
* Do not jitter `sampleRate`, `baseLatency` or `outputLatency` (prior art does; it is a tell, T7).

### 2.4 ClientRects / Range / SVG geometry (core/dom, core/geometry)

* One constant (dx, dy) per profile (and per realm) in |d| <= 1e-4 px, same value in every API (`getBoundingClientRect`, `getClientRects`, `Range.*`), so `rect.right - rect.left === rect.width` still holds to 1e-9 and cross-API comparisons agree (T6). Do not exempt absolute-positioned elements (that exemption is itself a differential tell); instead keep |d| small enough that rounding-based probes (`Math.round`, `toFixed(3)`) behave like the unperturbed value for typical layout numbers.
* Integer APIs (`offsetLeft`, `scrollWidth`, `clientWidth`) must stay untouched.
* Text-layout noise (HarfBuzz advances) is what BotBrowser lists; it breaks the DOM-vs-canvas agreement and is NOT recommended.

### 2.5 Fonts (platform/fonts/win, modules/font_access)

* Allowlist mode: a family outside the list must behave exactly like an uninstalled family for ALL probes: `offsetWidth`-vs-fallback (FingerprintJS style, T17), `document.fonts.check`, `queryLocalFonts`, and canvas `font=` fallback. Work at `FontCache::GetFontPlatformData`/family lookup (single funnel), not in the DOM.
* Never hide generics, `system-ui` or the hard fallbacks (`Arial`, `Times New Roman`, `Courier New`, `Segoe UI`, `Microsoft Sans Serif`): fingerprint-chromium keeps a basic list for this reason.
* The allowlist must be a SUBSET of the real install of the claimed OS (`fonts-windows.json`) AND of what the host really has: an allowlisted family the host lacks falls back and measures like a missing font (a tell); a missing-from-OS family the host has is exactly what the allowlist hides. The generator should intersect with the host's installed families at profile creation.
* Win10 vs Win11 differ by exactly 4 base families in the Microsoft tables (Cascadia Code, Cascadia Mono, Segoe Fluent Icons, Segoe UI Variable): a Win10 claim must hide these even on a Win11 host.

### 2.6 navigator / UA / UA-CH (core/frame/navigator*, modules/ua, components/embedder_support)

* One source for UA string, brands, full version list, platform/platformVersion/architecture/bitness/wow64/model, `navigator.platform`, headers `User-Agent` and `sec-ch-ua*`, in Window AND `WorkerNavigator` and the network stack (T8, T9, T10). CreepJS and others compare worker vs window `userAgent`, `platform`, `hardwareConcurrency`, `deviceMemory`, `language(s)`, UA-CH high entropy values, timezone offset and locale.
* A non-Google-branded Chromium build has no "Google Chrome" brand: profiles must always set `brands` and `full_version_list` (ENGINE.md schema does).
* platformVersion: Windows 10 reports `10.0.0`..`<13`, Windows 11 `>=13.0.0` (research/03 shows `19.0.0` on this Win11 host); UA string says "Windows NT 10.0" for both. The generator must keep UA-CH platformVersion consistent with the claimed fonts column (Win10 vs Win11) and with GPU/driver era.
* **deviceMemory facts [TREE third_party/blink/common/device_memory/approximated_device_memory.cc]**: the value is the nearest power of two in GB and, on desktop, clamped to [2, 32] (Android [1, 8]). So valid desktop values are 2,4,8,16,32. The comment in `bb_profile.h` ("0.25, 0.5, 1, 2, 4, 8") and research/03 ("8 max") are outdated for tag 159. `device_memory_gb` should be validated against {2,4,8,16,32}; values above the host's real class are not detectable by JS alone but must stay consistent with GPU class (a UHD 620 with 32 GB and hwc 24 is odd).
* hardwareConcurrency must be <= the host's real logical processors: sites can run N parallel workers and measure speed-up (BotBrowser pins worker CPU affinity for this reason). The generator should pick from {4,6,8,12,16} and <= real.
* `max_touch_points` 0 on a desktop profile must also make `'ontouchstart' in window` false and `(pointer: fine)` true (T18).

### 2.7 Screen / window (core/frame/screen.cc, window)

* Detectors check `screen.*` against `matchMedia('(device-width:Wpx) and (device-height:Hpx)')`, `matchMedia('(resolution:Ndppx)')` vs `devicePixelRatio`, avail <= screen, outer >= inner, taskbar-sized difference [SRC creepjs src/screen/index.ts]. The schema only overrides `screen.*`; **it has no `devicePixelRatio`, `outerWidth/innerWidth`, `screenX/Y`, or media-query hooks**, so a profile whose `screen.width` differs from the host's real CSS-pixel screen produces mismatches (open question 5). Safest: keep `screen` equal to the host's real values unless the same patch also drives the CSS media features and DPR.
* Windows 10/11 laptop reality: 1920x1080 panel at 125% = `screen` 1536x864, DPR 1.25 (research/03 [EMP]).

### 2.8 Timezone (core/timezone/timezone_controller.cc) [TREE, lines read]

* The single funnel is `TimeZoneController::SetIcuTimeZoneAndNotifyV8(const String&)`: it calls `icu::TimeZone::adoptDefault`, then notifies main-thread isolates (`ForEachMainThreadIsolate(&NotifyTimezoneChangeToV8)`, which calls `isolate->DateTimeConfigurationChangeNotification()`) and every worker via `WorkerThread::CallOnAllWorkerThreads(&NotifyTimezoneChangeOnWorkerThread)`. Host zone changes arrive through the mojo `TimeZoneMonitor` -> `OnTimeZoneChange` -> `SetIcuTimeZoneAndNotifyV8` unless an override exists.
* Recommended hook: substitute the profile zone INSIDE `SetIcuTimeZoneAndNotifyV8` (so the host monitor can never overwrite it), AND call it once early (constructor or `Init()`; the controller ctor runs on first `instance()`), because the first host `OnTimeZoneChange` arrives asynchronously and scripts could run before it. fingerprint-chromium patched three sites (ctor, GetTimezoneId, ChangeTimeZoneOverride); one funnel is less fragile.
* CreepJS builds a historic-offset table (year 1113 LMT, 1900, ...) and decrypts the "real" zone by matching offsets across all IANA cities [SRC creepjs src/timezone/index.ts]: only a real ICU default zone passes; label-only overrides fail (T11).
* Also forward the zone to the network/utility processes only if something page-visible uses it; Accept-Language and `Date` HTTP headers are unaffected.

### 2.9 Locale / languages

* `navigator.languages` (profile list), `navigator.language` (first), `Accept-Language` (q-values 0.9, 0.8, ... generated from the same list), `Intl` default locale (research/03 [EMP]: `Intl...locale` is the UI language, e.g. `de` for a `de-DE` profile) must agree in the base language; workers too (T12, T9).

## 3. Detection side: what spoof detectors test and what that means for us

Sources: CreepJS src/lies, canvas, audio, webgl, worker, screen, timezone, domrect, resistance, trash [SRC raw.githubusercontent.com/abrahamjuliot/creepjs/master/src/*]; research/03 section 7 (secondary descriptions of Pixelscan/BrowserScan); FingerprintJS and BrowserLeaks details are [KNOW].

| # | Check (who) | Exactly what it does | Consequence for a NATIVE engine |
|---|---|---|---|
| D1 | CreepJS `lies`: `failed toString`, own-keys, descriptors | `Function.prototype.toString.call(fn)` must match `function name() { [native code] }` / `function get name() ...`; `Reflect.ownKeys(fn)` must be exactly `length,name`; no own `arguments/caller/prototype/toString`; `fn.hasOwnProperty('toString')` false | Passes for free if we patch C++ and never wrap (ENGINE.md rule 4). T16 |
| D2 | CreepJS proxy probes | `Object.create(fn).toString()`, `setPrototypeOf` cycles, `new fn()`/`class extends fn` TypeErrors, "illegal invocation" via `Object.getOwnPropertyDescriptor(proto,name).get.call({})` | Native: pass. T16 |
| D3 | Canvas pixel round trip (CreepJS `getPixelMods`, from arkenfox canvasnoise) | 8x8 canvas filled with random colours via `fillRect`, each pixel read with `getImageData(x,y,1,1)`, rewritten to a second canvas at the SAME x,y, read again; any difference in r/g/b/a = "noise present" | Projection noise (section 2.1) reports 0 differences; content-keyed or additive noise fails. T2 |
| D4 | Canvas repeat/path consistency (FingerprintJS renders twice and discards unstable canvases [KNOW]; CreepJS compares `toDataURL` vs rendering) | repeated reads must be byte-identical; `getImageData` vs `toDataURL`/`toBlob` decode must agree | Deterministic function of (seed, x, y, channel). T1 |
| D5 | Audio traps (CreepJS audio) | 0 Hz oscillator in OfflineAudioContext(1,100,44100) must render only `0`; silent analyser `getFloatFrequencyData` must give a single value (-Infinity); `getChannelData` vs `copyFromChannel` (also at random start offsets) must match; "all samples unique" is trashed | Multiplicative constant noise only (section 2.3). T7 |
| D6 | `getParameter` / extension lies + GPU plausibility | CreepJS reads ~40 params, shader precisions, extension list; `getWebGLRendererConfidence` parses `ANGLE (vendor, adapter (0x..) Direct3D11 ..., D3D11)` and flags broken structure; research/03 notes it also compares WebGL renderer vs WebGPU adapter | Use gpu-table.json rows only; vendor token must equal WebGPU vendor. T14/T15 |
| D7 | Worker vs window | Worker computes UA, UA-CH high entropy, platform, hwc, deviceMemory, language(s), timezone offset/IANA zone, locale and an OffscreenCanvas WebGL renderer, then compares with the main thread [SRC creepjs src/worker/index.ts] | One source, process-wide switch (rule 3). T9 |
| D8 | UA vs UA-CH vs `navigator.platform` vs headers | Echo server compares `User-Agent`, `sec-ch-ua*`, `Accept-Language` with JS values; brands major vs UA major; platform vs platformVersion vs UA token | Same function feeds network stack and JS. T8 |
| D9 | Screen coherence (CreepJS screen) | `matchMedia(device-width/height)` vs `screen`, `resolution` vs DPR, avail vs screen ("no taskbar" flag), orientation, touch vs `ontouchstart` | section 2.7. T13 |
| D10 | Timezone | `Date.getTimezoneOffset` vs `Intl` zone, historic offsets, locale resolution; plus IP-geo vs tz (Pixelscan/BrowserScan, secondary) | Real ICU default. T11 |
| D11 | Fonts | FingerprintJS-style width probes against 3 generics over a ~50-500 name list; OS inference from the visible set; emoji set via DOMRect (CreepJS domrect) | allowlist = uninstalled behaviour. T17 |
| D12 | Resistance fingerprint (CreepJS `resistance`) | recognises Brave (modes), Tor/Firefox RFP (feature probing), CanvasBlocker, JShelter by their behaviour/lies | A clean native noise should not match these; keep noise tiny, no API removal |
| D13 | Headless/automation (CreepJS headless, rebrowser, sannysoft) | `navigator.webdriver`, `HeadlessChrome` UA, CDP side effects | Out of scope (no automation), keep `webdriver === false` (T18) |
| D14 | Hardware plausibility (incolumitas-style [SRC research/03]) | worker parallel speed-up vs hwc, shader timing vs claimed GPU, `performance.now` granularity, JS heap limit vs deviceMemory, storage quota | hwc <= host cores; GPU class near host (open question 4) |
| D15 | Stack depth / error-message shape (BotBrowser lists it as a control) | recursion depth and `Error.stack` format differ per engine/OS/memory | Native engine = unchanged, nothing to do; do not touch V8 flags |

## 4. Consistency rules for the Rust profile generator (derived)

R1 GPU row from `gpu-table.json` -> `webgl.vendor/renderer/params` and `webgpu.*` come from the SAME row. R2 `ua.platform_version` (Win10 < 13 <= Win11) <-> font column <-> GPU era (Iris Xe/Arc/RDNA3 only on 11-era hosts is fine on both, but Gen7 era on Win11 is odd). R3 hwc <= host logical CPUs, deviceMemory in {2,4,8,16,32}. R4 languages <-> Accept-Language <-> timezone/country (proxy geo). R5 screen = host real values unless DPR/media-query hooks exist. R6 fonts = intersection(host installed, claimed OS column, optional Office set). R7 Chrome major in UA = engine major. R8 never include fonts the claimed OS lacks (Win10 claim must not list Cascadia/Segoe UI Variable).

## 5. Residual risks to document (cannot be fixed by native string/noise patches)

* A claimed GPU of a different vendor than the host's: canvas/WebGL rasterisation, shader timing and WebGPU limits still come from the host GPU. Camoucat's own README states the rendered pixels must "agree with" the claimed GPU and that even Intel vs AMD CPUs render some blend modes differently [SRC camoufox README rows 462, 478]. Recommendation: default profiles claim a GPU of the host's own vendor class; offer "cross-vendor" only with a visible warning.
* Anything tied to the real network identity (IP, TLS/JA4, HTTP/2) is outside the engine (research/03 sections 8-9).
* Server-side correlation of two profiles that run simultaneously from one IP.

## 6. Open questions / conflicts to resolve (also returned in the structured result)

1. `bb_profile.h` comment and research/03 say deviceMemory max 8; tag 159 clamps desktop to [2,32] [TREE]. `device_memory_gb` (int) is fine, but validation set must be {2,4,8,16,32}.
2. ENGINE.md sample `webgpu.description` non-empty vs [EMP] empty. Use `""`.
3. ENGINE.md rule 5 audio bound 1e-7 relative is ~1 float32 ULP: may be a no-op. Proposed 1e-6..1e-5; also require multiplicative-only.
4. GPU class vs host (section 5) is a product decision.
5. No schema keys for `devicePixelRatio`, window metrics, `Accept-Language` q-values (derived), `hardware_concurrency` worker pinning.
6. `Hash32` must be an explicit portable function (not `std::hash`); per-pixel hot loop needs a fast path (precompute per-row constants) because it runs over every returned pixel.
7. Timezone: single funnel recommended in 2.8.

## 7. ACCEPTANCE TEST LIST (local only)

Harness: serve this directory with the echo server (T0) on `http://localhost:8765/` and `http://127.0.0.1:8765/`; `bbtest.html` loads `fp.js` (T10) and runs the snippets below inside an `async` function after the prelude. Launch the built browser once per profile with `--bb-profile=<b64url(JSON)>`; paste the same JSON into `PROFILE`. Seed S = `3141592653` (ENGINE.md example). Expected values are properties (determinism, bounds, equality across surfaces); the exact canvas/audio/rect digests for S are recorded on the first successful run (T20) and then pinned as golden values. **Run every test first in the same binary WITHOUT the switch (vanilla baseline) and treat "patched differs from vanilla in relation X" as the failure**, because a few relations (GPU vs CPU canvas, OffscreenCanvas vs main) can differ in vanilla too.

Prelude P (shared, not counted):
```js
const hb=u8=>{let h=2166136261;for(let i=0;i<u8.length;i++){h^=u8[i];h=Math.imul(h,16777619)>>>0}return h.toString(16).padStart(8,'0')};
const R=(name,pass,detail)=>{(window.__r=window.__r||[]).push({name,pass,detail});console.log(pass?'PASS':'FAIL',name,detail??'')};
const PROFILE={/* same JSON as --bb-profile */};
```

**T0 echo server (node bb-echo.js; also serves sw.js, child.html, fp.js, bbtest.html from cwd)**
```js
const http=require('http'),fs=require('fs'),path=require('path');
http.createServer((q,s)=>{
 const u=q.url.split('?')[0];
 if(u==='/echo'){s.setHeader('content-type','application/json');
  s.setHeader('accept-ch','sec-ch-ua-full-version-list,sec-ch-ua-platform-version,sec-ch-ua-arch,sec-ch-ua-bitness,sec-ch-ua-model,sec-ch-ua-wow64');
  return s.end(JSON.stringify(q.headers));}
 const f=path.join(process.cwd(),u==='/'?'bbtest.html':path.basename(u));
 fs.readFile(f,(e,d)=>{if(e){s.statusCode=404;return s.end()}
  s.setHeader('content-type',f.endsWith('.js')?'text/javascript':'text/html');s.end(d)})
}).listen(8765,'127.0.0.1');
```

**T1 canvas: repeat, path agreement, projection property**
```js
const mk=o=>{const c=document.createElement('canvas');c.width=200;c.height=60;const x=c.getContext('2d',o);
 x.fillStyle='#fff';x.fillRect(0,0,200,60);x.fillStyle='#f60';x.fillRect(10,10,80,30);x.font='16px Arial';
 x.fillStyle='#069';x.fillText('bbchromium 0123 é中',12,40);x.fillStyle='rgba(102,204,0,.7)';
 x.beginPath();x.arc(60,25,20,0,7);x.fill();return c};
const A=mk(),x=A.getContext('2d');
const g1=hb(x.getImageData(0,0,200,60).data),g2=hb(x.getImageData(0,0,200,60).data);
const d1=A.toDataURL(),d2=A.toDataURL();
const blob=await new Promise(r=>A.toBlob(r));
const dec=async src=>{const i=new Image();i.src=src;await i.decode();const c=document.createElement('canvas');
 c.width=200;c.height=60;const y=c.getContext('2d');y.drawImage(i,0,0);return hb(y.getImageData(0,0,200,60).data)};
const viaUrl=await dec(d1),viaBlob=await dec(URL.createObjectURL(blob));
R('canvas.repeat',g1===g2&&d1===d2);
R('canvas.urlEqualsBlob',viaUrl===viaBlob);
R('canvas.projection(getImageData==decode(toDataURL))',g1===viaUrl,{g1,viaUrl}); // opaque scene => lossless PNG
R('canvas.cpuEqualsGpuPath',hb(mk({willReadFrequently:true}).getContext('2d').getImageData(0,0,200,60).data)===g1);
const oc=new OffscreenCanvas(200,60);oc.getContext('2d').drawImage(A,0,0);
R('canvas.offscreenReadMatches',hb(oc.getContext('2d').getImageData(0,0,200,60).data)===g1);
```
Expected: all PASS for any seed; in the patched run `g1` differs from the vanilla `g1` iff `PROFILE.canvas.noise===1`.

**T2 round-trip idempotence (CreepJS `getPixelMods`)**
```js
const n=16,A=document.createElement('canvas'),B=document.createElement('canvas');
A.width=A.height=B.width=B.height=n;
const a=A.getContext('2d',{willReadFrequently:true}),b=B.getContext('2d',{willReadFrequently:true});
let s=12345;const rnd=()=>((s=(Math.imul(s,1103515245)+12345)>>>0)>>>8)%256;
for(let y=0;y<n;y++)for(let x=0;x<n;x++){a.fillStyle=`rgb(${rnd()},${rnd()},${rnd()})`;a.fillRect(x,y,1,1)}
let bad=0;
for(let y=0;y<n;y++)for(let x=0;x<n;x++){const p=a.getImageData(x,y,1,1).data;
 b.fillStyle=`rgba(${p[0]},${p[1]},${p[2]},${p[3]})`;b.fillRect(x,y,1,1);
 const q=b.getImageData(x,y,1,1).data;if(p[0]!==q[0]||p[1]!==q[1]||p[2]!==q[2]||p[3]!==q[3])bad++}
R('canvas.roundTripIdempotent',bad===0,{bad});
```
Expected: `bad===0` (CreepJS then shows no "pixel modifications").

**T3 bounds on a flat colour, tiny image, transparent canvas**
```js
const flat=(w,h)=>{const c=document.createElement('canvas');c.width=w;c.height=h;const x=c.getContext('2d');
 x.fillStyle='rgb(51,102,153)';x.fillRect(0,0,w,h);return x.getImageData(0,0,w,h).data};
const d=flat(64,64);let chg=0,maxd=0,aBad=0;
for(let i=0;i<d.length;i+=4){[51,102,153].forEach((v,k)=>{const e=Math.abs(d[i+k]-v);if(e)chg++;maxd=Math.max(maxd,e)});if(d[i+3]!==255)aBad++}
const frac=chg/(64*64*3),t=flat(3,3);
const z=document.createElement('canvas');z.width=z.height=64;
R('canvas.flatBounds',maxd<=1&&aBad===0&&frac<=0.094,{maxd,aBad,frac});
R('canvas.noiseActive',PROFILE.canvas.noise===1?chg>0:chg===0,{chg});
R('canvas.tinyFlatUntouched',[...t].every((v,i)=>v===[51,102,153,255][i%4]));
R('canvas.transparentUntouched',z.getContext('2d').getImageData(0,0,64,64).data.every(v=>v===0));
```
Expected (seed S, noise 1): `maxd<=1`, `0<frac<=1/16`, tiny and transparent untouched.

**T4 sub-rect reads equal the matching region of the full read**
```js
const c=document.createElement('canvas');c.width=120;c.height=80;const x=c.getContext('2d');
const g=x.createLinearGradient(0,0,120,80);g.addColorStop(0,'#123456');g.addColorStop(1,'#fedcba');
x.fillStyle=g;x.fillRect(0,0,120,80);x.fillStyle='#fff';x.fillText('sub-rect',5,40);
const full=x.getImageData(0,0,120,80).data;let bad=0;
for(const [sx,sy,w,h] of [[37,11,5,5],[0,0,1,1],[119,79,1,1],[60,40,30,20]]){
 const s=x.getImageData(sx,sy,w,h).data;
 for(let j=0;j<h;j++)for(let i=0;i<w;i++)for(let k=0;k<4;k++)
  if(s[(j*w+i)*4+k]!==full[((sy+j)*120+sx+i)*4+k])bad++}
R('canvas.subrectConsistent',bad===0,{bad});
```
Expected: `bad===0` (fails on fingerprint-chromium-style window-relative coordinates).

**T5 WebGL readPixels stable, bounded, consistent with 2d path**
```js
const c=document.createElement('canvas');c.width=c.height=32;
const gl=c.getContext('webgl',{preserveDrawingBuffer:true});
gl.clearColor(0.2,0.4,0.6,1);gl.clear(gl.COLOR_BUFFER_BIT);
const rd=()=>{const a=new Uint8Array(32*32*4);gl.readPixels(0,0,32,32,gl.RGBA,gl.UNSIGNED_BYTE,a);return a};
const a=rd(),b=rd();let maxd=0;
for(let i=0;i<a.length;i+=4)[51,102,153].forEach((v,k)=>maxd=Math.max(maxd,Math.abs(a[i+k]-v)));
const t=document.createElement('canvas');t.width=t.height=32;const x=t.getContext('2d');x.drawImage(c,0,0);
R('webgl.readPixelsStable',hb(a)===hb(b)&&maxd<=1,{maxd});
R('webgl.readPixelsVs2dPath',hb(a)===hb(x.getImageData(0,0,32,32).data),'compare with vanilla relation');
```
Expected: stable and <=1; the 2d-path equality must equal the vanilla result.

**T6 ClientRects / Range / text metrics: determinism, bound, cross-API, DOM vs canvas**
```js
const s=document.createElement('span');
s.style.cssText='position:absolute;left:10px;top:20px;font:16px Arial;white-space:nowrap';
s.textContent='mmmmmmmmmmlli';document.body.append(s);
const r1=s.getBoundingClientRect(),r2=s.getClientRects()[0],rg=document.createRange();
rg.selectNodeContents(s);const r3=rg.getBoundingClientRect(),r4=rg.getClientRects()[0];
const cx=document.createElement('canvas').getContext('2d');cx.font='16px Arial';
const w=cx.measureText(s.textContent).width;
R('rects.deterministic',JSON.stringify(s.getBoundingClientRect())===JSON.stringify(r1));
R('rects.crossApi',[r2,r3,r4].every(r=>r.x===r1.x&&r.y===r1.y&&r.width===r1.width&&r.height===r1.height));
R('rects.magnitude',Math.abs(r1.x-10)<=1e-4&&Math.abs(r1.y-20)<=1e-4,{x:r1.x,y:r1.y});
R('rects.edgesConsistent',Math.abs(r1.right-r1.left-r1.width)<1e-9&&Math.abs(r1.bottom-r1.top-r1.height)<1e-9);
R('rects.domVsCanvasWidth',Math.abs(r1.width-w)<0.02,{dom:r1.width,canvas:w});
R('rects.integerApisUntouched',s.offsetLeft===10&&s.offsetTop===20);
```
Expected: all PASS; with rects.noise 1 and seed S, `r1.x-10` is a fixed non-zero value (record in T20).

**T7 audio: determinism, path agreement, silence, exact sampleRate**
```js
const render=async()=>{const c=new OfflineAudioContext(1,5000,44100),o=c.createOscillator();
 o.type='triangle';o.frequency.value=10000;const k=c.createDynamicsCompressor();
 [['threshold',-50],['knee',40],['ratio',12],['attack',0],['release',.25]].forEach(([n,v])=>k[n].value=v);
 o.connect(k);k.connect(c.destination);o.start(0);return c.startRendering()};
const sum=a=>{let s=0;for(let i=4500;i<5000;i++)s+=Math.abs(a[i]);return s};
const b=await render(),b2=await render(),ch=b.getChannelData(0);
const s1=sum(ch),s2=sum(b.getChannelData(0));
const cp=new Float32Array(5000);b.copyFromChannel(cp,0);const cq=new Float32Array(100);b.copyFromChannel(cq,0,4500);
R('audio.repeatRender',s1===sum(b2.getChannelData(0)),s1);
R('audio.getTwiceNotCompounded',s1===s2);
R('audio.copyEqualsGet',cp.every((v,i)=>v===ch[i])&&cq.every((v,i)=>v===ch[4500+i]));
R('audio.sampleRateExact',new OfflineAudioContext(1,100,44100).sampleRate===44100);
const z=new OfflineAudioContext(1,100,44100),zo=z.createOscillator();zo.frequency.value=0;zo.start(0);
R('audio.silenceStaysZero',[...new Set((await z.startRendering()).getChannelData(0))].join()==='0');
const an=new OfflineAudioContext(1,100,44100).createAnalyser(),fd=new Float32Array(an.frequencyBinCount);
an.getFloatFrequencyData(fd);R('audio.silentAnalyserMinusInf',new Set(fd).size===1&&fd[0]===-Infinity);
R('audio.notAllUnique',new Set(ch).size<5000);console.log('audioSum',s1);
```
Expected: all PASS. `audioSum` equals vanilla when `audio.noise===0`; otherwise differs from vanilla by a relative amount within the agreed bound (section 2.3) and is identical across restarts for seed S.

**T8 headers vs JS (UA, UA-CH, Accept-Language)**
```js
await fetch('/echo');const e=await (await fetch('/echo')).json();      // 2nd request carries the hints
const ua=navigator.userAgent,u=navigator.userAgentData,P=PROFILE.ua;
const hi=await u.getHighEntropyValues(['platform','platformVersion','architecture','bitness','model','wow64','fullVersionList']);
const major=/Chrome\/(\d+)/.exec(ua)[1],q=s=>`"${s}"`;
R('hdr.userAgent',e['user-agent']===ua&&(!P.string||ua===P.string));
R('hdr.acceptLanguage',e['accept-language'].split(',').map(x=>x.split(';')[0].trim()).join()===navigator.languages.join(),e['accept-language']);
R('uach.brandsMajor',u.brands.some(b=>b.brand==='Chromium'&&b.version===major)&&e['sec-ch-ua'].includes(`"Chromium";v="${major}"`));
R('uach.platform',hi.platform===(P.platform||'Windows')&&e['sec-ch-ua-platform']===q(hi.platform)&&navigator.platform===(P.nav_platform||'Win32'));
R('uach.platformVersion',e['sec-ch-ua-platform-version']===q(hi.platformVersion)&&(!P.platform_version||hi.platformVersion===P.platform_version));
R('uach.fullVersionList',e['sec-ch-ua-full-version-list']===hi.fullVersionList.map(b=>`"${b.brand}";v="${b.version}"`).join(', '));
R('uach.archBitnessMobile',e['sec-ch-ua-arch']===q(hi.architecture)&&e['sec-ch-ua-bitness']===q(hi.bitness)&&e['sec-ch-ua-mobile']===(u.mobile?'?1':'?0'));
```
Expected: all PASS and every `P.*` field present equals the observed value.

**T9 dedicated + shared worker parity**
```js
const probe=`(async()=>{const n=navigator,i=Intl.DateTimeFormat().resolvedOptions(),o={ua:n.userAgent,pl:n.platform,
 hc:n.hardwareConcurrency,dm:n.deviceMemory,lang:n.languages.join(),tz:i.timeZone,loc:i.locale,
 off:[new Date(2024,0,15).getTimezoneOffset(),new Date(2024,6,15).getTimezoneOffset()],
 br:JSON.stringify(n.userAgentData.brands),
 hi:JSON.stringify(await n.userAgentData.getHighEntropyValues(['platform','platformVersion','architecture','bitness']))};
 try{const g=new OffscreenCanvas(8,8).getContext('webgl'),e=g.getExtension('WEBGL_debug_renderer_info');
  o.gl=[g.getParameter(e.UNMASKED_VENDOR_WEBGL),g.getParameter(e.UNMASKED_RENDERER_WEBGL),g.getParameter(g.MAX_TEXTURE_SIZE)].join('|')}catch(x){o.gl='ERR'}
 return o})()`;
const m=await eval(probe);
const w=new Worker(URL.createObjectURL(new Blob(['postMessage(await '+probe+')'])),{type:'module'});
const wo=await new Promise(r=>w.onmessage=e=>r(e.data));
const sw=new SharedWorker(URL.createObjectURL(new Blob(['onconnect=async e=>{e.ports[0].postMessage(await '+probe+')}'])));
const so=await new Promise(r=>{sw.port.onmessage=e=>r(e.data);sw.port.start()});
for(const k of Object.keys(m))R('worker.'+k,m[k]+''===wo[k]+''&&m[k]+''===so[k]+'',{main:m[k],ded:wo[k],shared:so[k]});
```
Expected: every key equal in main, dedicated and shared worker (and equal to the profile values).

**T9b service worker parity (needs sw.js next to bbtest.html)**
```js
// sw.js
self.addEventListener('install',()=>self.skipWaiting());
self.addEventListener('activate',e=>e.waitUntil(clients.claim()));
self.addEventListener('fetch',e=>{if(new URL(e.request.url).pathname==='/sw-probe')e.respondWith(new Response(JSON.stringify({
 ua:navigator.userAgent,hc:navigator.hardwareConcurrency,dm:navigator.deviceMemory,lang:navigator.languages.join(),
 pl:navigator.platform,tz:Intl.DateTimeFormat().resolvedOptions().timeZone,off:new Date(2024,6,15).getTimezoneOffset()})))});
// page
const reg=await navigator.serviceWorker.register('/sw.js');await navigator.serviceWorker.ready;
if(!navigator.serviceWorker.controller)await new Promise(r=>navigator.serviceWorker.addEventListener('controllerchange',r));
const s=await (await fetch('/sw-probe')).json();
R('sw.parity',s.ua===navigator.userAgent&&s.hc===navigator.hardwareConcurrency&&s.dm===navigator.deviceMemory&&
 s.lang===navigator.languages.join()&&s.pl===navigator.platform&&
 s.tz===Intl.DateTimeFormat().resolvedOptions().timeZone&&s.off===new Date(2024,6,15).getTimezoneOffset(),s);
await reg.unregister();
```
Expected: PASS (this is where the switch forwarding to the service-worker process matters).

**T10 iframe parity: srcdoc, same-origin, cross-site (OOPIF)**
```js
// fp.js (served): window.bbfp=()=>{const n=navigator,g=document.createElement('canvas').getContext('webgl'),
//  e=g.getExtension('WEBGL_debug_renderer_info'),c=document.createElement('canvas');c.width=c.height=24;
//  const x=c.getContext('2d');x.fillStyle='#369';x.fillRect(0,0,24,24);x.fillStyle='#fc0';x.font='14px Arial';x.fillText('Hi!',2,16);
//  return{ua:n.userAgent,hc:n.hardwareConcurrency,dm:n.deviceMemory,lang:n.languages.join(),pl:n.platform,
//   tz:Intl.DateTimeFormat().resolvedOptions().timeZone,scr:[screen.width,screen.height,screen.colorDepth].join('x'),
//   gl:g.getParameter(e.UNMASKED_RENDERER_WEBGL),cv:c.toDataURL().slice(-64)}};
// child.html (served): <script src="/fp.js"></script><script>parent.postMessage(JSON.stringify(bbfp()),'*')</script>
const me=JSON.stringify(bbfp());
const other='http://'+(location.hostname==='localhost'?'127.0.0.1':'localhost')+':'+location.port;
for(const origin of [location.origin,other]){
 const f=document.createElement('iframe');f.src=origin+'/child.html';document.body.append(f);
 const got=await new Promise(r=>addEventListener('message',e=>{if(e.source===f.contentWindow)r(e.data)}));
 R('iframe.'+origin,got===me,got===me?'':{me,got})}
const f2=document.createElement('iframe');
f2.srcdoc='<script>parent.postMessage(JSON.stringify(parent.bbfp()),"*")<\/script>';document.body.append(f2);
const got2=await new Promise(r=>addEventListener('message',e=>{if(e.source===f2.contentWindow)r(e.data)}));
R('iframe.srcdoc',got2===me);
```
Expected: three PASS (the other-site iframe is a separate renderer process under Site Isolation: proves the switch reaches every renderer).

**T11 timezone**
```js
const tz=PROFILE.timezone;
const dtf=new Intl.DateTimeFormat('en-US',{timeZone:tz,hourCycle:'h23',year:'numeric',month:'numeric',day:'numeric',hour:'numeric',minute:'numeric',second:'numeric'});
const viaIntl=ms=>{const p=Object.fromEntries(dtf.formatToParts(ms).map(x=>[x.type,x.value]));
 return Date.UTC(p.year,p.month-1,p.day,p.hour,p.minute,p.second)-Math.floor(ms/1000)*1000};
const probes=[Date.UTC(2024,0,15,12),Date.UTC(2024,6,15,12),Date.UTC(1990,5,1),Date.UTC(1900,0,1),Date.UTC(1113,6,1)];
const ro=Intl.DateTimeFormat().resolvedOptions().timeZone;
R('tz.resolved',ro===tz,ro);
R('tz.dateMatchesIcu(incl. 1113 LMT)',probes.every(ms=>Math.abs(-new Date(ms).getTimezoneOffset()*60000-viaIntl(ms))<=1000),
 probes.map(ms=>[-new Date(ms).getTimezoneOffset(),viaIntl(ms)/60000]));
R('tz.toStringZoneName',/\(.+\)$/.test(new Date(Date.UTC(2024,6,15)).toString()),new Date(Date.UTC(2024,6,15)).toString());
const d=new Date(2024,6,15,12,0,0);
R('tz.localRoundTrip',d.getHours()===12&&d.getTime()===Date.UTC(2024,6,15,12)-viaIntl(Date.UTC(2024,6,15,12)));
R('tz.toLocaleStringZone',new Date(Date.UTC(2024,0,15,12)).toLocaleString('en-US',{timeZoneName:'short'})!=='');
```
Expected for `Europe/Berlin`: offsets -60 (Jan) / -120 (Jul); year 1113 offset = LMT (about -53.47 min east, i.e. `getTimezoneOffset()` ~ -53.4667); all equal the Intl-derived values.

**T12 language / locale**
```js
const L=PROFILE.navigator.languages,base=s=>s.split('-')[0];
R('lang.languages',navigator.languages.join()===L.join(),navigator.languages);
R('lang.language',navigator.language===L[0]);
R('lang.intlDateTime',base(Intl.DateTimeFormat().resolvedOptions().locale)===base(L[0]),Intl.DateTimeFormat().resolvedOptions().locale);
R('lang.intlNumber',base(new Intl.NumberFormat().resolvedOptions().locale)===base(L[0]));
console.log('informational: toLocaleDateString default vs profile locale',new Date(Date.UTC(2024,0,15,12)).toLocaleDateString(undefined,{timeZone:'UTC'}));
```
Expected: first four PASS; Accept-Language equality is in T8.

**T13 screen / window coherence**
```js
const s=PROFILE.screen,mm=q=>matchMedia(q).matches;
R('screen.values',screen.width===s.width&&screen.height===s.height&&screen.availWidth===s.avail_width&&
 screen.availHeight===s.avail_height&&screen.colorDepth===s.color_depth&&screen.pixelDepth===s.pixel_depth,
 [screen.width,screen.height,screen.availWidth,screen.availHeight,screen.colorDepth]);
R('screen.mediaQueryMatches',mm(`(device-width:${screen.width}px) and (device-height:${screen.height}px)`));
R('screen.resolutionMatchesDpr',mm(`(resolution:${devicePixelRatio}dppx)`),devicePixelRatio);
R('screen.availWithin',screen.availWidth<=screen.width&&screen.availHeight<=screen.height);
R('screen.windowWithin',innerWidth<=outerWidth&&innerHeight<=outerHeight&&outerWidth<=screen.width+16);
R('screen.depthEqual',screen.colorDepth===screen.pixelDepth&&mm('(min-color:8)'));
R('screen.orientation',screen.orientation.type.startsWith(screen.width>=screen.height?'landscape':'portrait'));
R('screen.widthTimesDprIsPhysicalInt',Number.isInteger(Math.round(screen.width*devicePixelRatio*1000)/1000));
```
Expected: PASS. `screen.mediaQueryMatches` is the one that fails if only `screen.width` is overridden (open question 5).

**T14 WebGL strings and params vs profile (WebGL1, WebGL2)**
```js
const W=PROFILE.webgl;
for(const t of ['webgl','webgl2']){const gl=document.createElement('canvas').getContext(t),e=gl.getExtension('WEBGL_debug_renderer_info');
 const v=gl.getParameter(e.UNMASKED_VENDOR_WEBGL),r=gl.getParameter(e.UNMASKED_RENDERER_WEBGL);
 R(t+'.unmasked',v===W.vendor&&r===W.renderer,{v,r});
 R(t+'.masked',gl.getParameter(gl.VENDOR)==='WebKit'&&gl.getParameter(gl.RENDERER)==='WebKit WebGL');
 R(t+'.rendererShape',/^ANGLE \((Intel|NVIDIA|AMD), .+ \(0x[0-9A-F]{8}\) Direct3D11 vs_5_0 ps_5_0, D3D11\)$/.test(r)&&v==='Google Inc. ('+r.slice(7,r.indexOf(',')) +')');
 for(const [k,want] of Object.entries(W.params||{})){if(!(k in gl))continue;const g=gl.getParameter(gl[k]);
  R(t+'.'+k,[].concat(g.length?Array.from(g):g).join()===[].concat(want).join(),{got:g,want})}}
const g1=document.createElement('canvas').getContext('webgl');
R('webgl.limitsOrdered',g1.getParameter(g1.MAX_RENDERBUFFER_SIZE)<=g1.getParameter(g1.MAX_TEXTURE_SIZE)&&
 g1.getParameter(g1.MAX_VIEWPORT_DIMS)[0]>=g1.getParameter(g1.MAX_TEXTURE_SIZE));
```
Expected: all PASS; for non-profiled params the value equals the host's real value (and, for FL11 hosts, the common limits in `gpu-table.json`).

**T15 WebGPU vs WebGL vs worker**
```js
const A=await navigator.gpu.requestAdapter(),i=A.info,W=PROFILE.webgpu;
R('gpu.info',i.vendor===W.vendor&&i.architecture===W.architecture&&i.device===(W.device??'')&&i.description===(W.description??''),
 {vendor:i.vendor,arch:i.architecture,device:i.device,desc:i.description});
const gl=document.createElement('canvas').getContext('webgl'),r=gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
R('gpu.vendorMatchesWebGL',r.toLowerCase().startsWith('angle ('+i.vendor));
R('gpu.deviceDescriptionEmpty',i.device===''&&i.description==='');
const w=new Worker(URL.createObjectURL(new Blob(['(async()=>{const a=await navigator.gpu.requestAdapter();postMessage([a.info.vendor,a.info.architecture,a.info.device,a.info.description])})()'])));
const wi=await new Promise(r=>w.onmessage=e=>r(e.data));
R('gpu.workerParity',wi.join()===[i.vendor,i.architecture,i.device,i.description].join(),wi);
console.log('limits2D',A.limits.maxTextureDimension2D,'features',[...A.features].length);
```
Expected: all PASS; architecture equals the row of `gpu-table.json` for the chosen GPU.

**T16 native-ness (no JS wrappers anywhere)**
```js
const T=[[Navigator.prototype,'hardwareConcurrency'],[Navigator.prototype,'userAgent'],[Navigator.prototype,'languages'],
 [Navigator.prototype,'platform'],[Screen.prototype,'width'],[HTMLCanvasElement.prototype,'toDataURL'],
 [CanvasRenderingContext2D.prototype,'getImageData'],[CanvasRenderingContext2D.prototype,'measureText'],
 [Element.prototype,'getBoundingClientRect'],[Range.prototype,'getClientRects'],[AudioBuffer.prototype,'getChannelData'],
 [AnalyserNode.prototype,'getFloatFrequencyData'],[WebGLRenderingContext.prototype,'getParameter'],
 [WebGLRenderingContext.prototype,'readPixels']];
const re=/^function (get )?[\w$]+\(\) \{ \[native code\] \}$/,ts=Function.prototype.toString;
for(const [o,k] of T){const d=Object.getOwnPropertyDescriptor(o,k),f=d.get||d.value,keys=Reflect.ownKeys(f).sort().join();
 R('native.'+o.constructor.name+'.'+k,re.test(ts.call(f))&&keys==='length,name'&&!f.hasOwnProperty('prototype')&&
  (!d.get||(d.enumerable&&d.configurable&&d.set===undefined)),{src:ts.call(f).slice(0,60),keys});
 try{f.call({});R('illegal.'+k,false,'no throw')}catch(e){R('illegal.'+k,e instanceof TypeError&&/Illegal invocation/.test(e.message),e.message)}}
R('native.noOwnProps',Object.getOwnPropertyNames(navigator).length===0&&Object.getOwnPropertyNames(screen).length===0);
R('native.toStringOfToString',ts.call(ts)==='function toString() { [native code] }');
```
Expected: all PASS (also in vanilla; any FAIL means a hook added JS-visible shape).

**T17 fonts: allowlist behaves like an uninstalled font**
```js
const allow=PROFILE.fonts.list.map(s=>s.toLowerCase()),G=['monospace','sans-serif','serif'];
const sp=document.createElement('span');sp.style.cssText='position:absolute;left:-9999px;font-size:72px;white-space:nowrap';
sp.textContent='mmMwWLliI0fiflO&1中';document.body.append(sp);
const w=(f,b)=>{sp.style.fontFamily=f?`"${f}",${b}`:b;return sp.offsetWidth+'/'+sp.getBoundingClientRect().width};
const base=Object.fromEntries(G.map(b=>[b,w('',b)])),has=f=>G.some(b=>w(f,b)!==base[b]);
const C=['Arial','Calibri','Cambria','Consolas','Courier New','Georgia','Segoe UI','Tahoma','Times New Roman','Verdana',
 'Century Gothic','Cascadia Code','Segoe UI Variable','Comic Sans MS','Impact','Rockwell','Aptos','Garamond','Helvetica','Ubuntu','Menlo'];
const leaked=C.filter(f=>!allow.includes(f.toLowerCase())&&has(f));
const missing=C.filter(f=>allow.includes(f.toLowerCase())&&!has(f));
R('fonts.nonAllowedLookUninstalled',leaked.length===0,leaked);
R('fonts.allowedAreRenderable',missing.length===0,missing); // host must really own them
R('fonts.bogusIsAbsent',!has('zzNoSuchFont_bb'));
R('fonts.genericsDistinct',new Set(Object.values(base)).size===3,base);
const cw=f=>{const x=document.createElement('canvas').getContext('2d');x.font=`72px "${f}",monospace`;return x.measureText(sp.textContent).width};
R('fonts.canvasAgrees',C.filter(f=>!allow.includes(f.toLowerCase())).every(f=>cw(f)===cw('zzNoSuchFont_bb')));
```
Expected: `leaked` and `missing` empty; manual add-on: `await queryLocalFonts()` (needs a user gesture + permission) lists only allowlisted families.

**T18 hardware / navigator extras**
```js
const N=PROFILE.navigator;
R('nav.hwc',navigator.hardwareConcurrency===N.hardware_concurrency);
R('nav.deviceMemory',navigator.deviceMemory===N.device_memory_gb&&[2,4,8,16,32].includes(navigator.deviceMemory),navigator.deviceMemory);
R('nav.touch',navigator.maxTouchPoints===N.max_touch_points&&('ontouchstart' in window)===(N.max_touch_points>0));
R('nav.pointerFine',matchMedia('(pointer:fine)').matches===(N.max_touch_points===0));
R('nav.webdriverFalse',navigator.webdriver===false);
const url=URL.createObjectURL(new Blob(['onmessage=()=>{let s=0;for(let i=0;i<6e7;i++)s+=i%7;postMessage(s)}']));
const run=async n=>{const t=performance.now();await Promise.all([...Array(n)].map(()=>new Promise(r=>{
 const w=new Worker(url);w.onmessage=()=>{w.terminate();r()};w.postMessage(0)})));return performance.now()-t};
const t1=await run(1),tN=await run(Math.min(navigator.hardwareConcurrency,8));
console.log('speedup probe (informational): 1 worker',t1|0,'ms, N workers',tN|0,'ms, ratio',(tN/t1).toFixed(2));
R('nav.parallelismPlausible',tN/t1<2.5,{ratio:tN/t1}); // N workers should NOT be slower than ~2x one worker
```
Expected: first five PASS; ratio near 1.0-1.6 when hwc <= real cores; a ratio above ~2.5 means the profile claims more cores than the host has.

**T19 media devices**
```js
const d=await navigator.mediaDevices.enumerateDevices(),M=PROFILE.media||{};
const c=k=>d.filter(x=>x.kind===k).length;
R('media.counts',c('audioinput')===(M.audio_inputs??c('audioinput'))&&c('videoinput')===(M.video_inputs??c('videoinput'))&&
 c('audiooutput')===(M.audio_outputs??c('audiooutput')),d.map(x=>x.kind));
R('media.noLabelsBeforePermission',d.every(x=>x.label===''));
R('media.deviceIdsEmptyBeforePermission',d.every(x=>x.deviceId===''));
```
Expected: PASS (lowest priority surface).

**T20 distinctness and stability (manual, 3 launches: A, A again, B)**
```js
const digest=async()=>{const c=document.createElement('canvas');c.width=300;c.height=80;const x=c.getContext('2d');
 x.fillStyle='#fff';x.fillRect(0,0,300,80);x.font='20px Arial';x.fillStyle='#c30';x.fillText('Cwm fjord bank glyphs vext quiz',4,30);
 x.fillStyle='#08f';x.fillRect(10,45,200,20);
 const ctx=new OfflineAudioContext(1,5000,44100),o=ctx.createOscillator();o.type='triangle';o.frequency.value=10000;
 const k=ctx.createDynamicsCompressor();o.connect(k);k.connect(ctx.destination);o.start();
 const b=await ctx.startRendering();let s=0;for(let i=4500;i<5000;i++)s+=Math.abs(b.getChannelData(0)[i]);
 const e=document.createElement('div');e.style.cssText='position:absolute;left:3px;top:5px;width:77px;height:33px';
 document.body.append(e);const r=e.getBoundingClientRect();
 const g=document.createElement('canvas').getContext('webgl'),ex=g.getExtension('WEBGL_debug_renderer_info');
 return{canvas:hb(x.getImageData(0,0,300,80).data),audio:s.toPrecision(17),rectDX:r.x-3,rectDW:r.width-77,gpu:g.getParameter(ex.UNMASKED_RENDERER_WEBGL)}};
console.log(JSON.stringify(await digest()));
```
Expected: launch A twice (restart, new window, new tab) -> identical JSON; launch B (different seed, same other fields) -> `canvas`, `audio`, `rectDX/rectDW` all differ from A, `|rectDX|,|rectDW| <= 1e-4`, audio relative difference within the agreed bound, `gpu` equal if the profile rows are equal. Store A's JSON as the golden file `golden/S=3141592653.json` for regression runs in CI.

**T21 inert without the switch**
Run T1-T20 and T16 in `bbchromium.exe` with NO `--bb-profile`, and with `--bb-profile=garbage`, `--bb-profile=` (empty), and an unknown `"v":2`. Expected: byte-identical T20 digest to the first run without the switch (`canvas`, `audio`, `rectDX=0`, `rectDW=0`), no crash, exactly one `LOG(WARNING)` in the browser process for the invalid values.

**T22 spoofed getParameter timing (informational, vanilla vs patched)**
```js
const gl=document.createElement('canvas').getContext('webgl'),e=gl.getExtension('WEBGL_debug_renderer_info');
const bench=f=>{for(let i=0;i<2000;i++)f();const t=performance.now();for(let i=0;i<20000;i++)f();return (performance.now()-t)/20*1}; // us per call
const a=bench(()=>gl.getParameter(e.UNMASKED_RENDERER_WEBGL)),b=bench(()=>gl.getParameter(gl.MAX_TEXTURE_SIZE)),c=bench(()=>gl.getParameter(gl.VERSION));
console.log({unmasked_us:a,maxTex_us:b,version_us:c,ratio:a/Math.min(b,c)});
```
Expected: record the vanilla ratio; patched ratio must be within 3x of it (fingerprint-chromium adds 16 us to avoid being "too fast"; decide from the measured numbers whether any delay is needed).

**T23 consistency between profiles that share a seed but differ in GPU row**
Create two profiles with the same `seed` and different `webgl` rows (e.g. `intel-uhd-620-whiskey-lake` vs `nvidia-rtx-3060`). Expected: T20 `canvas` and `audio` digests are IDENTICAL (noise depends only on seed + salts, not on the GPU strings) and only `gpu` differs; with different seeds and the same GPU row the digests differ. This proves the salts are independent of the claimed identity.

## 8. Sources fetched (primary)

* fingerprint-chromium: https://github.com/adryfish/fingerprint-chromium (README; patches/extra/fingerprint/000, 003, 005, 006, 011, 012, 013, 014, 015, 016, 018, 020, 021 at tag 148.0.7778.215)
* BotBrowser: https://github.com/botswin/BotBrowser (README.md, ADVANCED_FEATURES.md, docs/guides/fingerprint/CANVAS.md, AUDIO.md, WEBGL.md, FONT.md, NOISE_SEED_REPRODUCIBILITY.md)
* Brave: https://github.com/brave/brave-browser/wiki/Fingerprinting-Protections ; https://github.com/brave/brave-core (third_party/blink/renderer/core/farbling/brave_session_cache.cc, third_party/blink/renderer/platform/brave_audio_farbling_helper.cc) (MPL-2, design only)
* Camoufox/Camoucat: https://github.com/daijro/camoufox (README, "Why it is not spoofed" table)
* Firefox: https://github.com/mozilla/gecko-dev (toolkit/components/resistfingerprinting/RFPTargets.inc; gfx/thebes/StandardFonts-win10.inc)
* CreepJS: https://github.com/abrahamjuliot/creepjs (src/lies, canvas, audio, webgl, worker, screen, timezone, domrect, resistance, trash)
* ANGLE: https://github.com/google/angle (src/libANGLE/renderer/d3d/d3d11/renderer11_utils.cpp, Renderer11.cpp); Dawn: https://github.com/google/dawn (src/dawn/gpu_info.json); PCI ids: https://github.com/pciutils/pciids ; renderer list (secondary): https://checkproxy.org/gpu-list
* Microsoft fonts: https://learn.microsoft.com/en-us/typography/fonts/windows_10_font_list , .../windows_11_font_list
* Chromium tree (tag 159.0.8154.59): core/timezone/timezone_controller.cc, common/device_memory/approximated_device_memory.cc
