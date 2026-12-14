# review2-navigator-screen-media

Group: navigator-screen-media. Owned: patches 04-navigator, 30-screen, 33-media. Tag 159.0.8154.59.
Reviewer worktree: wt-r-navigator-screen-media (removed at the end). NOBODY compiled Chromium. Statements are
"symbol verified at <file:line>", "signature verified", "executed" (what I ran locally) or UNVERIFIED.
The words "it compiles" are not used for Chromium; see section 5 for what WAS executed (a stub harness).

## 1. Result in one paragraph

No compile, link, gn or DEPS defect found in the three patches by reading every hunk against the tree.
Two behaviour defects were found and FIXED, both in 30-screen.patch (screen.cc / media_values.cc):
(1) real screen size leaked through `<meta name="text-scale" content="scale">` (a stable feature on all
platforms), (2) `(color: N)` media feature was not coupled to the claimed `screen.colorDepth`.
04-navigator.patch and 33-media.patch are unchanged. `git apply --check` + apply of the WHOLE series (13 patches)
in series order on a pristine index of the tag: 13/13 OK (executed). Remaining items are listed in section 6.

## 2. What was verified, hunk by hunk

### 04-navigator.patch

| hunk | verified |
|---|---|
| `common/device_memory/approximated_device_memory.cc` `GetApproximatedDeviceMemory()` | declaration `static float BLINK_COMMON_EXPORT GetApproximatedDeviceMemory()` (public/common/device_memory/approximated_device_memory.h). Same source_set as bb_profile.cc (blink/common), so no export problem. `NavigatorProfile::device_memory_gb` is `std::optional<int>` (bb_profile.h, struct NavigatorProfile); parser admits only {2,4,8,16,32} (bb_profile.cc ParseNavigator). DEPS: common/DEPS:38 `+third_party/blink/public/common`. |
| who calls it | renderer: `core/frame/navigator_device_memory.cc:14-15` (window AND worker, because NavigatorBase derives from NavigatorDeviceMemory, navigator_base.h:42), `core/loader/frame_fetch_context.cc:671,680` (Device-Memory / Sec-CH-Device-Memory request headers sent by the renderer). Browser: `content/browser/client_hints/client_hints.cc:242-245` (`Initialize()` then `GetApproximatedDeviceMemory()`, `CHECK_LT(0.0, ...)`: the profile value is >= 2, so the CHECK holds). So the function is used in BOTH processes and the profile must reach both (switch forwarding is patch 02, not mine). |
| `core/events/navigator_events.cc` `maxTouchPoints` | `navigator_events.idl`: `partial interface Navigator` (window only; no WorkerNavigator.maxTouchPoints exists). `max_touch_points` is `std::optional<int>`; return type int32_t. Hook sits before the DomWindow null check (harmless). |
| `core/execution_context/navigator_base.cc` `platform()` | NavigatorBase overrides NavigatorID::platform (navigator_base.h `String platform() const override`). `Navigator::platform()` (navigator.cc:42-48) falls back to `NavigatorBase::platform()` when no Settings override is set (Android WebView only); `WorkerNavigator` does not override it (worker_navigator.h). `String::FromUtf8(std::string_view)` verified at platform/wtf/text/wtf_string.h:97 (std::string converts; the `span<const uint8_t>` overload at :96 is not viable for std::string, no ambiguity; same call shape as existing `String::FromUtf8(device_info.label)` in media_devices.cc). |
| `core/frame/navigator_concurrent_hardware.cc` | `virtual unsigned hardwareConcurrency() const` (navigator_concurrent_hardware.h). NavigatorBase::hardwareConcurrency() calls it and THEN applies the DevTools override (navigator_base.cc), so the hook is below the DevTools override as intended. It is the only `hardwareConcurrency`/`NumberOfProcessors` use in core (git grep over core/, executed). Window and all worker types share it (Navigator : NavigatorBase navigator.cc:40; WorkerNavigator : NavigatorBase worker_navigator.h:37). |
| `core/frame/navigator_language.cc` `EnsureUpdatedLanguage()` | `Vector<String> languages_` (navigator_language.h), `push_back(String)`, `clear()`. DevTools override branch returns before the hook (override wins, intended). Hook runs only when `languages_dirty_`, so no allocation per `navigator.languages` read; the cached IDL attribute follows `IsLanguagesDirty()` unchanged. List entries are `[A-Za-z0-9-]{1,35}` (parser IsLanguageTag) so the `_` -> `-` step of ParseAndSanitize is not needed. Same list is used for Accept-Language by patch 03 (`GetAcceptLangs`, `ConfigureNetworkContextParams`). |
| includes / DEPS | `core/DEPS:106` and `modules/DEPS:17` allow `+third_party/blink/public/common`; no sub-DEPS (core/frame, core/events, core/execution_context) restricts it. GN: `bb/bb_profile.h` is added to `source_set("headers")` by patch 01 (public/common/BUILD.gn) and `//third_party/blink/public/common` is reachable from core (core/BUILD.gn deps) and, through core -> platform `blink_platform_public_deps` public_deps, from modules. |

