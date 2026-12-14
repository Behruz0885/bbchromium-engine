# review2-core-ua: adversarial compile-and-runtime review of 01-core-profile, 02-switch-forwarding, 03-ua-headers, bb_profile.cc

Tag 159.0.8154.59. Reviewer group "core-ua". Nobody built Chromium. Wording used below:
"symbol verified at <file:line>" = read in the tag tree (pristine line numbers), "executed" = something was really run,
"UNVERIFIED because ..." = not proven. The words "it compiles" are not used for Chromium code.

Owned: patches/01-core-profile.patch, patches/02-switch-forwarding.patch, patches/03-ua-headers.patch,
files/third_party/blink/common/bb/bb_profile.cc. Not edited: bb_profile.h (binding), 04-navigator.patch (other owner).

## 1. What changed (summary)

* bb_profile.cc: NO change needed (see section 3).
* 01, 02: NO change needed.
* 03-ua-headers.patch REGENERATED. It now touches 5 files (was 2):
  1. chrome/browser/chrome_content_browser_client.cc: the network-context hook now builds the header as
     `GenerateAcceptLanguageHeader(ExpandLanguageList(join(languages)))` (was: no ExpandLanguageList).
  2. chrome/browser/net/profile_network_context_service.cc (NEW hunk): `ComputeAcceptLanguage()` returns the profile
     list first. Reason: `UpdateAcceptLanguage()` re-sends `ComputeAcceptLanguage()` to every NetworkContext when
     `intl.accept_languages` changes at run time and would silently replace our header with the real pref.
  3. chrome/browser/preloading/prefetch/prefetch_service/chrome_prefetch_service_delegate.cc (NEW hunk):
     `GetAcceptLanguageHeader()` returns the profile list first. Reason: PrefetchService::CreateIsolatedNetworkContext
     (content/browser/preloading/prefetch/prefetch_service.cc:1715) copies this value into a separate NetworkContext
     used for cross-site Speculation Rules prefetch; it read the real pref (chrome_prefetch_service_delegate.cc:37-39).
  4. chrome/browser/preloading/prefetch/prefetch_service/BUILD.gn (NEW hunk): adds
     `//third_party/blink/public/common:headers` to deps of `source_set("impl")` (the only target that compiles the file
     above; it had no blink dependency, so `gn check` would reject the new include; `gn gen` without --check would not).
  5. components/embedder_support/user_agent_utils.cc: unchanged content.
* BB-BEGIN/BB-END: 02 has 4/4, 03 has 12/12 (patch text), per source file 2/2, 2/2, 3/3, 4/4, 3/3 (executed count).
* Series proof (executed): all 13 patches applied in series order with `git apply --cached --check` + `git apply --cached`
  on a fresh index of the tag: 13/13 ok, 42 files changed, no path touched twice. The 01+02+03 result applied to a
  pristine worktree is byte-identical to the edited source worktree (diff compared with cmp). All files LF, no CR.

## 2. Verified by execution (stubs, honest scope)

MSVC (cl, VS 18) was available. Stub headers for base/ (declarations copied from the signatures read in the tag, plus a
small functional JSON/base64url/CommandLine/Value implementation) were written OUTSIDE the repo and bb_profile.cc was
compiled and run against them:
* `cl /std:c++20 /W4 /Wall` on bb_profile.cc: 0 warnings (conversion warnings such as C4244/C4267 would show).
* Functional test (all passed): the ENGINE.md section 1 example profile parses to every field (seed 3141592653 > INT_MAX
  goes through the double path; `model:""` is kept as present-and-empty); the four pinned Hash32 values of patch-core.md
  reproduce; invalid inputs (bad base64, `v`=2, missing `v`/`seed`, seed -1 / 1.5 / 2^32, root not a dict, empty, > 24000
  chars, null out pointer) return false; padded base64url is accepted; T4 defensive typing drops every wrong-typed field;
  device_memory only {2,4,8,16,32}; brand lists are all-or-nothing and reject `"`; empty or unknown font mode -> off;
  webgl params keep scalars and 1..4 element number lists only; nesting depth 7 ok / 8 rejected; noise level only 0/1;
  timezone charset; GetProfile(): nullptr (without latching) before the command line exists, then the same immutable
  object on every call.
