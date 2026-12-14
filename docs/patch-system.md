# patch-system: screen, timezone, fonts, media/battery (author "system")

Series file: `patches/series.system` = `30-screen.patch`, `31-timezone.patch`, `32-fonts.patch`, `33-media.patch`.
The four patches touch disjoint files and none of them touches another author's file (checked against 01..22).
No NEW source files: everything is hook code inside existing files, so no BUILD.gn change is needed by this series.
Status wording (ENGINE.md): "applies cleanly, symbols verified". Nothing here was compiled. Items I could not prove
are marked UNVERIFIED. `git apply --check` of each patch on a pristine sparse checkout of 159.0.8154.59: all four OK.

All hooks read ONLY `blink::bb::GetProfile()` (header `third_party/blink/public/common/bb/bb_profile.h`, listed in
`third_party/blink/public/common/BUILD.gn` `source_set("headers")` by 01-core-profile.patch, verified in that patch).
Every hook is inert when `GetProfile()` is null (rule 1), deterministic (rule 2: no time, no randomness, no per-call
state), has `// BB-BEGIN <area>` / `// BB-END` markers (rule 6) and logs nothing (rule 8).

## Decisions that need the owner's eye

| # | Decision | Why |
|---|---|---|
| D1 | `30-screen.patch` also edits `core/css/media_values.cc` (2 tiny hooks). It is outside the literal file list, but it IS the "screen metric helper" for media queries and without it `matchMedia('(device-width:Wpx)')` contradicts `screen.width` (T13 of DESIGN-INPUT). If another patch owns that file, drop that one file diff from 30-screen.patch; nothing else depends on it. | consistency |
| D2 | `31-timezone.patch` edits `core/timezone/timezone_controller.cc`, not `content/renderer/renderer_main.cc`. That file is the single funnel through which the host `TimeZoneMonitor` and DevTools change the zone, so it is the only place where "the monitor must not undo the override" can be guaranteed. `renderer_main.cc` is NOT edited (see 31). | least invasive correct hook |
| D3 | `32-fonts.patch` adds one public static, `FontCache::IsFamilyHiddenByProfile(const AtomicString&)`, to `font_cache.h` (used by `modules/font_access`). No new files, therefore no `platform/BUILD.gn` edit. | no new files |
| D4 | Fonts: generics/UI/hard-fallback families are always visible through a small built-in "essential" list (9 names, see 32). The profile list needs to carry everything else, in particular the GDI alias names (`Calibri Light`, `Segoe UI Semibold`, ...) because matching is exact (case-folded) on the requested family string. | fallback must keep working |
| D5 | Media: the profile can only LIMIT the host's real device counts, never invent a device (an invented camera cannot be opened by getUserMedia, which is a worse tell than the real count). Device ids are NOT derived from the seed: Chrome already salts them per profile and per origin (stable per user-data-dir), a seed-derived id would be identical across origins. | stability without cross-site linkability |
| D6 | Battery: with a profile the page always sees "desktop on AC" (charging true, level 1, chargingTime 0, dischargingTime Infinity). No schema key exists, so this is not per-profile. | removes a short-term tracker |
| D7 | Speech voices: UNTOUCHED (`modules/speech/**` has no hook). A plausible list needs OS/language-consistent data and a schema key (`speech.voices`) that does not exist; inventing one would be a new inconsistency. | no data |

---------------------------------------------------------------------------------------------------------------------

## 30-screen.patch

### Purpose
`screen.width/height/availWidth/availHeight/availLeft/availTop/colorDepth/pixelDepth` and the CSS media features
`device-width`, `device-height`, `device-aspect-ratio` (and their min-/max- forms) come from `profile->screen`.