### 30-screen.patch

| hunk | verified |
|---|---|
| anon namespace in `screen.cc` | `display::ScreenInfo::{rect (screen_info.h:65), available_rect (:75), depth (:47), depth_per_component (:55)}`; `gfx::Rect(int,int,int,int)` constexpr ctor ui/gfx/geometry/rect.h:42, `x()/y()/width()/height()` constexpr const. `std::clamp(int, 0, std::max(0, ...))`: lo <= hi always (hi >= 0), so no UB. `&*profile->screen` is `const ScreenProfile*`. `if (const std::optional<int> d = f())` uses the explicit operator bool in a condition: legal. `<algorithm>`/`<optional>` added. No raw pointer fields, no static state, no unsafe-buffer constructs. |
| `Screen::colorDepth/pixelDepth` | `pixelDepth()` is const and calls `DomWindow()` (same as colorDepth). With only `color_depth` in the profile, `pixelDepth()` falls through to `colorDepth()` (Chromium behaviour). |
| `Screen::GetRect` | single funnel of width/height/availWidth/availHeight/availLeft/availTop (screen.cc:160-225) and of `ScreenDetailed::left/top` (modules/screen_details/screen_detailed.cc:104-113). Window only (Screen is not exposed to workers). |
| `core/css/media_values.cc` device-width/height | the `else if` follows the physical-pixel quirk branch exactly like Screen::GetRect, so quirk-on (Android WebView) keeps real values in both. All consumers call the two statics: `media_values_dynamic.cc:171-176`, `media_values_cached.cc:39-40` (also the preload-scanner copy: data is computed on the main thread, no GetProfile on the scanner thread), `media_query_evaluator.cc:502-503` (device-aspect-ratio), `:651-669`, `:868-892`. Viewport meta `width=device-width` and viewport units do NOT go through MediaValues (they use the real initial viewport), so layout cannot be broken by this hook; only `@media (device-*)`, `<source media>`, `<link media>` and `matchMedia('(device-*)')` change. |

### 33-media.patch