* The exact text of the 03 `GetUserAgentMetadata` wrapper (extracted from the patched file) was compiled against the REAL
  third_party/blink/public/common/user_agent/user_agent_metadata.h of the tag and run: low-entropy call applies brands /
  mobile / platform only; high-entropy call applies full_version_list, full_version, platform_version, architecture,
  bitness, model, wow64 and recomputes form_factors from the profile mobile bit (mobile:true gives ["Mobile"]).
Limits: the stubs prove the logic and the C++ syntax/types of the files, NOT that the real Chromium headers behave the
same; that part rests on the declarations read below.

## 3. bb_profile.cc and the two BUILD.gn lines: verified by reading

base APIs (all in third_party/../base of the tag):
* Base64UrlDecode(std::string_view, Base64UrlDecodePolicy, std::string*) base/base64url.h:65; enum with IGNORE_PADDING :49-54.
  Decoder path uses no base::Feature (base/base64url.cc Base64UrlDecode -> Base64Decode), so it is safe before FeatureList.
* JSONReader::ReadDict(std::string_view, int, size_t) base/json/json_reader.h:113. The reader is the Rust serde_json_lenient
  wrapper at this tag (base/json/json_reader.cc): integers that do not fit i32 become DOUBLE
  (third_party/rust/serde_json_lenient/v0_2/wrapper/visitor.rs visit_i64/visit_u64), max_depth counts the root
  (visitor.rs ValueVisitor::new), 8 is within CHECK_LE(max_depth, 200). Deepest legal profile nesting is 4.
* base::DictValue / base::ListValue (no Value::Dict alias): FindBool/FindInt/FindDouble/FindString/FindDict/FindList
  base/values.h:319-330; ListValue size/empty/begin/end/operator[] :68-117; GetIfDouble :806 returns a value for INT and
  DOUBLE (base/values.cc:244-247), FindDouble :323 likewise, so a seed above INT_MAX (DOUBLE) and a small seed (INT) both work.
* Range-for over DictValue: const_dict_iterator::value_type = std::pair<const std::string&, const Value&>
  (base/value_iterators.h:77), so `for (const auto [name, value] : *params)` is the usual idiom.
* NoDestructor(T&&) base/no_destructor.h:105, const T* operator-> and get(). `static const NoDestructor<unique_ptr<const
  Profile>>` is legal; LoadProfileFromCommandLine() returns unique_ptr<const Profile> from a unique_ptr<Profile> local
  (implicit move on return, C++20; Chromium builds gnu++20).
* CommandLine::InitializedForCurrentProcess base/command_line.h:132; HasSwitch(const char[]) :199 (string-literal
  overload; the lower-case rule is satisfied by "bb-profile"/"type"); GetSwitchValueASCII :204;
  CopySwitchesFrom(const CommandLine&, span<const char* const>) :228 (copies the VALUE, command_line.cc:529-536).
Rules: no pointer arithmetic or raw indexing in bb_profile.cc (-Wunsafe-buffer-usage not triggered); all structs in
bb_profile.h are aggregates, which the clang plugin exempts from the complex-ctor/dtor rule
(tools/clang/plugins/FindBadConstructsConsumer.cpp:495 IsRecursivelyAggregate); BlinkDataMemberTypeChecker only looks at
/third_party/blink/renderer/ (std::vector members there are flagged; bb_profile.h is in public/common, so unaffected -
other owners: do not put std::vector members in classes under renderer/).
GN: `bb/bb_profile.cc` is in `source_set("common")` (third_party/blink/common/BUILD.gn:116, sources list from :135; new entry sorts after :139), which is the only
target `component("common")` (third_party/blink/public/common/BUILD.gn:71) pulls in and which carries
BLINK_COMMON_IMPLEMENTATION; deps has //base; public_deps has //third_party/blink/public/common:headers. The header is in
`source_set("headers")` whose deps have :common_export. Export macros are on all four exported functions. args.gn has
is_component_build=false, so exports are empty and everything lands in chrome.dll.
DEPS: third_party/blink/common/DEPS has +base and +third_party/blink/public/common; chrome/browser/DEPS:585,
content/browser/DEPS:109, components/embedder_support/DEPS:18, third_party/blink/public/common/DEPS all allow
`third_party/blink/public/common`; content/browser/gpu/DEPS and chrome/browser/{net,preloading/...} add no
-third_party rule (the chrome/browser/net/DEPS fetched from the tag only adds +components/link_header_util).

