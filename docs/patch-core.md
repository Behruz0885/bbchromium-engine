# patch-core: profile parser, switch forwarding, UA / UA-CH / Accept-Language, navigator.*

Author role: "core". Tag: 159.0.8154.59. Status of every claim below: "applies cleanly, symbols verified"
(nothing here was compiled; the pure hash part was compiled and tested standalone with MSVC). Anything not
verifiable without a build is marked UNVERIFIED.

Series (`patches/series.core`): `01-core-profile.patch`, `02-switch-forwarding.patch`, `03-ua-headers.patch`,
`04-navigator.patch`. New file (not in a patch): `files/third_party/blink/common/bb/bb_profile.cc`
(the header `files/third_party/blink/public/common/bb/bb_profile.h` was not touched).

All hooks are wrapped in `// BB-BEGIN <area>` / `// BB-END <area>` and start with
`blink::bb::GetProfile()`; with no/invalid switch every hook falls through to Chromium's original code (rule 1).

## 01-core-profile.patch (BUILD.gn wiring only)

* `third_party/blink/common/BUILD.gn`: `"bb/bb_profile.cc"` added to `source_set("common")` `sources` (this target
  already has `configs += [":blink_common_implementation"]` = `BLINK_COMMON_IMPLEMENTATION=1`, so `BLINK_COMMON_EXPORT`
  exports the symbols from the `blink_common` component; `deps` already contains `//base`, which holds base64url,
  JSON reader, values, command line, no_destructor).
* `third_party/blink/public/common/BUILD.gn`: `"bb/bb_profile.h"` added to `source_set("headers")` `sources`.
  That target's `visibility` already admits `//chrome/*`, `//components/*`, `//content/*`, `//third_party/blink/*`
  and `deps` already has `:common_export`, so `gn check` can resolve the include from every file patched below.
* DEPS: `third_party/blink/common/DEPS` has `+base` and `+third_party/blink/public/common`;
  `content/browser/DEPS`, `chrome/DEPS`, `chrome/browser/DEPS` have `+third_party/blink/public/common`;
  `components/embedder_support/DEPS` has `+third_party/blink/public/common`; `renderer/core/DEPS` has it too.
  No DEPS edit is needed.

### bb_profile.cc (what it does)
* `ParseProfileSwitchValue`: non-empty, `<= kMaxSwitchLength` -> `base::Base64UrlDecode(..., IGNORE_PADDING, &json)`
  (enum at `base/base64url.h`: REQUIRE_PADDING / IGNORE_PADDING / DISALLOW_PADDING; the contract says "no padding",
  IGNORE_PADDING accepts that and also tolerates `=`) -> `base::JSONReader::ReadDict(json, JSON_PARSE_RFC, 8)`
  -> `v == 1` (int) and `seed` (integral, 0..4294967295; read with FindDouble because the JSON reader turns integers
  above INT_MAX into doubles) are mandatory; everything else is optional.