| hunk | verified |
|---|---|
| `battery_manager.cc` | `BatteryStatus()` default ctor: battery_status.h:22-23 (charging true, charging_time 0 via TimeDelta(), discharging_time Max, level 1; the DCHECK in EnsureTwoSignificantDigits is not reached, it is only in the 4-arg ctor). Copy assignment defaulted (battery_status.h:33). `bb::Profile`, `bb::GetProfile()` resolve inside `namespace blink` (no member or namespace named `bb` in battery/, mediastream/, core/frame/, core/css/media_values*, core/events, core/execution_context: executed grep). `bb_profile->media` is `std::optional<MediaProfile>`; `a && opt` is a contextual conversion, legal with explicit operator bool. Hook runs on every `DidUpdateData`, i.e. also for the first (pending) update, so the very first value is already constant; initial `battery_status_` is the default one too. Battery is Window only (`NavigatorBattery` partial of Navigator). |
| `media_devices.cc` `BbMaxDevicesOfType` | `mojom::blink::MediaDeviceType {kMediaAudioInput, kMediaVideoInput, kMediaAudioOutput, kNumMediaDeviceTypes}` at public/mojom/mediastream/media_devices.mojom:13-18; `switch` has `default:` because of kNumMediaDeviceTypes. `wtf_size_t` global typedef; `std::numeric_limits<wtf_size_t>::max()` needs `<limits>` (added). Lives in the existing anonymous namespace of media_devices.cc (before SendLogMessage), used by `MediaDevices::DevicesEnumerated` (media_devices.cc:1450). |
| loop in `DevicesEnumerated` | `break` leaves only the inner `j` loop, so the next device kind is still processed. `video_input_capabilities[j]` / `audio_input_capabilities[j]` are indexed by the original `j` and the hook only truncates the tail, so capabilities, `device_id` and `group_id` of the kept devices are untouched; the two DCHECK_EQ on sizes run before the loop on the unfiltered sizes. |
| device order | Windows audio list order is [default, communications, real devices...]: `media/audio/win/audio_manager_win.cc:185-188` (`push_front(CreateCommunications())` then `push_front(CreateDefault())`) and `media/audio/audio_manager_base.cc:340-395` keeps that order. So `audio_inputs:1` keeps exactly the virtual "default" entry, which getUserMedia({audio:true}) and `deviceId:'default'` can open. This resolves the author's UNVERIFIED in docs/patch-system.md. |

## 3. Defects found and fixed (30-screen.patch regenerated; 04 and 33 unchanged)

| # | file / line (patched tree) | class | evidence | fix |
|---|---|---|---|---|
| 1 | `core/frame/screen.cc` `Screen::GetRect` (~270-284) | behaviour (real value leaks through a page-triggerable bypass) | The original order was: physical-pixel quirk return, then `if (frame->GetDocument() && frame->GetDocument()->TextScaleMetaTagPresent()) return ScaleToRoundedRect(rect, text_scale_multiplier)`, and only then the BB hook. `Document::TextScaleMetaTagPresent()` is `RuntimeEnabledFeatures::TextScaleMetaTagEnabled() && present` (core/dom/document.cc:8489-8491); `TextScaleMetaTag` is `status: "stable"` with no platform filter (platform/runtime_enabled_features.json5:7009-7011); `<meta name="text-scale" content="scale">` sets it (core/html/html_meta_element.cc:574-575, document.cc:8524-8536); `ScreenInfo::text_scale_multiplier` defaults to 1.f (ui/display/screen_info.h:41). Result on Windows: any page that adds that meta tag reads the REAL `screen.width/height/availWidth/availHeight/availLeft/availTop`, the profile is bypassed. docs/patch-system.md line 56 wrongly called this an Android-only quirk. | Moved the BB block (still `return BbApplyScreenProfile(...)`) in front of the text-scale branch. The profile values are absolute, so no text scaling is applied (MediaValues does not scale either). Physical-pixel quirk branch stays first (Android WebView only; it is a Settings value, not page controlled, and MediaValues also keeps the real value there). |
| 2 | `core/css/media_values.cc` `MediaValues::CalculateColorBitsPerComponent` (new hunk ~235-246) | behaviour (inconsistency) | `(color: N)` uses `depth_per_component` (media_query_evaluator.cc:338), independent of `screen.colorDepth`. On Windows the two are tied: SDR = 24 / 8 (ui/display/win/screen_win.cc:330-331, display.h:281-282), HDR = 30 / 10 (screen_win.cc:320-321, display.h:286-287). With the profile claiming `color_depth:24` on an HDR-enabled host, `screen.colorDepth` said 24 while `matchMedia('(color: 10)')` was true. | New hunk: after the monochrome early return, if the profile has `screen.color_depth` that is >= 3 and a multiple of 3, return `color_depth / 3` (24 -> 8, 30 -> 10); any other value keeps the real one. Identical to the real value on SDR hosts (no behaviour change there). |

