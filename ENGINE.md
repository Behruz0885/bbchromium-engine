# BrowserBest Chromium ("bbchromium") - engine contract

A patched Chromium 159 that presents a **per-profile browser identity from native code**, so that every
surface (main thread, iframes, dedicated/shared/service workers, HTTP headers) agrees and nothing is
injected through JavaScript. It is driven by the Rust manager (`browserbest/`) through ONE command-line
switch. Without that switch the engine behaves exactly like vanilla Chromium.

Source of truth for the code: `C:\BrowserBest\engine\chromium` (blobless sparse clone of tag `159.0.8154.59`).
This file is BINDING for everyone who writes patches. Facts about the research that led here:
`C:\BrowserBest\research\` (03-fingerprint.md, 02-engines.md, 00-critic.md).

## 0. Scope and non-goals

* Purpose: a user who owns several YouTube channels / Google accounts keeps them in isolated profiles whose
  browser-level identity (canvas/WebGL/audio/fonts/hardware/UA/timezone) is stable per profile and differs
  between profiles. This is the same capability the paid products sell and that Brave ("farbling"), Tor Browser
  and Firefox (`resetFingerprinting`) ship for privacy.
* NOT a goal and not to be built: anything that fakes engagement, solves/bypasses CAPTCHAs, defeats account
  verification, or exists to evade a ban. No automation hooks. No `navigator.webdriver` games (it stays false
  because the manager never launches with automation flags).
* The engine must stay a normal, auto-update-free Chromium: no phone-home, no extra network endpoints. NOTE (docs/patch-review.md SR.11): measured, the stock
  behaviour of the build DOES contact Google in the background; the manager therefore always launches the engine with a fixed set of egress switches
  (`bb-launch/src/args.rs`). Starting `chrome.exe` by hand with only `--bb-profile` is not silent.

## 1. The switch

`--bb-profile=<base64url(JSON)>` (RFC 4648 section 5, no padding, <= 24 000 chars). Parsed ONCE per process into an
immutable `blink::bb::Profile`. Missing, empty or invalid (bad base64 / bad JSON / unknown `v`) => `GetProfile()`
returns `nullptr` and **every patch is inert**. Never crash on bad input; log once (`LOG(WARNING)`) in the browser
process only.

JSON schema v1 (all keys optional except `v` and `seed`; an absent key means "leave Chromium's real value"):

```json
{
  "v": 1,
  "seed": 3141592653,
  "ua": {
    "string": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36",
    "brands": [["Not/A)Brand", "8"], ["Chromium", "159"], ["Google Chrome", "159"]],
    "full_version_list": [["Not/A)Brand", "8.0.0.0"], ["Chromium", "159.0.8154.59"], ["Google Chrome", "159.0.8154.59"]],
    "full_version": "159.0.8154.59",
    "platform": "Windows",
    "platform_version": "15.0.0",
    "architecture": "x86",
    "bitness": "64",
    "model": "",
    "wow64": false,
    "mobile": false,
    "nav_platform": "Win32"
  },
  "navigator": { "hardware_concurrency": 8, "device_memory_gb": 8, "languages": ["de-DE", "de", "en-US", "en"], "max_touch_points": 0 },
  "screen": { "width": 1920, "height": 1080, "avail_width": 1920, "avail_height": 1040, "color_depth": 24, "pixel_depth": 24 },
  "timezone": "Europe/Berlin",
  "webgl": {
    "vendor": "Google Inc. (Intel)",
    "renderer": "ANGLE (Intel, Intel(R) UHD Graphics 630 (0x00003E92) Direct3D11 vs_5_0 ps_5_0, D3D11)",
    "params": { "MAX_TEXTURE_SIZE": 16384, "MAX_VIEWPORT_DIMS": [32767, 32767], "MAX_RENDERBUFFER_SIZE": 16384 }
  },
  "webgpu": { "vendor": "intel", "architecture": "gen-9", "device": "", "description": "" },
  "canvas":  { "noise": 1 },
  "audio":   { "noise": 1 },
  "rects":   { "noise": 1 },
  "fonts":   { "mode": "allowlist", "list": ["Arial", "Calibri", "Cambria", "Consolas", "Courier New", "Georgia", "Segoe UI", "Tahoma", "Times New Roman", "Verdana"] },
  "media":   { "audio_inputs": 3, "video_inputs": 1, "audio_outputs": 3 }
}
```

Notes on the sample: `webgpu.device` / `webgpu.description` are empty strings in stock Chromium too (an identity string there would be a tell).
The `media` counts are LIMITS on what `enumerateDevices()` returns, never padding. Windows lists audio devices as
[default, communications, real devices...], so one microphone is 3 `audioinput` entries in a genuine Chrome; `video_inputs` is 0 or 1.
`navigator.languages` / `Accept-Language` carry at most 10 entries (Chrome trims longer lists). `kMaxSwitchLength` is 16000.

Rules for values: the Rust side (`bb-fingerprint`) guarantees internal consistency (UA string <-> brands <-> platform <->
GPU <-> screen <-> timezone <-> languages) and that the Chromium major in `ua` equals the engine's real major.
C++ never "repairs" values; it applies them.

## 2. Where the code lives (layering is part of the contract)

| What | Path in the Chromium tree | Notes |
|---|---|---|
| Parser + helpers (NEW files) | `third_party/blink/public/common/bb/bb_profile.h`, `third_party/blink/common/bb/bb_profile.cc` | Part of `//third_party/blink/common` (a component linked into BOTH the browser and renderer processes, and used by workers). Uses `base::CommandLine`, `base::JSONReader`, `base::Base64UrlDecode`. Export macro `BLINK_COMMON_EXPORT`. BUILD.gn + export lists patched. |
| Switch name | `blink::bb::kProfileSwitch = "bb-profile"` | |
| Forward the switch to child processes | `content/browser/renderer_host/render_process_host_impl.cc` (`kSwitchNames`), `content/browser/gpu/gpu_process_host.cc` (`kSwitchNames`), utility/network service launch if they have an equivalent list | Without this the renderer never sees the switch. |
| HTTP headers `User-Agent`, `sec-ch-ua*`, `Accept-Language` | `components/embedder_support/user_agent_utils.cc` (`GetUserAgent`, `GetUserAgentMetadata`), `content/common/user_agent.cc`, `chrome/browser/chrome_content_browser_client.cc` (`GetUserAgent*`, `GetAcceptLangs`) | Browser process. Must equal what JS sees. |
| `navigator.*`, `screen.*` | `third_party/blink/renderer/core/frame/navigator*.cc`, `.../navigator_concurrent_hardware.cc`, `.../modules/device_memory/`, `.../core/frame/screen.cc`, `.../modules/ua/` (`NavigatorUAData`) | Window AND `WorkerNavigator` (workers must match). |
| Canvas | `third_party/blink/renderer/modules/canvas/**` (2D `getImageData`, `toDataURL`, `toBlob`, `convertToBlob`), `core/html/canvas/**` | deterministic noise on the READ-BACK path only, never on what is drawn/displayed. |
| ClientRects / text metrics | `third_party/blink/renderer/core/dom/element.cc`, `core/dom/range.cc`, `core/geometry/dom_rect*.cc`, `modules/canvas/canvas2d/canvas_rendering_context_2d.cc` (`measureText`) | |
| WebGL / WebGL2 / WebGPU | `third_party/blink/renderer/modules/webgl/webgl_rendering_context_base.cc` (`getParameter`, `readPixels`, `getSupportedExtensions` untouched), `modules/webgpu/gpu_adapter.cc` (`info`) | Also `OffscreenCanvas` in workers (same code path). |
| Audio | `third_party/blink/renderer/modules/webaudio/analyser_node.cc`, `audio_buffer.cc`, `offline_audio_context.cc` | tiny deterministic noise on values READ by script. |
| Fonts | `third_party/blink/renderer/platform/fonts/font_cache.cc` / `win/font_cache_skia_win.cc`, `modules/font_access/` (`queryLocalFonts`) | allowlist mode: a family that is not in the list resolves exactly as an UNINSTALLED family would. |
| Timezone | process start-up of browser + renderer + utility: set the ICU default zone (`icu::TimeZone::adoptDefault`) then notify V8 | Must be effective in workers (they share the renderer process), and in `Intl`, `Date`, `toLocaleString`. |
| Media devices / battery / speech voices | `third_party/blink/renderer/modules/mediastream/media_devices.cc`, `modules/battery/`, `modules/speech/` | lowest priority. |