* Defensive typing: wrong type / out of range / malformed string drops THAT field. Lists are all-or-nothing.
  Ranges: hwc 1..256, device_memory_gb in {2,4,8,16,32} (see "Notes"), touch 0..64, screen 1..65535, depth 1..48,
  languages: 1..16 tags of `[A-Za-z0-9-]` (so the Accept-Language header cannot be injected), brands/versions
  printable ASCII without `"` and `\`, UA string 1..512 printable ASCII (no CR/LF), timezone `[A-Za-z0-9_/+-]`,
  fonts: no control characters, <= 1024 entries; `fonts.mode=allowlist` with an empty/invalid list is downgraded to
  kOff (an allowlist of nothing would hide every font). Noise `level` only 0/1.
* `GetProfile()`: function-local `static const base::NoDestructor<std::unique_ptr<const Profile>>`, built from
  `base::CommandLine::ForCurrentProcess()`; returns nullptr (without latching) if the command line is not yet
  initialised. One `LOG(WARNING)` (no value printed) only when the switch is present+invalid and the process has no
  `--type` (browser process).
* `Hash32` = chained murmur3 `fmix32` over (seed, salt, lo32(value), hi32(value)); `UnitNoise` = `Hash32 / 2^31 - 1`
  in `[-1, 1 - 2^-31]`. Local MSVC test (`/W4 /WX`, extracted from the `BB-PURE` region of the shipped file):
  determinism over 100k inputs, mean -0.0008 over 1M samples, chi-square(15 dof) 16.2 (limit 37.7), avalanche
  16.005 flipped bits (ideal 16), 0 cross-seed and 0 cross-salt collisions in 100k, 64-bit high word matters.
  Pinned values (regression guard): `Hash32(0,0,0)=e4311260`, `Hash32(1,kSaltCanvas,0)=29580881`,
  `Hash32(1,kSaltCanvas,1)=8fa2f499`, `Hash32(1,kSaltCanvas,0x100000000)=ea3bdbbb`.

Symbols verified in the tree: `base/base64url.h` (`Base64UrlDecode`, `Base64UrlDecodePolicy`), `base/json/json_reader.h`
(`ReadDict(std::string_view, int, size_t)`, `JSON_PARSE_RFC`, `json_internal::kAbsoluteMaxDepth=200` in
`base/json/json_common.h`), `base/values.h` (**`base::DictValue` / `base::ListValue`; there is NO `Value::Dict` /
`Value::List` alias at this tag**; `FindInt/FindDouble/FindBool/FindString/FindDict/FindList`, `GetIfDouble`,
`ListValue::operator[]`), `base/command_line.h` (`InitializedForCurrentProcess`), `base/no_destructor.h`.

## 02-switch-forwarding.patch
* `content/browser/renderer_host/render_process_host_impl.cc`: `RenderProcessHostImpl::PropagateBrowserCommandLineToRenderer`
  (called from `AppendRendererCommandLine`, line ~3870) has `static const char* const kSwitchNames[]`, applied with
  `renderer_cmd->CopySwitchesFrom(browser_cmd, kSwitchNames)` (copies the switch WITH its value when present).
  Added `blink::bb::kProfileSwitch` as first element. Dedicated, shared and service workers run inside renderer
  processes, so this covers them.
* `content/browser/gpu/gpu_process_host.cc`: file-level `kSwitchNames` -> `cmd_line->CopySwitchesFrom(browser_command_line,
  kSwitchNames)` (line ~1384). Added the same entry because ENGINE.md lists it; no GPU-side consumer exists in
  my patches (WebGL values are read in the renderer).
* Not forwarded on purpose: utility / network service (UA, UA-CH and Accept-Language reach the network service as
  parameters computed in the browser process). If the timezone author needs the switch in utility processes, add it to
  the `kSwitchNames` of `content/browser/service_host/utility_process_host.cc` (not verified by me).
* Windows command-line limit: CreateProcess takes 32 767 chars; the switch is capped at 24 000 and is repeated on
  the GPU and renderer lines. Keep real profiles below ~16 000 chars (they are normally 1-3 KB).

## 03-ua-headers.patch (one source: the browser process)
How the value reaches every consumer (all verified by reading the callers):

| consumer | where it comes from |
|---|---|
| HTTP `User-Agent` (profile network contexts) | `network_context_params->user_agent = embedder_support::GetUserAgent()` in `chrome/browser/net/system_network_context_manager.cc:1005` (ConfigureDefaultNetworkContextParams, called from `ProfileNetworkContextService::ConfigureNetworkContextParamsInternal`) |
| main-frame `navigator.userAgent`, `appVersion`, `userAgentData` | `RenderProcessHostImpl::Init` -> `InitializeRenderer(GetContentClient()->browser()->GetUserAgent(), ...GetUserAgentMetadata(), ...)` (render_process_host_impl.cc:2083) -> `RenderThreadImpl::InitializeRenderer` stores them -> `RendererBlinkPlatformImpl::UserAgent()/UserAgentMetadata()` -> `ExecutionContext` |
| dedicated worker | `core/workers/dedicated_worker.cc:551-552` passes `execution_context->UserAgent()` / `GetUserAgentMetadata()` of the parent into the creation params; `worker_global_scope.cc:934` stores them |
| shared worker | `shared_worker_host.cc:487` browser client `GetUserAgent()/GetUserAgentMetadata()` |
| service worker | `service_worker_version.cc:2865-2866` same calls |
| navigation request (UA when no DevTools override) | `navigation_request.cc:392` `browser()->GetUserAgent()` |
| `Sec-CH-UA*` request headers | `content/browser/client_hints/client_hints.cc:713` `delegate->GetUserAgentMetadata()` -> `components/client_hints/browser/client_hints.cc:149` `embedder_support::GetUserAgentMetadata()` |

`ChromeContentBrowserClient::GetUserAgent()/GetUserAgentMetadata()` (chrome_content_browser_client.cc ~8119) simply call
`embedder_support::GetUserAgent()/GetUserAgentMetadata()`, so the hooks live in `components/embedder_support/user_agent_utils.cc`:
* `GetUserAgent()`: if `ua.string` is set it is returned before the `--user-agent` path.
* `GetUserAgentMetadata(bool only_low_entropy_ch)`: Chromium's body is renamed to a file-static
  `GetChromiumUserAgentMetadata` (3 early returns stay untouched) and a new `GetUserAgentMetadata` wraps it and overlays
  profile fields. Low entropy set (brands, mobile, platform) is applied always; high entropy set (full_version_list,
  full_version, platform_version, architecture, bitness, model, wow64; `form_factors` is recomputed through
  `GetFormFactorsClientHint` when `mobile` is set) only when `!only_low_entropy_ch`. Undefined fields keep Chromium's value.
* Checked: no hard-coded UA and no "reduced UA" substitution exists in Blink (`grep Mozilla/5.0|ReducedUserAgent` over
  core/frame, core/workers, core/execution_context, modules/service_worker, public/platform, content/renderer: only the
  `navigator.platform` reduction in `navigator_base.cc`, handled in patch 04). There is no `GetUserAgentBasedOnPolicy`
  at this tag.
* Accept-Language (`chrome/browser/chrome_content_browser_client.cc`):
  - `GetAcceptLangs()` returns the profile list joined by "," (used by navigation_url_loader_impl.cc:2102,
    prefetch_url_loader_service_context.cc:280, speech_recognition_dispatcher_host.cc:240).
  - `ConfigureNetworkContextParams()` post-processes the params built by `ProfileNetworkContextService` and sets
    `accept_language = net::HttpUtil::GenerateAcceptLanguageHeader(joined)` (same helper the pref path uses,
    `net/http/http_util.h:256`), i.e. `de-DE,de;q=0.9,en-US;q=0.8,en;q=0.7`.
  - `navigator.languages` / `navigator.language` come from the same list in Blink (patch 04).

Residual Accept-Language sources I could NOT patch (files outside my ownership), see open questions:
`chrome/browser/renderer_preferences_util.cc:208` (RendererPreferences.accept_languages; harmless for navigator because
patch 04 overrides it, still feeds `Settings::GetAcceptLanguages`) and
`ProfileNetworkContextService::UpdateAcceptLanguage()` (re-sends the PREF value to the network context if
`intl.accept_languages` ever changes at run time, which would replace our header; the manager should also write the
same list into the profile's `intl.accept_languages` pref as belt and braces).

## 04-navigator.patch
| API | hook (file : function) | covers |
|---|---|---|
| `hardwareConcurrency` | `core/frame/navigator_concurrent_hardware.cc : NavigatorConcurrentHardware::hardwareConcurrency` | `NavigatorBase::hardwareConcurrency()` calls it, then applies the DevTools probe override; `Navigator` and `WorkerNavigator` both derive from `NavigatorBase` -> window + all workers |
| `deviceMemory` | `blink/common/device_memory/approximated_device_memory.cc : ApproximatedDeviceMemory::GetApproximatedDeviceMemory` | `NavigatorDeviceMemory::deviceMemory()` (window + workers) AND the browser-side `Device-Memory`/`Sec-CH-Device-Memory` headers (`content/browser/client_hints/client_hints.cc:244`) from one funnel |
| `platform` | `core/execution_context/navigator_base.cc : NavigatorBase::platform` | `Navigator::platform()` falls back to it unless a DevTools `NavigatorPlatformOverride` setting exists; `WorkerNavigator` uses it directly. NOTE: `NavigatorID::platform()` (the function named in the brief) is NOT reached on Windows/macOS/Linux because `NavigatorBase::platform()` overrides it without calling it, so hooking `navigator_id.cc` would be a no-op |
| `languages`, `language` | `core/frame/navigator_language.cc : NavigatorLanguage::EnsureUpdatedLanguage` | window + worker; array identity/caching (`IsLanguagesDirty`) unchanged, DevTools Accept-Language probe override still wins |
| `maxTouchPoints` | `core/events/navigator_events.cc : NavigatorEvents::maxTouchPoints` | window only (the API does not exist on WorkerNavigator) |
`navigator.userAgent/appVersion/userAgentData` need no Blink hook (single browser source, patch 03). `navigator.webdriver`,
`vendor`, `product`, `appName` untouched.

Same value in iframes/workers: every hook reads the process-wide immutable `GetProfile()`; all renderer processes get
the same switch (patch 02), and the three browser-computed strings (UA, metadata, Accept-Language) are computed once
per process from the same object. Out-of-process iframes live in other renderer processes with the same switch.

Threading: `GetProfile()` is safe from any thread (C++11 thread-safe static, immutable object, command line is
read-only after start-up). The Blink hooks run on the main thread and on worker threads; none touches GC state.

## What could still break at compile time (honest list)
1. `base::NoDestructor<std::unique_ptr<const Profile>>` constructed from a prvalue `unique_ptr<const Profile>`
   (`LoadProfileFromCommandLine()` returns `unique_ptr<const Profile>` from a `unique_ptr<Profile>` local: relies on
   implicit move-on-return for converting constructors, fine in C++20 clang) - UNVERIFIED by compiler.
2. `for (const auto [name, value] : *params)` over `base::DictValue` (structured bindings on the dict const iterator;
   the usual Chromium idiom) - UNVERIFIED by compiler.
3. `-Wimplicit-int-conversion` is enabled for `//third_party/blink/common` (BUILD.gn cflags); I used explicit casts
   everywhere I could see a narrowing, but only a build proves it.