Both fixes: `git apply --check --reverse` of the regenerated 30-screen.patch on the edited worktree is OK (worktree == patch);
forward `git apply --cached` of the whole series on a pristine index of the tag is OK (13/13, 38 files). BB-BEGIN/BB-END
pairs balanced in all 9 files I own (executed count: 2/2, 4/4, 2/2, 2/2, 2/2, 2/2, 6/6, 2/2, 4/4).

## 4. Answers to the focus questions

* Shared by window and worker? hardwareConcurrency, deviceMemory, languages, platform: yes, all in NavigatorBase
  (Navigator and WorkerNavigator derive from it). maxTouchPoints, battery, screen, media devices are window-only classes.
* Device memory: one funnel (`ApproximatedDeviceMemory::GetApproximatedDeviceMemory`), used by renderer (navigator + request
  headers from FrameFetchContext) and browser (client hints), see section 2.
* userAgent in workers: `NavigatorBase::userAgent()` returns `ExecutionContext::UserAgent()`; for a worker that is
  `creation_params->user_agent` (core/workers/worker_global_scope.cc:934). Service / shared workers get it from
  `GetContentClient()->browser()->GetUserAgent()` (content/browser/service_worker/service_worker_version.cc:2865,
  content/browser/worker_host/shared_worker_host.cc:487), dedicated workers from the parent execution context
  (third_party/blink/renderer/core/workers/dedicated_worker.cc:551-552: `execution_context->UserAgent()`,
  `GetUserAgentMetadata()`). The value therefore comes from patch 03's
  `embedder_support::GetUserAgent()` funnel; nothing in my patches touches it. Not re-verified end to end (03 is another group).
* screen vs media queries: `screen.width/height` and `device-width/height` use the same predicate (positive profile value,
  else real) and both skip the profile under the Android physical-pixel quirk; `device-aspect-ratio` follows. avail* has no
  media feature. After fix 1 the text-scale bypass is closed. `screen.colorDepth` vs `(color)` is now coupled (fix 2) for
  multiples of 3; `pixelDepth` has no media feature.
* Layout risk of media_values.cc: none found; viewport meta `device-width` and viewport units do not use these statics.
* enumerateDevices: ids/groupIds unchanged, first N kept, capabilities indexed correctly; getUserMedia is unaffected
  (it never consults the filtered list). See section 6 for the two documented limits.
* Battery hunk: compiles by reading (symbols above) and is conditional on `bb_profile->media`.

## 5. What was executed locally (no Chromium needed)

* `git apply --cached --check` + apply of all 13 patches in series order on a temporary index of the pristine tag: 13/13 OK.
* MSVC (VS 18 Insiders, `/std:c++20 /W4`, no warnings) stub harness built from the ACTUAL text of every BB block of my 9
  files (extracted by script) with stubs for gfx::Rect, display::ScreenInfo, String, Vector, MediaDeviceType, BatteryStatus,
  and the real bb_profile.h. It checks: inert without profile for every hook; profile values for device memory, cores,
  touch, platform, languages, screen rect/avail, color depth, device-width/height, color bits, media counts (present, 0,
  absent, `media` section absent), battery constant. Plus a 2,000,000-case randomised test of `BbApplyScreenProfile`
  (width/height as profile or real, avail never larger than the screen, origin 0 on a profile axis). All passed.
  This proves C++ language-level correctness of my hunks, NOT that Blink symbols resolve (that is the "verified at" list above).

## 6. Not fixed / UNVERIFIED (decisions or out of scope)

1. `(dynamic-range: high)` / `(video-dynamic-range)` / `(color-gamut)` still report the REAL HDR / gamut state (media_values.cc
   CalculateDeviceSupportsHDR, CalculateColorGamut). On an HDR-enabled Windows host a profile with `color_depth:24` is
   therefore still a tell (real Chrome reports 30 on HDR). Minimal fix if wanted: in `MediaValues::CalculateDeviceSupportsHDR`
   return false when `profile->screen->color_depth` is set and < 30. Not applied: it removes HDR playback on HDR hosts, a
   product decision (the schema has no hdr key; bb_profile.h is binding).