## 4. 02 switch forwarding: process analysis

* render_process_host_impl.cc `kSwitchNames` (pristine :3930) is the list applied at :4122 by
  PropagateBrowserCommandLineToRenderer, called from AppendRendererCommandLine (:3873 patched / pristine call site
  :2138), which is the ONLY renderer launch path (rg: no other caller). Spare renderers use the same Init().
* gpu_process_host.cc `kSwitchNames` (:252) is applied at :1384. No patch reads the profile in the GPU process
  (WebGL/WebGPU hooks are in blink/renderer); the entry is harmless and keeps ENGINE.md section 2 true.
* Utility / network service / crashpad: no patched code runs there. Searched chrome/{utility,renderer,common},
  content/{utility,child,gpu,app,browser,renderer,public}, components/{services,embedder_support,client_hints} for
  GetUserAgent*/embedder_support/user_agent_utils: no utility-process caller. The network service gets UA and
  Accept-Language as NetworkContextParams (services/network/network_context.cc:3441 StaticHttpUserAgentSettings).
  No ppapi at this tag. Workers (dedicated, shared, service) and out-of-process iframes run in renderers.
* The renderer DOES call embedder_support::GetUserAgent() itself: chrome/common/request_header_integrity/
  request_header_integrity_url_loader_throttle.cc:232 runs in the renderer (chrome/renderer/url_loader_throttle_provider_impl.cc:263),
  so the renderer entry of kSwitchNames is required for that path to agree with the browser UA (the feature is internal-seed
  based; irrelevant for a non-branded build but consistent).

## 5. 03 UA / UA-CH: call chain and bypass analysis (all read in the tag)

Single source: embedder_support::GetUserAgent() and GetUserAgentMetadata(). At this tag there is no GetReducedUserAgent,
no GetUserAgentBasedOnPolicy and no content/common/user_agent.cc; GetUserAgentInternal() (user_agent_utils.cc:447) handles
reduction/unified platform and is bypassed by the early return. ChromeContentBrowserClient::GetUserAgent()/GetUserAgentMetadata()
(chrome_content_browser_client.cc:8119-8125) are one-line wrappers.
* HTTP User-Agent, navigations: navigation_request.cc:392 (when no DevTools/WebContents override).
* HTTP User-Agent, everything else: network_context_params->user_agent = GetUserAgent() (content_browser_client.cc:1238,
  chrome_content_browser_client.cc:7310 and SystemNetworkContextManager::ConfigureDefaultNetworkContextParams);
  prefetch isolated context prefetch_service.cc:1686 calls embedder_support::GetUserAgent() directly.
* Renderer UA copy: RenderProcessHostImpl::Init -> InitializeRenderer(GetUserAgent(), GetUserAgentMetadata())
  (render_process_host_impl.cc:2083) -> RenderThreadImpl::InitializeRenderer stores it (render_thread_impl.cc:868-870)
  -> RendererBlinkPlatformImpl::UserAgent()/UserAgentMetadata() (renderer_blink_platform_impl.cc:348-364)
  -> LocalFrameClientImpl::UserAgent()/UserAgentMetadata() (local_frame_client_impl.cc:959-981) -> FrameLoader ->
  LocalDOMWindow::UserAgent()/GetUserAgentMetadata() (local_dom_window.cc:452-462) -> NavigatorBase::userAgent() /
  NavigatorUAData. Subresource User-Agent header set by the renderer comes from the same string
  (frame_fetch_context.cc:420, worker_fetch_context.cc:229).