4. `String::FromUtf8(std::string)` relies on the `std::string_view` overload (`wtf_string.h:97`); `std::string` also
   matches no other overload.
5. `user_agent_utils.cc` now has a file-static function defined between two exported ones (style only).
6. `blink::bb` must not collide with an existing `bb` name inside `namespace blink` in the files touched; I always
   spell `blink::bb::` fully.

## Acceptance tests (local only)
Launch: `chrome.exe --user-data-dir=C:\tmp\bb1 --bb-profile=<b64> file:///C:/tmp/t.html`. Make `<b64>`:
`[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($json)).TrimEnd('=').Replace('+','-').Replace('/','_')`.
Profile P1 (all ids as in ENGINE.md section 1): `ua.string` = the sample UA, `ua.nav_platform=Win32`,
`ua.platform=Windows`, `ua.platform_version=15.0.0`, `ua.architecture=x86`, `ua.bitness=64`, `ua.model=""`, `ua.wow64=false`,
`ua.brands/full_version_list` as sample, `navigator = {hardware_concurrency:6, device_memory_gb:4, languages:["de-DE","de","en-US","en"], max_touch_points:0}`.

T1 (window == iframe == 3 worker types) - expected: every line identical, `{hc:6, dm:4, plat:"Win32", langs:"de-DE,de,en-US,en", lang:"de-DE"}`:
```js
const dump = n => JSON.stringify({hc:n.hardwareConcurrency, dm:n.deviceMemory, plat:n.platform,
  langs:n.languages.join(','), lang:n.language, ua:n.userAgent, av:n.appVersion});
const body = `const dump = ${dump.toString()};`;
const ded = URL.createObjectURL(new Blob([body + 'postMessage(dump(navigator));']));
const shr = URL.createObjectURL(new Blob([body + 'onconnect = e => e.ports[0].postMessage(dump(navigator));']));
new Worker(ded).onmessage = e => console.log('dedicated', e.data);
const sw = new SharedWorker(shr); sw.port.onmessage = e => console.log('shared', e.data); sw.port.start();
console.log('window', dump(navigator));
const f = document.createElement('iframe'); f.onload = () => console.log('iframe', dump(f.contentWindow.navigator));
document.body.append(f);
```
(service worker: serve `sw.js` containing `const dump=...;` plus `onmessage = e => e.source.postMessage(dump(navigator))` from the local http server above, register it, and `postMessage` it from the page; blob: URLs cannot be service workers.)