**The paths above are STARTING POINTS verified only for existence of the directories.** If a file does not exist at tag
159.0.8154.59 (for example `content/common/user_agent.cc` does not), find the real location with `git ls-tree -r --name-only HEAD | grep`
(inside the sparse clone, `git grep` only searches checked-out paths, so add directories with `git sparse-checkout add`).
The C++ API every patch is written against is `files/third_party/blink/public/common/bb/bb_profile.h` (already written; the core
author implements `bb_profile.cc`, others only include the header).

## 3. Rules every patch MUST follow

1. **Inert without the switch.** First line of every hook: `const auto* bb = blink::bb::GetProfile(); if (!bb || !bb->has_X) return <original path>;`.
2. **Deterministic.** Noise is a pure function of `(seed, surface salt, input bytes / coordinates)`. No `base::RandUint64`, no time, no per-call state. Reading the same canvas twice gives identical bytes; two different profiles (seeds) differ.
3. **Same answer everywhere.** Main thread, iframe, dedicated worker, shared worker, service worker, `OffscreenCanvas`, `WorkerNavigator`, HTTP header: one source (`bb_profile`), never a copy of a value.
4. **Native-looking.** Patch the C++ implementation, never wrap/override JS functions. `Function.prototype.toString`, property descriptors, prototypes and error messages must stay untouched.
5. **Small noise, no visible damage.** Canvas/audio/rect noise must not change what the user sees: apply only to bytes returned to script. Magnitude: canvas = +-1 on the LSB of a pseudo-random ~1/16 subset of RGB channels (never touch alpha, never touch fully transparent pixels, skip flat single-colour images smaller than 16 pixels), audio = |delta| <= 1e-7 relative, rects = |delta| <= 1e-4 px.
6. **Minimal diff.** Prefer adding code in the new `bb/` files and one-line hooks in existing files. Each hook is surrounded by `// BB-BEGIN <area>` / `// BB-END` comment lines so a rebase conflict is easy to find.
7. **Build hygiene.** Every new `.cc` is in the right `BUILD.gn` `sources`; every new dependency is in `deps`; includes are IWYU-correct; no new Mojo/IPC; no `base::` API that does not exist in this tag - **grep it in the tree before using it**.
8. **No secrets, no network, no logging of values** (the profile JSON can contain nothing secret, but do not add log spam).