* Dedicated worker: dedicated_worker.cc:551-552 (parent's UserAgent()/GetUserAgentMetadata()); nested workers and
  worklets: threaded_worklet_messaging_proxy.cc:138. Shared worker: shared_worker_host.cc:487-488. Service worker:
  service_worker_version.cc:2865-2866. All three browser-computed ones go through the patched functions.
* Sec-CH-UA*: content/browser/client_hints/client_hints.cc:713 -> components/client_hints/browser/client_hints.cc:149 ->
  embedder_support::GetUserAgentMetadata() (patched). DevTools device emulation
  (emulation_handler.cc:955, devtools_instrumentation) and WebContents::SetUserAgentOverride (Android only) intentionally
  override: a user action, not a bypass.
* Bypass candidates checked: `--user-agent` (GetUserAgentFromCommandLine) is evaluated AFTER the profile check in
  GetUserAgent() and inside GetChromiumUserAgentMetadata(), so it cannot override; kReduceUserAgentMinorVersion only
  selects the product token inside GetProductAndVersion(); there is no UA enterprise policy path in these functions.
  UNVERIFIED: callers of GetUserAgentFromCommandLine()/GetUserAgent() in chrome/browser and components/ outside the dirs
  listed in section 4 (that part of the tree is not checked out); every such caller is browser-side and would see the same
  value, so it cannot make web-visible values disagree.
* Signature/ABI: header components/embedder_support/user_agent_utils.h:39 `GetUserAgentMetadata(bool = false)`; the new
  definition `GetUserAgentMetadata(bool only_low_entropy_ch)` matches; GetChromiumUserAgentMetadata is file-static and
  defined in namespace embedder_support after the anonymous namespace has closed; GetFormFactorsClientHint is declared in
  the header (:43) before its definition, so the call inside the wrapper is legal. Same symbol, same arity: all callers
  (client_hints.cc, chrome_content_browser_client.cc, unit tests) are unaffected.
* UserAgentMetadata fields, UserAgentBrandVersion(const std::string&, const std::string&) ctor:
  third_party/blink/public/common/user_agent/user_agent_metadata.h:28-31, 44-72 (also proven by the executed wrapper test).
* Consistency: brand_full_version_list vs full_version vs brand_version_list are copied verbatim; their agreement is the
  Rust generator's job (ENGINE.md section 1). form_factors is recomputed only when `mobile` is defined, exactly as Chromium
  derives it (GetFormFactorsClientHint), and only in the high-entropy path.
* Not a bypass but worth knowing: this is a non-branded build, so Chromium's own brand list is {GREASE, Chromium}; the
  profile brand list adds "Google Chrome". Sites that key EME/Widevine or feature flags on that brand will assume a Google
  Chrome with a CDM; the build has none unless copied (docs/BUILD.md).

## 6. Accept-Language and navigator.languages (the question asked)

* Accept-Language header path: NetworkContextParams::accept_language ->
  net::StaticHttpUserAgentSettings (services/network/network_context.cc:3441). It is set by
  ProfileNetworkContextService::ConfigureNetworkContextParamsInternal (profile_network_context_service.cc:1352, pristine tag
  from googlesource) as `ComputeAcceptLanguageFromPref(pref)` = GenerateAcceptLanguageHeader(ExpandLanguageList(pref)),
  and re-sent by UpdateAcceptLanguage() (:694-701). ChromeContentBrowserClient::ConfigureNetworkContextParams is the
  caller that wraps it, so the 03 hook there is on the right path. Nothing in content/ or blink sets Accept-Language
  except DevTools (navigation_request.cc:6477/6821).
* navigator.languages does NOT come from GetAcceptLangs() or from network params. It comes from
  RendererPreferences.accept_languages, filled in chrome/browser/renderer_preferences_util.cc:208 from the pref
  intl.accept_languages, delivered to Blink Settings (Navigator::GetAcceptLanguages, core/frame/navigator.cc:90-94) and,
  for workers, to the worker fetch contexts (dedicated_or_shared_worker_global_scope_context_impl.cc:480-482,
  web_service_worker_fetch_context_impl.cc:241-242). NavigatorLanguage::EnsureUpdatedLanguage
  (core/frame/navigator_language.cc:~79) is the shared funnel for Navigator and WorkerNavigator, and the 04 hook sits in it,
  so navigator.languages / navigator.language are covered in window, iframe, dedicated, shared and service worker.
  Other readers of RendererPreferences.accept_languages that stay REAL: PrefetchURLLoaderServiceContext
  (prefetch_url_loader_service_context.cc:377, SXG variant matching, no header) and the two worker fetch contexts above
  (only feed navigator). UNVERIFIED: any other consumer of Settings::GetAcceptLanguages in blink core/modules directories that
  are not checked out here (searched: core/frame, core/loader, core/workers, core/execution_context, core/exported,
  platform/loader, platform/exported, modules/service_worker, modules/ua).
* Defects found and fixed in this area (behaviour): (a) no ExpandLanguageList: a profile list ["en-US"] sent
  `Accept-Language: en-US` while a real Chromium with pref "en-US" sends `en-US,en;q=0.9`; for the normal expanded lists
  (["de-DE","de","en-US","en"]) the result is identical (ExpandLanguageList is idempotent on them,
  net/http/http_util.cc:857-889, AddLanguageCode ignores duplicates); (b) UpdateAcceptLanguage() replaced the header with
  the real pref on any pref change; (c) the isolated prefetch NetworkContext used the real pref. All fixed in 03.
* Left alone: GetAcceptLangs() returns the plain joined list (the real function returns the raw pref string, also
  unexpanded); incognito reduction (GetIncognitoLanguageList) and language::kReduceAcceptLanguageCount (default max 10,
  components/language/core/common/language_experiments.cc:23-31) are not applied to the profile list: keep generated
  language lists <= 10 entries (the parser accepts 16).

## 7. Risks that remain (most dangerous first)

1. First real compile of everything (UNVERIFIED: no Chromium build). Highest residual risk in my group: the new 03 hunks
   in profile_network_context_service.cc and chrome_prefetch_service_delegate.cc (included headers: string_util.h is
   present in the first, added in the second; JoinString(span<const std::string>, string_view) verified at
   base/strings/string_util.h:598, ExpandLanguageList/GenerateAcceptLanguageHeader at net/http/http_util.h:240,256).
2. Windows command-line length: ENGINE/bb_profile.h allow 24000 chars; CreateProcess limit is 32767 and a renderer
   command line already carries several KB (feature lists, handles). A profile near the cap can make renderer or GPU
   launch fail. Keep real values below ~16000 (typical: 1-3 KB). bb_profile.h is binding; see open questions.
3. Per-process singleton + command line: GetProfile() latches on the first call after CommandLine init; a call before
   `--bb-profile` is appended by any in-process code would latch "no profile". The switch is in argv from process start, so
   this cannot happen for the browser or for renderers/GPU launched with the forwarded switch.
4. Second browser launch with the same --user-data-dir but a different --bb-profile is handed to the running instance
   (ProcessSingleton), so the new switch is ignored. Manager must enforce one engine process per profile directory.
5. `Intl` default locale, `Date`/time-zone and CSS `:lang` stay outside this group (see patch-review.md risks 1-2).

## 8. Open questions for other owners

1. 04-navigator owner: the hook placement in NavigatorLanguage::EnsureUpdatedLanguage is sufficient for navigator.languages
   (evidence in section 6). Optional hardening (not needed for correctness): also set prefs->accept_languages from the
   profile in chrome/browser/renderer_preferences_util.cc:208 so every RendererPreferences consumer sees one list.
2. bb_profile.h owner: kMaxSwitchLength = 24000 is too close to the Windows 32767 limit once the browser appends its own
   switches to a child command line; suggest 16000. The comment on device_memory_gb (0.25..8) is still stale (2..32).
   No functional change required for this review.
3. Manager: pass `--lang=<primary profile language>` and write the same list to intl.accept_languages as belt and braces
   (the engine no longer depends on it for the header, but Translate/spellcheck and other pref readers do).
4. 20/21 owners: the profile struct has `std::vector` members; if any renderer/ class stores a Profile or a copy of its
   vectors it will trigger the [blink-style] discouraged-type warning (diagnostic is a warning when
   treat_warnings_as_errors=false, plugin source BlinkDataMemberTypeChecker.cpp). Holding `const Profile*` is fine.

## 9. Independent verification (verifier "wt-v-core-ua", same tag 159.0.8154.59)

Everything in sections 1-8 was re-derived from the tree (own sparse worktree, files/ copied over, patches 01-03 applied) and
from fetched DEPS source. Nothing from the first report was taken on trust. Wording as above: "symbol verified" = read at
<file:line>; "clang parse" = executed, see 9.1; UNVERIFIED = not proven.

### 9.1 What was executed (new evidence)
* REAL clang frontend (LLVM 22.1.3, `clang-tidy` from the VS install, parse only) over the REAL Chromium 159 base/, net/http/,
  url/ and blink public/common headers of the tag, flags `-std=c++23 -Wall -Wextra -Wshadow -Wimplicit-int-conversion
  -Wunsafe-buffer-usage` (blink/common also uses `-Wimplicit-int-conversion`):
  - files/third_party/blink/common/bb/bb_profile.cc: 0 errors, 0 warnings. This covers base::DictValue/ListValue accessors,
    range-for over DictValue with `const auto [name, value]`, GetIfDouble, NoDestructor<unique_ptr<const Profile>>, the
    `HasSwitch(const char[])` overload with `kProfileSwitch`, Base64UrlDecode(string_view, IGNORE_PADDING, std::string*),
    JSONReader::ReadDict(json, JSON_PARSE_RFC, 8), implicit unique_ptr<Profile> -> unique_ptr<const Profile> on return.
  - the verbatim text of the patched `GetUserAgent()`, the renamed static `GetChromiumUserAgentMetadata`, and the new
    `GetUserAgentMetadata` wrapper, against the real components/embedder_support/user_agent_utils.h and the real
    user_agent_metadata.h / bb_profile.h (helper functions stubbed): 0 errors, 0 warnings.
  - the three Accept-Language hunks (GetAcceptLangs, ConfigureNetworkContextParams / GetAcceptLanguageHeader,
    ComputeAcceptLanguage with the file-local ComputeAcceptLanguageFromPref) against the real net/http/http_util.h and
    base/strings/string_util.h, plus the `static const char* const kSwitchNames[] = { blink::bb::kProfileSwitch, ... }` shape
    of patch 02: 0 errors, 0 warnings.
  - negative controls (a misspelled FindDouble / GetIfDouble, a syntax error) are reported, so the harness really checks.
  Limits (UNVERIFIED part): the standard library was the MSVC STL, not Chromium's libc++; generated headers (buildflags,
  features_generated.h, partition_alloc raw_ptr) were stubbed; the full chrome_content_browser_client.cc,
  profile_network_context_service.cc, chrome_prefetch_service_delegate.cc and user_agent_utils.cc were NOT parsed as whole
  translation units (absl, perfetto and partition_alloc are DEPS repos that are not in the clone).