2. `navigator.maxTouchPoints` follows the profile, but `(pointer)/(any-pointer)/(hover)` (Settings::GetAvailablePointerTypes,
   media_values.cc CalculateAvailablePointerTypes), `'ontouchstart' in window` and `TouchEvent` follow the real host. On a
   touch-capable host a profile with `max_touch_points:0` is inconsistent. The generator must pass the host's real value
   (or accept the tell). Not changed.
3. enumerateDevices limits: the profile can only LIMIT. `video_inputs:0` hides a camera that `getUserMedia({video:true})` can
   still open; `audio_inputs:N` below the real count drops real devices from pickers (page can only choose among the first N);
   `devicechange` still fires for hidden devices (docs/patch-system.md:226). Intended, documented.
4. `screen.isExtended`, `getScreenDetails()` (permission gated; every display gets the same profile width/height),
   `window.outerWidth/innerWidth/screenX/screenY`, `devicePixelRatio`, `(resolution)`, `screen.orientation` are real
   (docs/patch-system.md:52-55). `screen.width` on Windows is in DIPs; the profile value replaces that DIP value.
5. Stale statements in documents I do not own (not edited): docs/patch-system.md D6 / line 222 says the battery constant applies
   "whenever a profile exists" (now: only with a `media` section); line 56 says the text-scale meta tag is not overridden (now
   it is, fix 1); line 221 says the default audio device order is UNVERIFIED (verified, section 2); docs/patch-review.md
   section 3 behaviour item 3 and open question 1 (battery) are resolved.
6. UNVERIFIED because no compile: Skia/ANGLE/V8 are not touched by my hunks; everything else is Blink/base/ui and was read in
   the tree. `gn check` was not run; reachability of `//third_party/blink/public/common:headers` from `modules/battery`
   (which lists no explicit public/common dep, unlike modules/mediastream/BUILD.gn:143) was derived by hand through
   `core` -> `platform` `blink_platform_public_deps` public_deps. If `gn check` complains for battery, add
   `"//third_party/blink/public/common"` to `deps` in modules/battery/BUILD.gn (that file is not in my patch).
7. Not verified end to end: that patch 02 forwards `--bb-profile` to renderer, shared-worker and service-worker hosts (the
   hooks here are inert without it) - owned by another group.

## 7. Independent verification (verifier, worktree wt-v-navigator-screen-media, removed at the end)

Scope: re-derive every claim of section 3 from the tree (tag 159.0.8154.59), re-verify the symbols of the two fixes,
then hunt compile/link/gn/dep-rule/plugin/crash defects in the hunks that were not reported on. Nothing was compiled
with Chromium's toolchain; "symbol verified at <file:line>" / "UNVERIFIED" wording is kept.

### 7.1 Verdicts on the first reviewer's defects