## 4. Patch repository layout (`C:\BrowserBest\engine\`)

```
ENGINE.md                this file
chromium\                sparse blobless clone of tag 159.0.8154.59 (READ-ONLY reference; do not commit there)
patches\NN-area-name.patch   unified diffs, paths relative to the repo root, applied in the order of patches\series
patches\series           one patch file name per line
files\                   NEW files, same relative paths as in the Chromium tree (copied over by scripts\apply.ps1)
docs\                    design input, review reports
scripts\                 apply / build / package scripts and the CI workflow
```

A patch is valid only if `git apply --check` succeeds for the whole series on a pristine checkout of the tag, in
series order. New files go in `files\` (not in patches) except when they must be created by a patch to keep the
diff self-contained.

## 5. Build facts to respect (details in `docs\BUILD.md`)

* Windows x64, release, **not** an official (Google-signed) build: `is_official_build=false`, `is_debug=false`,
  `chrome_pgo_phase=0`, `proprietary_codecs=true`, `ffmpeg_branding="Chrome"` (H.264/AAC for user's own use),
  `enable_widevine=true` (the CDM itself is NOT redistributable; it is copied from the user's installed Chrome),
  `google_api_key`-style keys unset, `enable_nacl=false`, `symbol_level=0`.
* The user's PC has 34 GB free disk and 7.6 GB RAM: **it cannot build Chromium**. Builds run in CI / a rented VM.
* Chromium releases every two weeks: patches must be small and rebase-friendly (`git apply --3way`).