* Whole series, in series order, on a pristine temp index of the tag (`git apply --cached --check` then `--apply`): 13/13 ok,
  42 files. The 01+02+03 result equals the edited worktree byte for byte (cmp, 9 files). All patches and files are LF
  (counted with python: 0 CR).
* Hash32 pinned values reproduced independently in python: e4311260, 29580881, 8fa2f499, ea3bdbbb.
* files/ contains 10 new paths, none exists in the tag (git cat-file -e), so the copy cannot overwrite a tracked file.

### 9.2 Verdict on every claim of the first report
| id | verdict | evidence (re-derived) |
|---|---|---|
| CU-1 Expand missing | confirmed, fix correct | profile_network_context_service.cc:211-215 ComputeAcceptLanguageFromPref = Generate(Expand(pref)); net/http/http_util.h:240 (static, public, string_view) and :256-257; http_util.cc:857-889 idempotent on an already expanded list. Fix parses with real headers (9.1). |
| CU-2 UpdateAcceptLanguage bypass | confirmed, fix correct | profile_network_context_service.cc:697-703 UpdateAcceptLanguage -> SetAcceptLanguage(ComputeAcceptLanguage()); :1365 initial value is ComputeAcceptLanguage(); services/network/network_context.cc:2401-2405. string_util.h is included (:28). |
| CU-3 prefetch isolated context | confirmed, fix correct | content/browser/preloading/prefetch/prefetch_service.cc:1686 (UA via embedder_support::GetUserAgent) and :1715 (accept_language = delegate_->GetAcceptLanguageHeader()); delegate .cc read the pref; SetAcceptLanguageHeader is a no-op (chrome_prefetch_service_delegate.cc:126). It is the only NetworkContextParams creator in chrome/browser/prefetch, chrome/browser/preloading, content/browser/preloading. |
| CU-4 GN dep | confirmed (hygiene), fix correct | prefetch_service/BUILD.gn: `impl` compiles chrome_prefetch_service_delegate.cc and had no blink dep; `:headers` visibility lists //chrome/* (public/common/BUILD.gn:106-117). `gn gen` (build.ps1:135, no --check) would not fail either way. |
| CU-5 kMaxSwitchLength | confirmed, low | 24000 + ~1-3 KB of own switches stays under the 32767 CreateProcess limit; it only bites if something else adds > ~8 KB to a child command line. Binding header, not changed. |
| CU-6 16 languages vs 10 | confirmed, nit | language_experiments.cc:23-31 (kMaxAcceptLanguage = 10), language_prefs.cc:197-211. Also: incognito reduction (GetIncognitoLanguageList) is not applied to the profile list, so an OTR window shows the full list; irrelevant for persistent profiles. |