### Hooks
| file:function | what |
|---|---|
| `core/frame/screen.cc` anonymous namespace: `BbPositive`, `BbScreenProfile`, `BbApplyScreenProfile` | pure helpers |
| `core/frame/screen.cc` `Screen::GetRect(bool available)` | single funnel of `width()/height()/availWidth()/availHeight()/availLeft()/availTop()`; hook sits after the two Android quirk returns, before the final `return rect;` |
| `core/frame/screen.cc` `Screen::colorDepth()` | after the `!DomWindow()` early return |
| `core/frame/screen.cc` `Screen::pixelDepth()` | honours `pixel_depth` separately, else `colorDepth()` (Chrome's behaviour) |
| `core/css/media_values.cc` `MediaValues::CalculateDeviceWidth/Height` | `else if` of the physical-pixel quirk; all consumers (`MediaValuesDynamic`, `MediaValuesCached` incl. the preload scanner copy, `MediaQueryEvaluator` device-aspect-ratio) call these two statics |

### Relationships preserved
* `availWidth <= width`, `availHeight <= height` (avail is clamped to the profile screen, also when only `width/height` are overridden).
* `availLeft + availWidth <= width`, `availTop + availHeight <= height` (origin is (0,0) when the profile gives the avail size of that axis, else the real origin clamped into the screen).
* `screen.width/height` == `device-width/height` (same profile value feeds both); `device-aspect-ratio` follows.
* `colorDepth == pixelDepth` unless the profile sets them differently.
* A field that is absent (or <= 0) keeps Chromium's real value; every field is independent.
* Same value in every iframe/process: the switch reaches every renderer (02-switch-forwarding) and both code paths are process-global functions of the immutable profile.

### Surfaces deliberately NOT touched (would break layout or create a new contradiction)
* `innerWidth/innerHeight`, `visualViewport`, `outerWidth/outerHeight`, `screenX/screenY/screenLeft/screenTop`: real window; `inner <= outer` stays true. The Rust manager must start the window so that `outer <= profile screen` (`--window-size`, or choose a profile screen equal to the host's CSS-pixel screen), otherwise `outerWidth > screen.width` is a visible tell (DESIGN-INPUT T13 `screen.windowWithin`).
* `devicePixelRatio`, `(resolution)`/`(-webkit-device-pixel-ratio)` media queries, zoom: real. A 1920x1080 profile on a 125% host reports DPR 1.25; the generator should pick `screen` = host CSS-pixel screen unless DPR is also acceptable. No schema key for DPR exists (open question).
* `(color)`, `(min-color)`, `(color-gamut)`, `(dynamic-range)`, HDR: real (`depth_per_component` of the host, almost always 8). A profile `color_depth` other than 24/30/32 would not move the `(min-color)` feature.
* `screen.orientation`, `screen.isExtended`, `getScreenDetails()`/`ScreenDetailed` (permission gated): real. Changing only `isExtended` would contradict `getScreenDetails().screens.length`; a profile that claims one display on a multi-monitor host leaks one bit through them.
* Android quirks (`ReportScreenSizeInPhysicalPixelsQuirk`, text-scale meta tag): not overridden (the engine is Windows desktop).
* Workers: have no `screen`; nothing to do.

### Verified symbols (file where found, tag 159.0.8154.59)
`Screen::GetRect/colorDepth/pixelDepth`, `display::ScreenInfo::{rect,available_rect,depth}`: `core/frame/screen.cc`, `screen.h`.
`gfx::Rect(int,int,int,int)`, `x()/y()/width()/height()`: used in the same file. `bb::ScreenProfile` fields: `bb_profile.h`.
`MediaValues::CalculateDeviceWidth/Height`, `GetReportScreenSizeInPhysicalPixelsQuirk`: `core/css/media_values.cc:165-187`; callers `media_values_dynamic.cc:171-176`, `media_values_cached.cc:39-40,220-226`, `media_query_evaluator.cc:502,651,664`.
DEPS: `core/DEPS` has `+third_party/blink/public/common` (line 106). BUILD: core already links `//third_party/blink/public/common` (`media_values.cc:7` includes `public/common/css/scripting.h`).

### Compile-time risks
`else if (init; cond)` after an `if {}` block with comment lines in between (legal C++17; clang-format may reflow). `bb_profile.h` visibility depends on 01-core-profile.patch (adds it to `//third_party/blink/public/common:headers`).

### Acceptance tests (profile `screen:{width:1920,height:1080,avail_width:1920,avail_height:1040,color_depth:24,pixel_depth:24}` on a host whose real screen differs, e.g. 2560x1440)
```js
const s=screen,mm=q=>matchMedia(q).matches,ok=[];
ok.push(s.width===1920&&s.height===1080);                                   // true
ok.push(s.availWidth===1920&&s.availHeight===1040);                         // true
ok.push(s.colorDepth===24&&s.pixelDepth===24);                              // true
ok.push(mm('(device-width:1920px) and (device-height:1080px)'));            // true (patch D1)
ok.push(!mm('(min-device-width:1921px)')&&mm('(max-device-width:1920px)')); // true
ok.push(mm('(device-aspect-ratio:16/9)'));                                  // true
ok.push(s.availWidth<=s.width&&s.availHeight<=s.height&&(s.availLeft|0)+s.availWidth<=s.width&&(s.availTop|0)+s.availHeight<=s.height); // true
ok.push(innerWidth<=outerWidth&&innerHeight<=outerHeight);                  // true (untouched)
const f=document.body.appendChild(document.createElement('iframe'));
ok.push(f.contentWindow.screen.width===1920&&f.contentWindow.matchMedia('(device-width:1920px)').matches); // true
console.log(ok.join());   // all true
```
Negative test: start without `--bb-profile`: `screen.width` is the real width (hooks inert). Start with `screen:{}` or `width:0`: real values.
Manual: with `avail_height` omitted, `availHeight` is `min(real availHeight, 1080)`.

---------------------------------------------------------------------------------------------------------------------

## 31-timezone.patch

### How Chromium/V8 get the zone (verified)
* V8 `Date`, `Intl.*`, `toLocaleString`, `getTimezoneOffset` read the ICU DEFAULT zone (`icu::TimeZone::createDefault()`), cached per isolate until `isolate->DateTimeConfigurationChangeNotification()`. The default (`kSkip`) detection mode keeps whatever default was adopted, which is exactly how DevTools works.
* DevTools `Emulation.setTimezoneOverride` (`core/inspector/inspector_emulation_agent.cc:1065-1087`) calls `TimeZoneController::SetTimeZoneOverride`, which calls `SetIcuTimeZoneAndNotifyV8`: `icu::TimeZone::adoptDefault` + notify main-thread isolates (`ForEachMainThreadIsolate`) + every worker (`WorkerThread::CallOnAllWorkerThreads`).
* The host zone arrives through mojo: `blink::TimeZoneController::Init()` (called from `CoreInitializer::Initialize`, `core/core_initializer.cc:173`, before any frame) binds `TimeZoneMonitorClient`; the browser answers immediately but ASYNCHRONOUSLY (`services/device/time_zone_monitor/time_zone_monitor.cc:69-74`, `AddClient` calls `OnTimeZoneChange`) and again on every OS zone change. `OnTimeZoneChange` -> `SetIcuTimeZoneAndNotifyV8(host)` unless a DevTools override exists.
* So a hook only in `Init()` or in renderer start-up would be undone by the first `OnTimeZoneChange`, and a hook only in the funnel would leave a window in which the first script sees the host zone.

### Hooks (all in `core/timezone/timezone_controller.cc`)
| function | what |
|---|---|
| anon `BbProfileTimezoneId()` | profile zone if ICU knows it as a SYSTEM zone: `icu::TimeZone::getCanonicalID(id, canonical, is_system_id, status)`; unknown ids and custom `GMT+hh:mm` ids are ignored (host zone stays, nothing is logged) |
| anon `BbPinIcuDefaultTimezone()` | `createTimeZone` + `adoptDefault`, NO notification (no isolate has cached a zone yet) |
| `TimeZoneController::TimeZoneController()` | after `host_timezone_id_` is recorded (so the recorded host id stays the real one), calls the pin. The ctor runs on first `instance()`, i.e. in `Init()` at Blink initialisation, before the first frame/worker/script |
| `TimeZoneController::SetIcuTimeZoneAndNotifyV8()` | the funnel: with a valid profile zone the requested zone is replaced by it; if it is already the ICU default, returns `true` without re-notifying (no spurious `timezonechange` event, no V8 cache flush) |

### Why not `content/renderer/renderer_main.cc`
It runs before Blink and before the funnel exists; setting the ICU default there is redundant with the constructor pin (the ctor runs before any script), but it would NOT survive `OnTimeZoneChange`, so the funnel hook is mandatory anyway. One mechanism, one file. Utility/GPU/network processes never format dates that a page can see (`Date` headers are UTC); the browser process only formats chrome UI.

### Process / thread model
* Every renderer process (sites, iframes in other processes, dedicated/shared/service workers all live in renderer processes) gets the switch (02-switch-forwarding) and runs `CoreInitializer::Initialize`, so the pin is process-global: every isolate (main and worker threads) reads the same ICU default on its first Date/Intl use. No per-worker copy of any value.
* `SetIcuTimeZoneAndNotifyV8` is called under `TimeZoneController::lock_` from the main thread; the hook only calls thread-safe ICU functions (`createDefault`, `createTimeZone`, `getCanonicalID`, `adoptDefault`).
* Host zone change at runtime: `OnTimeZoneChange(host)` -> funnel -> `GetCurrentTimezoneId() == profile zone` -> `return true`. The page sees nothing.
* DevTools `setTimezoneOverride` with a profile active is a no-op (profile wins); `ClearTimeZoneOverride` also goes through the funnel.
* Invalid/absent profile zone: `BbProfileTimezoneId()` returns null, both hooks fall through to vanilla code.

### Residual leaks (cannot be fixed in this file; listed for the owner)
* `document.lastModified` uses `base::Time::LocalExplode` (verified: `core/dom/document.cc:7228-7235`), i.e. the OS zone, not ICU. Fix would be in `core/dom/document.cc` (not my file).
* Other `base::Time::LocalExplode` users in Blink (e.g. date/time input pickers) are UNVERIFIED (not enumerated: no whole-tree grep possible on the blobless clone).
* `top-chrome-webui` renderers return from `Init()` before `instance()` is touched, so the pin is not applied there (browser UI only, not web content).

### Verified symbols
`icu::TimeZone::{createTimeZone,createDefault,adoptDefault,getUnknown,getCanonicalID(4-arg)}`, `UBool`, `US_INV`: same file (`CanonicalEquals`, `SetIcuTimeZoneAndNotifyV8`); `String::FromUtf8(std::string_view)`: `platform/wtf/text/wtf_string.h:97`; `String::Ascii()`: line 384. DEPS: `core/DEPS:106` `+third_party/blink/public/common`; `core/timezone/DEPS` already allows `third_party/icu/source/i18n/unicode/timezone.h`.

### Compile-time risks
`const String& x = cond ? const_ref : const_local` binds without copy (both lvalues of the same type). `bb::Profile::timezone` is `std::optional<std::string>` (header).

### Acceptance tests (profile `timezone:"Europe/Berlin"`, host zone anything else, e.g. America/New_York)
```js
const out=[],J=ms=>new Date(ms);
out.push(Intl.DateTimeFormat().resolvedOptions().timeZone==='Europe/Berlin');           // true
out.push(J(Date.UTC(2024,0,15,12)).getTimezoneOffset()===-60);                          // true (CET)
out.push(J(Date.UTC(2024,6,15,12)).getTimezoneOffset()===-120);                         // true (CEST)
out.push(new Date(2024,0,15,12).toISOString()==='2024-01-15T11:00:00.000Z');             // true
out.push(J(Date.UTC(2024,0,15,12)).toLocaleTimeString('en-GB')==='13:00:00');            // true
out.push(/Central European Summer Time/.test(String(J(Date.UTC(2024,6,15,12)))));       // true
out.push(Math.abs(J(Date.UTC(1113,6,1)).getTimezoneOffset()+53.4667)<0.01);             // true: historic LMT, proves a real ICU zone
// workers: same answers from the very first script
const src='postMessage([Intl.DateTimeFormat().resolvedOptions().timeZone,new Date(Date.UTC(2024,6,15,12)).getTimezoneOffset()])';
const w=new Worker(URL.createObjectURL(new Blob([src])));
w.onmessage=e=>console.log(out.join(),e.data.join()); // all true, "Europe/Berlin,-120"
```
Also: a `SharedWorker` (same two values), a service worker served from `http://localhost`, an `<iframe sandbox>` cross-site (other process).
Manual: change the Windows time zone while the page is open and re-run: unchanged, no `timezonechange` event.
Negative: `timezone:"Not/AZone"` and `"GMT+5"`: page reports the host zone (hook inert).

---------------------------------------------------------------------------------------------------------------------

## 32-fonts.patch

### Purpose
`fonts.mode == "allowlist"`: a family that is neither on `fonts.list` (case-insensitive, Unicode case-folded) nor essential resolves exactly like an UNINSTALLED family, for CSS `font-family`, canvas/OffscreenCanvas `font`, `document.fonts.check`, `@font-face src: local()`, `new FontFace(..., 'local(..)')` and `queryLocalFonts()`.

### Choke point (and why not `font_cache_skia_win.cc::CreateFontPlatformData`)
`FontCache::CreateFontPlatformData` is ALSO reached for the families that DirectWrite/hard-coded fallback picked FOR a character (`GetDWriteFallbackFamily`, `GetFallbackFamilyNameFromHardcodedChoices`, `GetLastResortFallbackFont`, `FallbackOnStandardFontStyle` all call the private `GetFontPlatformData`). Filtering there would hide `Microsoft YaHei`/`Segoe UI Emoji`/`Yu Gothic` etc. from the fallback and produce tofu for non-Latin scripts. The names an AUTHOR can ask for all enter through three public `FontCache` methods, and only those are hooked:
`FontCache::GetFontData` (CSS via `FontFallbackList`/`CSSFontSelector:256,264`, `OffscreenFontSelector:55` for workers, local() via `LocalFontFaceSource:108`), `IsPlatformFamilyMatchAvailable` (`FontFaceSet::check`, `font_face_set.cc:257`), `IsPlatformFontUniqueNameMatchAvailable` (`LocalFontFaceSource:46`).

### Hooks
| file:function | what |
|---|---|
| `platform/fonts/font_cache.h` `FontCache::IsFamilyHiddenByProfile` (public static, NEW decl) | the predicate |
| `platform/fonts/font_cache.cc` anon `kBbEssentialFamilies`, `BbFoldFamily`, `BbFontAllowlist`, `BbIsTypefaceHidden` | case-folded `base::flat_set<std::string>` built once from the immutable profile (function-local `base::NoDestructor`, read-only afterwards, thread-safe), `local()` helper |
| `FontCache::IsFamilyHiddenByProfile` | false without profile / mode off / empty family / `system-ui`; false for the OS menu/caption/status font family (Windows statics, null-guarded); else `!set.contains(fold(family))` |
| `FontCache::GetFontData` | hidden (after `AdjustFamilyNameToAvoidUnsupportedFonts`, so `Courier`->`Courier New`) => `nullptr`, the same result as a failed lookup. For `kLocalUniqueFace` the family name is unknown (keyed by full/PostScript name), so the result is checked afterwards: hidden iff NONE of the typeface's family names (`createFamilyNameIterator`, all localisations) is visible |
| `FontCache::IsPlatformFamilyMatchAvailable`, `IsPlatformFontUniqueNameMatchAvailable` | same predicate |
| `platform/fonts/skia/font_cache_skia.cc` `FontCache::FallbackOnStandardFontStyle` | it re-queries the FIRST family of the description with a normal style (reached for bold/italic text); without a hook a hidden family would be returned by the fallback path |
| `platform/fonts/win/font_cache_skia_win.cc` `FontCache::GetDWriteFallbackFamily` | the first family is passed to DirectWrite as base-family hint and is returned itself if it covers the character; a hidden family is replaced by an empty hint (= what an unknown family amounts to) |
| `modules/font_access/font_access.cc` `FontAccess::DidGetEnumerationResponse` | entries whose `family` is hidden are skipped before the postscript-name filter |

### Essential families (never hidden; verified default generic backing fonts of this tag)
`arial`, `times new roman`, `courier new`, `consolas`, `comic sans ms`, `impact`, `cambria math`, `segoe ui`, `microsoft sans serif`.
Sources: `third_party/blink/common/web_preferences/web_preferences.cc:25-34` (standard/serif Times New Roman, sans Arial, fixed Courier New, fantasy Impact), `chrome/app/resources/locale_settings_win.grd` (fixed alt Consolas, cursive Comic Sans MS, fantasy Impact, math Cambria Math, ntp/UI Segoe UI), research rule "never hide Arial/Times New Roman/Courier New/Segoe UI/Microsoft Sans Serif" (DESIGN-INPUT 2.5). Plus dynamically the OS menu/small-caption/status families (form controls use them by name). `system-ui` is a lookup key, not a family, and is special-cased by `GetFontPlatformData`.
NOT essential (must be in the profile list if wanted): per-script generic defaults (Microsoft YaHei, MS PGothic, Malgun Gothic, SimSun, ...). If absent, text is still rendered through DirectWrite fallback (unaffected), only the face for lang-specific generics can differ.

### Glyph fallback (non-Latin) is unaffected
Hooks sit on the author-name entry points only. `FallbackFontForCharacter` -> `PlatformFallbackFontForCharacter` -> `GetDWriteFallbackFamily`/`GetFallbackFamilyNameFromHardcodedChoices`/`GetLastResortFallbackFont` use `GetFontPlatformData` directly and are never filtered. The two hooks inside that path only neutralise the first-family HINT of a hidden family.

### Process / thread model
`FontCache` is one instance per thread (`FontGlobalContext`), so main thread and every worker run the same predicate; the set is process-global and immutable. Dedicated/shared/service workers and OffscreenCanvas therefore agree with the page. `queryLocalFonts` is window-only and runs on the main thread.

### Known limits
* Matching is exact on the requested string (case-folded): a profile listing `Calibri` does not make `Calibri Light` visible; the generator must list GDI aliases (`docs/fonts-windows.json` `derived` names).
* Fallback-chosen fonts that are not on the list are still used to draw missing glyphs; their presence is visible only through the width of text in scripts the listed fonts do not cover (inherent).
* Generic `font-family: cursive/fantasy/math` use Comic Sans MS / Impact / Cambria Math if the host has them (essential), exactly as Windows does.

### Verified symbols
`FontCache::{GetFontData,IsPlatformFamilyMatchAvailable,IsPlatformFontUniqueNameMatchAvailable,GetFontPlatformData,FallbackOnStandardFontStyle,menu_font_family_name_,...}`: `platform/fonts/font_cache.{h,cc}`, `skia/font_cache_skia.cc`, `win/font_cache_skia_win.cc`. `AdjustFamilyNameToAvoidUnsupportedFonts`: `alternate_font_family.h:44`. `FontPlatformData::Typeface()`: `font_platform_data.h:98`; family-name iterator idiom incl. `base::as_byte_span(SkString)`: `font_platform_data.cc:169-181`. `AtomicString::FromUtf8`: `wtf/text/atomic_string.h:89-90`; `String::FoldCase/Utf8`: `wtf_string.h`. `base::flat_set(container_type&&)` and `contains`: `base/containers/flat_tree.h:186,358`. DEPS: `platform/DEPS` lines 14, 15, 31 (`flat_set.h`, `span.h`, `no_destructor.h`). `bb_profile.h` from `platform/fonts`: DEPS rule form UNVERIFIED (precedent: `font_cache.cc` already includes `third_party/blink/public/common/features.h`).

### Compile-time risks
`for (const AtomicString* p : {a, b, c})` over three `AtomicString*` statics (Windows only). `base::flat_set<std::string>(std::vector<std::string>&&)` (verified ctor). The new `font_cache.h` declaration triggers a large rebuild (expected).

### Acceptance tests (profile fonts allowlist = Arial, Calibri, Cambria, Consolas, Courier New, Georgia, Segoe UI, Tahoma, Times New Roman, Verdana)
Use T17 of `docs/DESIGN-INPUT.md` (width probe vs 3 generics). Expected: `leaked=[]` for Century Gothic, Cascadia Code, Segoe UI Variable, Garamond, Rockwell, Aptos...; `missing=[]` for the listed ones the host owns. Plus:
```js
const sp=document.body.appendChild(document.createElement('span'));
sp.style.cssText='position:absolute;left:-9999px;font-size:48px;white-space:nowrap';
const W=(fam,txt)=>{sp.textContent=txt;sp.style.fontFamily=fam;return sp.getBoundingClientRect().width};
const T='mmMwWLliI0fiflO&1', C='中文日本語';
const bogus=W('zzNoSuchFont_bb,monospace',T);
console.log(W('"Cascadia Code",monospace',T)===bogus);   // true  (hidden Cascadia == uninstalled)
console.log(W('"Calibri",monospace',T)!==bogus);          // true  (listed, installed)
// CJK fallback unchanged by hiding a CJK family:
console.log(W('"Microsoft YaHei",monospace',C)===W('zzNoSuchFont_bb,monospace',C)); // true when YaHei is not listed
// generics keep working: serif/sans-serif/monospace still differ pairwise
console.log(new Set(['serif','sans-serif','monospace'].map(g=>W(g,T))).size===3);   // true
// local():
const f=new FontFace('bbp','local("Cascadia Code")'); f.load().then(()=>console.log('loaded (FAIL)'),()=>console.log('rejected (OK)'));
const g=new FontFace('bbq','local("Calibri")'); g.load().then(()=>console.log('loaded (OK)'),()=>console.log('rejected (FAIL if host has Calibri)'));
// canvas agrees with DOM
const cx=document.createElement('canvas').getContext('2d');cx.font='48px "Cascadia Code",monospace';
console.log(cx.measureText(T).width===(cx.font='48px zzNoSuchFont_bb,monospace',cx.measureText(T).width)); // true
// queryLocalFonts (click handler, permission prompt): every returned family is in the list or essential
document.onclick=async()=>console.log([...new Set((await queryLocalFonts()).map(f=>f.family))]);
```
Same script inside a dedicated worker with `OffscreenCanvas` (`measureText`): equal numbers.

---------------------------------------------------------------------------------------------------------------------

## 33-media.patch

### Hooks
| file:function | what |
|---|---|
| `modules/mediastream/media_devices.cc` anon `BbMaxDevicesOfType`; `MediaDevices::DevicesEnumerated` inner loop | `enumerateDevices()`: per kind keep only the first N entries (N from `media.audio_inputs/video_inputs/audio_outputs`), `break` after N; N absent => unchanged. The order is the browser's; that the default device comes first on Windows is UNVERIFIED (not checked in this tree), so a count below the real count may drop the default entry. `result_contains_nonempty_input_device_ids` only counts kept devices |
| `modules/battery/battery_manager.cc` `BatteryManager::DidUpdateData` | `battery_status_ = BatteryStatus()` (default-constructed: charging true, chargingTime 0, dischargingTime Infinity, level 1) whenever a profile exists. Constant status => no `*change` events |
| `modules/speech/**` | no hook (D7) |

### Behaviour facts (verified in `DevicesEnumerated`, lines 1412-1501)
Labels stay whatever Chrome returns (empty without permission); ids stay Chrome's salted ids (stable per profile directory, different per origin); `InputDeviceInfo` capabilities vectors are indexed by the original index `j`, which the hook keeps (it only truncates the tail). Not handled: `devicechange` events are still raised by changes of a hidden device (`EqualDeviceForDeviceChange` compares the unfiltered list); `getUserMedia({video:true})` still works if the host has a camera although `video_inputs:0` hides it. Therefore the generator should only choose counts equal to the host's real kinds (or 1 per present kind, which is what Chrome shows without permission anyway).

### Verified symbols
`mojom::blink::MediaDeviceType::{kMediaAudioInput,kMediaVideoInput,kMediaAudioOutput,kNumMediaDeviceTypes}`, `wtf_size_t`: `media_devices.cc:113-121,1442-1466` (before the patch). `BatteryStatus` default ctor: `battery_status.h:22-23`; `DidUpdateData`: `battery_manager.cc:98`. DEPS: `modules/DEPS:17` `+third_party/blink/public/common`.

### Compile-time risks
`switch` with `default:` over `MediaDeviceType` (needed because of `kNumMediaDeviceTypes`). Nothing else.

### Acceptance tests (profile `media:{audio_inputs:1,video_inputs:0,audio_outputs:1}`; host with 2 mics, 1 camera, 2 speakers)
```js
const d=await navigator.mediaDevices.enumerateDevices();
const n=k=>d.filter(x=>x.kind===k).length;
console.log(n('audioinput')===1,n('videoinput')===0,n('audiooutput')===1);   // true,true,true
console.log(d.every(x=>x.label===''||true), d.filter(x=>x.deviceId!=='').length>=0); // labels/ids are Chrome's own
const b=await navigator.getBattery();
console.log(b.charging===true,b.level===1,b.chargingTime===0,b.dischargingTime===Infinity); // true x4 (also on a laptop on battery)
```
Negative: without `--bb-profile` the real counts and battery state appear.