T2 (UA-CH, window == header == worker). Local server (save as `echo.py`, run `python echo.py`, open `http://localhost:8080/`) that prints the request headers and asks for the high entropy hints:
```python
import http.server
class H(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        print({k: v for k, v in self.headers.items() if k.lower() in ('user-agent', 'accept-language') or k.lower().startswith('sec-ch-')})
        self.send_header('Accept-CH', 'Sec-CH-UA-Full-Version-List, Sec-CH-UA-Platform-Version, Sec-CH-UA-Arch, Sec-CH-UA-Bitness, Sec-CH-UA-Model, Sec-CH-UA-WoW64')
        super().end_headers()
http.server.test(H, port=8080)
```
Expected: reload once,
then `User-Agent` == `ua.string`; `Sec-CH-UA` == the profile brands (major versions); `Sec-CH-UA-Platform: "Windows"`;
`Sec-CH-UA-Platform-Version: "15.0.0"`; `Accept-Language: de-DE,de;q=0.9,en-US;q=0.8,en;q=0.7`.
In page and in a worker: `(await navigator.userAgentData.getHighEntropyValues(['platformVersion','architecture','bitness','model','fullVersionList','wow64','uaFullVersion']))`
== the profile values; `navigator.userAgentData.brands` == profile brands; `navigator.appVersion` == UA minus `Mozilla/`.