| id | verdict | evidence (re-derived) |
|---|---|---|
| D1 text-scale bypass of Screen::GetRect | CONFIRMED, fix correct and complete | `Document::TextScaleMetaTagPresent()` = `RuntimeEnabledFeatures::TextScaleMetaTagEnabled() && present` (core/dom/document.cc:8489-8491); `TextScaleMetaTag` is `status: "stable"` without a platform filter (platform/runtime_enabled_features.json5:7009-7011); `<meta name="text-scale" content="scale">` reaches `Document::TextScaleMetaChanged()` (core/html/html_meta_element.cc:574-575, 699-700; document.cc:8524-8536, `EqualIgnoringAsciiCase(content, "scale")`); `ScreenInfo::text_scale_multiplier = 1.f` (ui/display/screen_info.h:41) so the old branch returned the REAL rect. Fix: BB block now sits before the text-scale branch (screen.cc:263-273 of the patched tree); the Android physical-pixel quirk (Settings value, not page controlled) stays first, like MediaValues. `rect` is still used by the later returns, so no unused-variable warning. No other `ScreenInfo::rect/available_rect` reader in screen.cc / screen_detailed.cc (left/top call GetRect(false)). |
| D2 (color: N) vs screen.colorDepth | CONFIRMED (only observable on an HDR host), fix correct | `ColorMediaFeatureEval` uses `media_values.ColorBitsPerComponent()` (media_query_evaluator.cc:338) = `CalculateColorBitsPerComponent` (media_values.cc:227-248); ui/display/win/screen_win.cc:314-331 sets 30/10 only when `color_spaces.SupportsHDR()`, else 24/8 (display.h:281-287). `else if (const bb::Profile* profile = bb::GetProfile(); ...)` after `if (...) { return 0; }` is legal C++ (comment lines between `}` and `else`); `color_depth` is `std::optional<int>` so `.value_or(0) >= 3 && *x % 3 == 0` and `*x / 3` type-check; identical to the real value on SDR hosts. |
| D3 HDR / color-gamut still real | CONFIRMED observation, not fixed (product decision). The proposed one-liner is INCOMPLETE | `(dynamic-range: high)` and `(video-dynamic-range: high)` both end in `media_values.DeviceSupportsHDR()` (media_query_evaluator.cc:530, 538-545) = `CalculateDeviceSupportsHDR` (media_values.cc:218-225); `(color-gamut)` uses `media_values.ColorGamut()` (media_query_evaluator.cc:1130), which on an HDR host can be rec2020. Forcing `CalculateDeviceSupportsHDR` to false would hide only the first two. |
| D4 touch surfaces follow real Settings | CONFIRMED, generator-side constraint | `CalculateAvailablePointerTypes/PrimaryPointerType/AvailableHoverTypes/PrimaryHoverType` read `frame->GetSettings()` (media_values.cc:387-413); `maxTouchPoints` is a Settings value only on the non-profile path (settings.json5:364-369, navigator_events.cc). |
| D5 stale docs | CONFIRMED | patch-system.md D6 and the 33-media hook row still say "whenever a profile exists" / "UNVERIFIED default first"; the 30-screen hook table still says the hook sits "after the two Android quirk returns, before the final return rect" and "(color) ... real" and "text-scale ... not overridden". Order of Windows audio devices verified here: media/audio/win/audio_manager_win.cc:185-188 (`push_front(CreateCommunications())` then `push_front(CreateDefault())`) and audio_manager_base.cc:340-395 (order kept). |

### 7.2 Checks done on the hunks that were not reported on (all by reading; "verified at" = tree location)

* GN / dep rules for modules/battery (the open point of 6.6): `blink_modules_sources` deps `//third_party/blink/renderer/core`
  (modules/modules.gni); core's `public_deps` contains `//third_party/blink/renderer/platform` (core/BUILD.gn, the list that
  starts at `public_deps = [ ":buildflags", ...` ends before `if (is_mac)`), `component("platform")` has
  `public_deps = [ ":blink_platform_public_deps", ...]` (platform/BUILD.gn:1831-1833) and that group has
  `"//third_party/blink/public/common"` in `public_deps` (platform/BUILD.gn:318), which has `public_deps = [ ":headers", ... ]`
  (public/common/BUILD.gn component("common")). `bb/bb_profile.h` is listed in `source_set("headers")` by 01-core-profile.patch.
  => the include in battery_manager.cc passes `gn check` by reading; adding a battery dep is NOT needed.
* checkdeps: modules/DEPS:17 `+third_party/blink/public/common`; modules/battery/DEPS only does `-third_party/blink/renderer/modules`
  (does not touch public/common); modules/mediastream/DEPS same; core/DEPS:106; core/frame/DEPS, core/css/DEPS,
  core/execution_context/DEPS have no `-` rule on public/common; blink/common/DEPS has `+third_party/blink/public/common`
  (and `-third_party/blink`, which is overridden by the longer prefix).
* Name lookup of `bb::` inside `namespace blink`: no identifier named `bb` in the checked-out files of core/frame,
  core/css/media_values*, core/events, core/execution_context, modules/battery, modules/mediastream/media_devices.*
  (grep over the worktree, 0 hits outside the patches).