### 9.3 Additional findings of the verifier
1. nit (fixed): `#include "net/http/http_util.h"` was added to chrome_content_browser_client.cc OUTSIDE BB-BEGIN/BB-END
   (ENGINE.md section 3 rule 6). It is now inside `// BB-BEGIN accept-language` ... `// BB-END`. Patch 03 regenerated from
   the worktree with git diff (only offsets and the two marker lines differ from the previous file); 03 now has 13/13 marker
   pairs. No code change.
2. Dormant bypass, not a defect today: components/reduce_accept_language/browser/reduce_accept_language_service.cc:47 reads
   the REAL pref intl.accept_languages (GetUserAcceptLanguages) and would pick the per-origin Accept-Language from it, but
   network::features::kReduceAcceptLanguage and kReduceAcceptLanguageHTTP are FEATURE_DISABLED_BY_DEFAULT at this tag
   (services/network/public/cpp/features.cc:193, 203) and the build has no variations seed. If a flag ever enables them, the
   manager-written intl.accept_languages pref (open question 3 of section 8) is what keeps them consistent.
3. Process coverage of 02 re-checked: the renderer list is PropagateBrowserCommandLineToRenderer (render_process_host_impl.cc
   patched :3928-3940, applied :4130), reached only through AppendRendererCommandLine (:3837, called from Init :2141); the GPU
   list is applied at gpu_process_host.cc:1390 (patched numbering). Chrome additionally forwards `--user-agent` and
   `--user-data-dir` to EVERY child type through kCommonSwitchNames (chrome_content_browser_client.cc:3152-3155, patched numbering); our switch is
   deliberately not in that list. A non-renderer child that called embedder_support::GetUserAgent() would therefore see the
   real UA. No such caller was found in the directories searched (section 4); UNVERIFIED for the rest of chrome/browser and
   components/. Browser-side callers are all consistent.