T3 (inert): same page with (a) no switch, (b) `--bb-profile=!!!`, (c) a valid base64url of `{"v":2,"seed":1}`, (d) `{"seed":1}`:
all four must print exactly vanilla Chromium values (real `hardwareConcurrency`, `deviceMemory` bucket, `languages` of the
host, real UA) and Chromium must start normally; only (b),(c),(d) log one `--bb-profile is present but invalid` line (browser
process, no value in the message).

T4 (defensive typing): `{"v":1,"seed":7,"navigator":{"hardware_concurrency":"8","device_memory_gb":3,"languages":["de_DE"],"max_touch_points":-1},"ua":{"string":"x\r\ny"}}`
-> profile loads (seed ok) but every listed field is ignored: vanilla `hardwareConcurrency/deviceMemory/languages/maxTouchPoints/userAgent`, no crash.

T5 (determinism helper, no browser): run `scripts\core-tests\run-hash-test.bat` (extracts the `BB-PURE` region of the shipped
`bb_profile.cc`, builds it with MSVC `/W4 /WX`, prints the pinned values listed under 01, expects `PASS`). Same `seed` -> same bytes in every process and run;
different `seed` -> different values (0 collisions in 100k).

## Notes, conflicts and open questions
1. `bb_profile.h` says deviceMemory buckets are "0.25, 0.5, 1, 2, 4, 8"; at tag 159 desktop is the nearest power of two
   clamped to [2, 32] (`approximated_device_memory.cc`, 2.0f/32.0f). The parser therefore accepts only 2/4/8/16/32.
   The header comment should be corrected by whoever owns it.
2. Files outside my ownership list that patch 04 had to touch because they are the only code paths: 
   `core/execution_context/navigator_base.cc` (`platform()`) and `core/events/navigator_events.cc` (`maxTouchPoints`),
   plus `blink/common/device_memory/approximated_device_memory.cc` (inside my `blink/common/**`). If another author
   needs them, split the hunks.
3. Needs a hook the brief did not give me: `chrome/browser/renderer_preferences_util.cc:208` and
   `chrome/browser/net/profile_network_context_service.cc` (`ComputeAcceptLanguage`, `UpdateAcceptLanguage`) would make
   the Accept-Language sources fully native; today the manager must also mirror the list into `intl.accept_languages`.
4. `Intl` default locale: per DESIGN-INPUT 2.9 it follows the browser UI locale, not `navigator.languages`; set
   `--lang=<locale>` in the manager (standard Chromium switch, no patch). UNVERIFIED by me.
5. `max_touch_points = 0` does not change `'ontouchstart' in window` or the `(pointer: ...)` media features (T18):
   those live in `Settings`/`WebPreferences`/media-feature code owned by nobody in my scope.
6. The brands in the profile must always be set: a non-Google-branded build has no "Google Chrome" brand in its real
   list; with `brands` empty Chromium's own (Chromium + GREASE) list is sent.
7. GPU / utility forwarding: GPU done (listed in ENGINE.md); utility not done (nobody needs it yet).
8. `GetUserAgent()` also feeds browser-internal requests (updater, sync, safe browsing use their own clients in most cases;
   anything using `embedder_support::GetUserAgent()` will carry the profile UA). Intentional.