* `String::FromUtf8` overloads at this tag: `FromUtf8(base::span<const uint8_t>)` and `FromUtf8(std::string_view)`
  (platform/wtf/text/wtf_string.h:96-97). A `std::string` argument is only viable for the string_view overload
  (`span<const uint8_t>` is not constructible from a range of `char`: `LegalDataConversion<char, const uint8_t>` is false,
  base/containers/span.h:362, :391-399, :604). Same call shape as the existing
  `String::FromUtf8(device_info.device_id)` in media_devices.cc.
* navigator_language.cc: the loop variable `language` shadows the member function `NavigatorLanguage::language()` inside the loop;
  legal (no -Werror, no -Wshadow in the Chromium default set).
* `ApproximatedDeviceMemory` is compiled in `source_set("common")` of third_party/blink/common (BUILD.gn:153), the same set that
  gets `bb/bb_profile.cc` (01-core-profile.patch), so no export problem; in the browser the caller is
  content/browser/client_hints/client_hints.cc:239-251 (`Initialize()`, `GetApproximatedDeviceMemory()`, `CHECK_LT(0.0, ...)`,
  the profile value is >= 2).
* media_devices.cc: `mojom::blink::MediaDeviceType::{kMediaAudioInput,kMediaVideoInput,kMediaAudioOutput,kNumMediaDeviceTypes}` are used
  in the same file (lines 110-116, 507-512, 1298-1307); `BbMaxDevicesOfType` is in the anonymous namespace and used once; the `break`
  leaves only the `j` loop. Every producer of the JS device list: only `DevicesEnumerated` (media_devices.cc:1450-1545) plus
  `OnSelectAudioOutputResult` (:906-912, one device chosen by the user in a browser prompt, by design not filtered).
  Browser side (content/browser/renderer_host/media/media_devices_manager.cc:1285-1301): WITHOUT microphone/camera permission the
  browser already returns only the first device of each kind (`break` after the first element), so counts >= 1 change nothing there;
  `RankDevices` (:279-309) may move the user-preferred input first, so "first N" is "the N highest ranked", still openable ids.
* MSVC /std:c++20 /W4 stub compile of the ACTUAL text of screen.cc `namespace { BbPositive, BbScreenProfile, BbApplyScreenProfile }`
  and of media_devices.cc `BbMaxDevicesOfType`, against the real bb_profile.h: 0 warnings, 0 errors (executed; proves language level
  only). Run result for profile width 1920 / height 1080 / avail_height 1040 on a real 2560x1440 screen: screen 1920x1080, avail
  (0,0,1920,1040).
* BB-BEGIN / BB-END balance of the 9 files: 2/2, 4/4, 2/2, 2/2, 2/2, 2/2, 6/6, 2/2, 4/4 (executed); patches LF only, newline at EOF.
* Whole series: `git apply --cached --check` + `--cached` apply of the 13 patches in series order on a temporary index of the pristine
  tag: 13/13 OK, 41 files (executed). No file is touched by two patches (`diff --git` headers, executed). The regenerated 30-screen.patch
  from the patched tree is byte-identical to patches/30-screen.patch except the `index` lines (executed).

### 7.3 Result

No compile, link, gn, dep-rule, plugin or crash defect found in 04-navigator, 30-screen, 33-media; no patch was changed by the verifier.
New behaviour notes (no code change; generator / owner decisions):
1. Windows lists audio devices as [default, communications, real...] (7.1 D5), so a profile `audio_inputs:1` / `audio_outputs:1` (the
   example of ENGINE.md section 1) shows ONLY the virtual "default" entry. Native Chrome on Windows with permission and one microphone
   shows 3 audioinput and 3 audiooutput entries, so counts of 1 are not native-looking; use 3 per kind for a host with one device, or the
   host's real count. Without permission the browser itself already sends one device per kind.
2. D3 above: a complete HDR hide needs `CalculateDeviceSupportsHDR` AND `CalculateColorGamut`; both are product decisions.
3. `Screen::AreWebExposedScreenPropertiesEqual` still compares the REAL ScreenInfo, so `screen.onchange` / the `change` event of
   getScreenDetails() fires when the real display changes although the profile values are constant (no value leaks, only the timing).
4. `ScreenDetailed::label()` returns the real display label (permission gated).