4. UA call chain re-derived: ChromeContentBrowserClient::GetUserAgent()/GetUserAgentMetadata() are one-liners into
   embedder_support (chrome_content_browser_client.cc:8145-8152, patched numbering); content_browser_client.h:2604-2607 has only these two
   virtuals (no GetUserAgentBasedOnPolicy, no GetReducedUserAgent at this tag); the only internal callers of
   GetUserAgentInternal()/GetUserAgentFromCommandLine() are GetUserAgent() and the metadata function
   (user_agent_utils.cc, patched); navigation_request.cc:378-392 ComputeUserAgentValue falls back to
   browser()->GetUserAgent(); NavigatorBase::userAgent() is a plain ExecutionContext::UserAgent() (navigator_base.cc:64-67).
   No policy or command-line path sits between these and the hook.
5. Early-start safety of GetProfile(): base::Base64UrlDecode (base64url.cc) -> Base64Decode (base64.cc:114) does not read
   base::FeatureList (the only FeatureList::IsEnabled in base64.cc is the ENCODE path at :86), and the JSON reader is the Rust
   wrapper without features or metrics, so the first call before FeatureList initialisation is safe.
6. navigator.languages (question of the brief): confirmed it does NOT come from GetAcceptLangs()/network params. Source:
   RendererPreferences.accept_languages <- chrome/browser/renderer_preferences_util.cc:208 (real pref, reduced by
   GetLanguagesWithMaxCount / incognito) -> Settings -> Navigator::GetAcceptLanguages (core/frame/navigator.cc:90-94) and
   WorkerNavigator::GetAcceptLanguages (core/workers/worker_navigator.cc:43-53). NavigatorLanguage::EnsureUpdatedLanguage
   (core/frame/navigator_language.cc:63-80) is the only funnel into `languages_`; patch 04 overlays the profile list there,
   after the DevTools-override early return, so window and every worker type are covered. The set is complete for JS.
   Stale text: docs/patch-core.md (Accept-Language bullets and "Residual Accept-Language sources") predates CU-1..CU-3.

### 9.4 Still UNVERIFIED after this pass
* A real Chromium build (libc++, full TU parse of the four big .cc files, link, gn check).
* Run-time behaviour of the Accept-Language hunks and of GetProfile() in a live browser.
* Callers of GetUserAgent*() in chrome/browser and components/ outside the searched directories (all browser-side).
