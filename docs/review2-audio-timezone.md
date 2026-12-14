# review2-audio-timezone: adversarial compile-and-runtime review of 22-audio, 31-timezone, bb_audio_noise.{h,cc}

Reviewer group "audio-timezone". Tag 159.0.8154.59. Nobody compiled Chromium. Every statement is one of: "symbol verified at
<file:line>", "signature verified", "executed" (stand-alone harness, section 7) or UNVERIFIED because <reason>. The words "it
compiles" are not used for the Chromium integration.

Result in one line: no compile / link / gn / dep-rule / plugin defect found by reading; THREE behaviour/perf defects fixed
(ScriptProcessor hook ran inside the lock the audio thread try-locks; per-element gain recomputation; `document.lastModified`
leaked the OS zone), one doc nit, and four limits that cannot be fixed inside ENGINE.md rule 5 / the owned files are listed
in sections 5 and 6. Patches 22 and 31 were regenerated; the whole series (13 patches, series order) re-proved to apply
(section 8).

## 1. Evidence base

* Chromium tree: own sparse worktree wt-r-audio-timezone of the tag (removed at the end), 22-audio + 31-timezone applied, files/
  copied. Tag line numbers below are for the UNPATCHED tag files unless "patched" is written.
* Single files via `git show HEAD:<path>`: base/time/time.h, wtf_string.h, core/DEPS, core/BUILD.gn, v8_initializer.cc, DEPS.
* V8 (DEPS line 329 `v8_revision` = f2f87d7723b08e31fde6cca9148937ce907309cf), fetched as text from
  https://chromium.googlesource.com/v8/v8/+/f2f87d7723b08e31fde6cca9148937ce907309cf/<path>?format=TEXT:
  src/objects/intl-objects.cc, src/date/date.cc, src/flags/flag-definitions.h, src/objects/js-temporal-objects.cc.
* ICU (DEPS line 2444 `src/third_party/icu` = d3c612f4414600bd06a68db89944df130b5bc248), fetched from
  https://chromium.googlesource.com/chromium/deps/icu/+/d3c612f4414600bd06a68db89944df130b5bc248/source/i18n/<file>?format=TEXT:
  unicode/timezone.h, timezone.cpp, olsontz.cpp.

## 2. Audio: what was verified (declaration read)

Thread / audible path
* All hooks sit on main-thread-only functions: `RealtimeAnalyser::Get{Float,Byte}{Frequency,TimeDomain}Data` each start with
  `DCHECK(IsMainThread())` (realtime_analyser.cc:114,138,179,205); `ScriptProcessorNode::DispatchEvent` starts with
  `CHECK(IsMainThread())` (script_processor_node.cc:271); `OfflineAudioContext::OnChunkRendered` `DCHECK(IsMainThread())`
  (offline_audio_context.cc:563); `DynamicsCompressorNode::reduction()` is an IDL attribute getter. `WriteInput` (the audio-thread
  writer, realtime_analyser.cc:233) and every `Process()` are untouched. No hook runs on the audio render thread, none allocates,
  none takes a lock (bb_audio_noise.cc: no allocation, no lock; the only state is one function-local double).
* The analyser hooks write ONLY into the script-supplied destination array (`destination_array->AsSpan()`), never into
  `magnitude_buffer_` / `input_buffer_`, so the smoothing recursion in `DoFFTAnalysis` (realtime_analyser.cc:318-323) cannot compound.
* ScriptProcessor: `external_input_buffer_` is a separate AudioBuffer created with `AudioBuffer::Create` (script_processor_node.cc:
  122-123); the audio thread reads `shared_input_buffers_` of the handler, not it. Each event overwrites it completely from the
  backing buffer (loop at script_processor_node.cc:307-311) so one perturbation per event never compounds.
* OfflineAudioContext: the render target is created in `startOfflineRendering` (offline_audio_context.cc:350) and stays in
  `pending_render_targets_` (369); it is exposed to script only through `resolver->Resolve(rendered_buffer.Get())` and
  `FireCompletionEvent` (644) inside `OnChunkRendered` (562-602). `OnChunkRendered` is reached only from
  `OfflineAudioDestinationHandler::NotifyComplete` (offline_audio_destination_handler.cc:303-319), which is posted by
  `FinishOfflineRendering` (267-282) after the last write, and `NotifyComplete` has already done `shared_render_target_.reset()` (306):
  the render thread no longer touches the memory (PostCrossThreadTask = happens-before). The target is popped right after Resolve
  (592-593), every target passes `OnChunkRendered` once, so the perturbation is applied exactly once per sample. The early
  `return`s of `OnChunkRendered` (context cleared/closed) come before the hook and before any script access. `suspend()` does not
  expose partial data (`NotifySuspend` only resolves the suspend promise).
* Unrendered tail frames are zeroed before NotifyComplete (`SharedAudioBuffer::Zero`, audio_buffer.cc:338; call at
  offline_audio_destination_handler.cc:270-275), so the hook never scales uninitialised memory.
* IDL: AnalyserNode, AudioBuffer, OfflineAudioContext, DynamicsCompressorNode, ScriptProcessorNode are `Exposed=Window` only
  (analyser_node.idl:28, audio_buffer.idl:31, offline_audio_context.idl:28, dynamics_compressor_node.idl:28, script_processor_node.idl:29):
  no worker copy exists; `AudioWorkletGlobalScope` is `Exposed=AudioWorklet` (audio_worklet_global_scope.idl:8) and has no AudioBuffer.
  Same answer in every frame/process: the factor depends only on (seed, kSaltAudio, 1).
* `getFloatFrequencyData(Float32Array)` / `getByteFrequencyData(Uint8Array)` take non-`[AllowShared]` arrays (analyser_node.idl:43-44),
  so `AsSpan()` (non-shared) is the right accessor.

Signatures and symbols
* `DOMTypedArray<T>::AsSpan() const -> base::span<ValueType>` (core/typed_arrays/dom_typed_array.h:96).
* `NotShared<T>`: `explicit operator bool`, `operator->` (core/typed_arrays/array_buffer_view_helpers.h:64-65); the exact
  `if (NotShared<DOMFloat32Array> x = getChannelData(i)) { ... x->AsSpan() ... }` shape is in `AudioBuffer::Zero()` (audio_buffer.cc:315-320).
* `AudioBuffer::numberOfChannels() const -> unsigned`, `getChannelData(unsigned) -> NotShared<DOMFloat32Array>` (audio_buffer.h:91-94);
  `AudioBuffer::Create(0, ...)` returns nullptr (audio_buffer.cc:58-65), hence `external_input_buffer_` is null for a node with 0 input
  channels and `PerturbRenderedBuffer(nullptr)` must (and does) tolerate it.
* `AudioFloatArray::operator[](size_t) -> float&` (platform/audio/audio_array.h:133) so `PerturbValue(input_buffer_[...])` selects the
  `float` overload; `audio_utilities::LinearToDecibels(float) -> float` (audio_utilities.h:51; `20*log10f`, -inf for 0, audio_utilities.cc:50-54)
  so the `static_cast<double>` selects the `double` overload; `DynamicsCompressorHandler::ReductionValue() const -> float`
  (dynamics_compressor_handler.h:40).
* `base::span<float>::first(size_t)`: `len` is `const size_t` in both float analyser loops (realtime_analyser.cc:125,183).
* `HeapVector<Member<AudioBuffer>> input_buffers_`, `Member<AudioBuffer> external_input_buffer_` (script_processor_node.h:101,103);
  `input_buffers_.at(double_buffer_index).Get()` is the form already used at script_processor_node.cc:286-287.
* `bb::GetProfile()`, `bb::UnitNoise(uint32_t,uint32_t,uint64_t)`, `bb::kSaltAudio` (uint32_t), `Profile::seed` (uint32_t),
  `Profile::audio.level` (int): files/.../bb_profile.h (binding header), BLINK_COMMON_EXPORT on both functions.
* DEPS / GN: webaudio/DEPS inherits modules/DEPS, which has `+third_party/blink/public/common`, `+third_party/blink/renderer/core`,
  `+base/containers/span.h`; webaudio/DEPS re-allows `+third_party/blink/renderer/modules/webaudio`. webaudio already includes
  `third_party/blink/public/common/features.h` (audio_context.cc:23, audio_worklet_handler.cc:9), i.e. the same
  `//third_party/blink/public/common:headers` target that 01-core-profile extends with `bb/bb_profile.h` (public/common/BUILD.gn:122-125 in
  the patch). `blink_modules_sources("webaudio")` deps: `//third_party/blink/renderer/core` (modules.gni:33-37). The two new files are
  listed in `sources` (22-audio.patch BUILD.gn hunk, alphabetical position after base_audio_context.h). No export macro is needed:
  every caller is inside the same target (`bb_audio::*` is used only by files of modules/webaudio).
* Style plugin / unsafe buffers: bb_audio_noise.cc contains only free functions, spans and range-for, no raw pointers fields, no
  pointer arithmetic, no designated initialisers, no CTAD span construction.

Numerics (executed, section 7)
* Gain factor g = 1 +- shift, shift in [6e-8, 1e-7] (never 0 -> the value 0.0 is a safe "off" sentinel).
* Exact zeros, +-inf, NaN are returned unchanged (`ScaleFloat/ScaleDouble`); a result that would overflow to inf returns the input.
  Denormal inputs are unchanged (the shift is far below half a denormal spacing) and are processed in double, so there is no
  denormal slow path.
* Every NORMAL float32 changes: 3 012 188 (value, gain) pairs incl. all exponents x edge mantissas: 0 unchanged. Largest relative
  change after rounding to float32 = 1.3333e-7 (see 5.4).

## 3. Audio: defects found and fixed

### A1 behaviour (real-time audio): ScriptProcessor hook ran inside the audio thread's try-lock
`ScriptProcessorNode::DispatchEvent` copies the input under `base::AutoLock locker(handler.GetBufferLock())`
(script_processor_node.cc:280). `ScriptProcessorHandler::Process` (audio render thread) only does
`base::AutoTryLock try_locker(buffer_lock_)` and, when the lock is held, `Output(0).Bus()->Zero(); return;`
(script_processor_handler.cc:125-133): one render quantum of SILENCE in the audible output. The original hook put
`PerturbSamples` (O(buffer_size x channels), up to 16384 x 32 samples) inside that critical section, which lengthens the
window in which a quantum is dropped. That contradicts "never touches the audible output path".
Fix (22-audio.patch, script_processor_node.cc): the hook now sits AFTER the closing brace of the lock scope, before
`external_output_buffer_->Zero()`; it calls `bb_audio::PerturbRenderedBuffer(external_input_buffer_.Get())` only when the node has
a backing input buffer (`input_buffers_.at(double_buffer_index).Get()`), so a stale external buffer is never scaled twice.
`external_input_buffer_` is touched only on the main thread, the audio thread never reads it.

### A2 perf: gain recomputed for every element of the byte analyser loops
`bb_audio::PerturbValue` called `ActiveGain()` (GetProfile + 4x Fmix32 + a division) per element: up to 16384 iterations per
`getByteFrequencyData`, 32768 per `getByteTimeDomainData`. Fix (bb_audio_noise.cc): `ComputeGain(const Profile&)` is evaluated once
into a function-local `static const double` (thread-safe magic static) as soon as `GetProfile()` is non-null; while it is null
nothing is latched (unit tests / very early start-up). Per call now: one CommandLine pointer check + two guard loads.

### A3 doc: header comment updated
`PerturbRenderedBuffer` is now also used for the ScriptProcessor input copy; the header states the preconditions (main thread,
no other thread on the memory, no lock held that the audio thread try-locks).

## 4. Timezone: what was verified

Timing (the main open risk of patch-review.md section 3, behaviour 1) - now VERIFIED by reading, not assumed
* Order in the renderer: `blink::Initialize` -> `Platform::InitializeMainThread` (platform.cc:149-155, creates no isolate) ->
  `InitializeCommon` -> `GetBlinkInitializer().Initialize()` (blink_initializer.cc:150) = `CoreInitializer::Initialize` ->
  `TimeZoneController::Init()` (core_initializer.cc:173) -> `instance()` constructs `TimeZoneController` -> pin; and only AFTER that
  `V8Initializer::InitializeMainThread()` creates the first isolate (blink_initializer.cc:195). So the ICU default is pinned before any
  isolate exists. (`blink_initializer.cc:142-144` also says CoreInitializer::Initialize runs in `GetBlinkInitializer().Initialize()`.)
* V8 does not cache the zone at isolate creation: `DateCache::DateCache()` -> `Intl::CreateTimeZoneCache()` -> `new ICUTimezoneCache()`
  whose constructor only calls `Clear(kSkip)` (intl-objects.cc:2758) and the zone is created lazily in `GetTimeZone()`
  (`if (timezone_ == nullptr) timezone_ = icu::TimeZone::createDefault();`, intl-objects.cc:2797-2802); `Clear` re-detects the host
  zone (`adoptDefault(detectHostTimeZone())`) ONLY for `kRedetect` (2833-2840); Blink only uses the default `kSkip`
  (`NotifyTimezoneChangeToV8`, timezone_controller.cc:44-47; `LocaleController`, core/inspector/locale_controller.cc:24). No V8 flag
  is set by Blink for the zone (`v8_initializer.cc` has no `icu_timezone_data`); `icu_timezone_data` defaults to true
  (flag-definitions.h:410), so Date/Intl use ICU, not the Win32 timezone cache.
* Workers: dedicated, shared and service workers and worklets run in renderer processes, each creates its own isolate (own lazy
  DateCache) after the process-wide pin, and read the same process-global ICU default: pin reaches them. The funnel returns early
  when the zone is already the default, so no `CallOnAllWorkerThreads` is needed.
* Temporal (present at this V8 revision, compiled unconditionally, no `harmony_temporal` flag in flag-definitions.h):
  `Temporal.Now.timeZoneId()` -> `SystemTimeZoneIdentifier()` -> `Intl::DefaultTimeZone()` (js-temporal-objects.cc:2162-2171, 7021-7023;
  intl-objects.cc:3165-3180) = `icu::TimeZone::createDefault()` per call: follows the pin.
* `Date.prototype.toString/toLocale*String/getTimezoneOffset`, `Intl.DateTimeFormat`: ICU default zone via `ICUTimezoneCache`
  and `JSDateTimeFormat` (created on use). Acceptance tests of patch-system.md section 31 stay valid.

ICU call shapes (headers/sources of the pinned ICU revision)
* `static UnicodeString& TimeZone::getCanonicalID(const UnicodeString& id, UnicodeString& canonicalID, UBool& isSystemID,
  UErrorCode& status)` (timezone.h:444-445) - the 4-argument overload, same shape as `CanonicalEquals` (timezone_controller.cc:135-140).
  Semantics (timezone.cpp:1540-1564): known IANA id -> status OK, `isSystemID = true`; "Etc/Unknown" -> not system; unknown id ->
  falls to `getCustomID`, which sets `U_ILLEGAL_ARGUMENT_ERROR` for garbage and succeeds with `isSystemID = false` for custom
  "GMT+5" style ids. `U_FAILURE(status) || !is_system_id` therefore rejects exactly the intended cases.
* `createTimeZone(const UnicodeString&)` never returns nullptr, falls back to the unknown zone (timezone.cpp:430-453); the created
  `OlsonTimeZone` keeps the id that was passed (`createSystemTimeZone` -> `new OlsonTimeZone(top, res, id, ec)`, timezone.cpp:391-404;
  olsontz.cpp:120-124 `BasicTimeZone(tzid)`), so `GetCurrentTimezoneId() == bb_timezone_id` is true after the pin (otherwise the funnel
  would only lose the "no spurious timezonechange" shortcut, not correctness).
* `adoptDefault` swaps `DEFAULT_ZONE` under `gDefaultZoneMutex` and `createDefault()` clones under the same mutex
  (timezone.cpp:572-579, 602-614): thread-safe against readers on other threads.
* `UnicodeString(const char*, int32_t, US_INV)`; the temporary `std::string` returned by `String::Ascii()` (wtf_string.h:384 returns
  `std::string`) lives until the end of the full expression, i.e. across the UnicodeString constructor / the call.
* `String::FromUtf8(std::string_view)` (wtf_string.h:97, `[[nodiscard]]`); a `std::string` argument cannot select the
  `base::span<const uint8_t>` overload (char vs uint8_t element type), so there is no ambiguity. `String::empty()` (227), `IsNull()` (230).
* `bb::Profile::timezone` is `std::optional<std::string>`; the parser only accepts `[A-Za-z0-9/_+-]{1,64}` (bb_profile.cc:127-140),
  so `Ascii()` never degrades characters.
* DEPS: core/DEPS:106 `+third_party/blink/public/common`; core/DEPS specific rule for timezone_controller.cc adds `+base/command_line.h`
  (it does not remove anything); `core/timezone/DEPS` allows `+third_party/icu/source/i18n/unicode/timezone.h`; core links
  `//third_party/blink/public/common` (core/BUILD.gn:435,504,521). timezone_controller.cc already includes public/common/features.h.

Funnel behaviour
* `SetIcuTimeZoneAndNotifyV8` is reached from `OnTimeZoneChange` (host monitor), `SetTimeZoneOverride`, `ClearTimeZoneOverride`,
  `ChangeTimeZoneOverride`. With a valid profile zone: already default -> `return true` (no V8 notification, no worker task, no
  `timezonechange` event); otherwise the profile zone is adopted instead of the requested one. DevTools override to the same zone:
  `SetTimeZoneOverride` -> funnel no-op -> override recorded, later `OnTimeZoneChange` is ignored while the override exists
  (timezone_controller.cc:260). `CHECK(timezone)` is unchanged and cannot fire (createTimeZone never returns nullptr).

## 5. Timezone: defect found and fixed

### T1 behaviour (visible host-zone leak): `document.lastModified`
`Document::lastModified()` (core/dom/document.cc:7228-7234) formats `time.LocalExplode(&exploded)`. `base::Time::LocalExplode` reads
the OS zone (Windows: SystemTimeToTzSpecificLocalTime; POSIX: localtime_r), not ICU. Without a Last-Modified header `time` is
`base::Time::Now()`, so `document.lastModified` is the CURRENT time in the HOST zone: a page compares it with `new Date()` and sees
the host offset behind the profile zone. patch-system.md listed it as a residual leak "not my file"; 31-timezone.patch is mine, and no
other patch touches document.cc (checked on the `diff --git` headers of all 13 patches).
Fix (31-timezone.patch, new hunks in core/dom/document.cc, inside BB-BEGIN/BB-END): after the original `time.LocalExplode(&exploded)` line
(kept byte-identical for a minimal diff) `if (const bb::Profile* bb_profile = bb::GetProfile(); bb_profile && bb_profile->timezone)`
re-explodes from the ICU default zone: `(base::Time::UnixEpoch() + ConvertToLocalTime(time)).UTCExplode(&exploded);`.
Symbols verified: `ConvertToLocalTime(base::Time) -> base::TimeDelta` is `WTF_EXPORT` in namespace blink, platform/wtf/date_math.h:70
(definition date_math.cc:251-258 uses `icu::TimeZone::createDefault()` + `getOffset(ms, false, ...)`; already used by
core/html/forms/{base_temporal_input_type,time_input_type,month_input_type,date_time_field_elements}.cc); `base::Time::UnixEpoch()`
static constexpr (base/time/time.h:626), `TimeBase::operator+(TimeDelta)` (488), `Time::UTCExplode(Exploded*) const` public (810).
Two includes added (BB blocks): `third_party/blink/public/common/bb/bb_profile.h`, `third_party/blink/renderer/platform/wtf/date_math.h`
(core files already include both directories; core/dom has no DEPS of its own). Inert without a profile or without a `timezone` key.
Other users of the OS zone in the renderer tree: a repository-wide search of third_party/blink/renderer/{core,modules,platform} for
`LocalExplode|LocalMidnight|LocalFromExploded|localtime_|tm_gmtoff|icu::TimeZone|icu::Calendar|DateFormat::create|SimpleDateFormat|
udat_|ucal_` found only: document.cc:7231 (fixed), modules/ml/webnn/.../ml_graph_dump.cc:1038 (debug dump file name, not web visible),
platform/wtf/date_math.cc:253 (ICU default, already correct) and timezone_controller.cc. This closes the "UNVERIFIED (not enumerated)"
item of patch-system.md for blink/renderer. Code outside blink/renderer (content/, components/, net/) was NOT enumerated
(blobless clone): UNVERIFIED.

## 6. Limits that were NOT changed (reported, owner decision)

1. Byte analyser outputs are practically unperturbed. The factor is applied to the dB value / time sample BEFORE the 8-bit
   quantisation, so a relative 1e-7 change flips a byte only when the unperturbed value lies within ~1e-5 of a rounding boundary
   (about 3e-5 per element for getByteTimeDomainData, ~1e-4 for getByteFrequencyData). `getByteFrequencyData` /
   `getByteTimeDomainData` therefore return the host's real quantised values almost always. Larger noise would violate ENGINE.md
   rule 5 (audio <= 1e-7) and the float arrays are the high-entropy surface (covered). Not fixable inside rule 5.
2. Bypasses of the read-back model (not hooked, Exposed surfaces outside the owned files): `AudioWorkletProcessor.process()` inputs
   (worklet thread, both AudioContext and OfflineAudioContext), `MediaStreamAudioDestinationNode` + `MediaStreamTrackProcessor` /
   `AudioData.copyTo` (realtime only), `BiquadFilterNode/IIRFilterNode.getFrequencyResponse`, `decodeAudioData` output.
   A script that knows the OnChunkRendered hook exists can render the same graph and read the unperturbed samples through an
   AudioWorklet. Hooking the worklet inputs would run on the audio thread (cost + risk), so it was not added. Reachability of the
   MediaStreamTrackProcessor path for audio tracks at this tag: UNVERIFIED.
3. Rule 5 wording: "audio |delta| <= 1e-7 relative" holds for the real-valued factor; after rounding to float32 the largest relative
   change is 1.333e-7 (one ULP at the unlucky mantissas). Strictly <= 1e-7 and "every sample changes" cannot both hold for float32.
   The header documents "one ULP, two at most". Not changed.
4. Timezone leftovers: (a) `SetTimeZoneOverride` with an INVALID id while a profile zone is active returns kSuccess (the funnel adopts
   the profile zone instead of validating the requested id); DevTools protocol only, no page can call it. (b) If the experiment
   `kLazyBlinkTimezoneInit` were enabled (disabled by default, timezone_controller.cc:41), `host_timezone_id_` would be read after the
   pin and record the profile zone as "host" (affects only DevTools override restore logic). (c) `top-chrome-webui` renderers return
   from `Init()` before `instance()` (timezone_controller.cc:108-112) and are not pinned: browser UI only. (d) The Intl default LOCALE is
   still the browser UI locale (patch-review.md behaviour 2): `timeZoneName` strings ("GMT+2" vs "CEST") depend on it.
5. Docs now stale (not edited, owned by other authors): patch-gpu.md section 22 row for script_processor_node.cc describes the old
   in-loop hook; patch-system.md section 31 "Residual leaks" first bullet (`document.lastModified`) is superseded by T1.

## 7. Executed checks

* bb_audio_noise.cc (the edited version) + bb_audio_noise.h compiled with MSVC `/std:c++20 /W4` (VS 18 BuildTools) against shim headers
  (std::span for base::span, trivial NotShared/DOMFloat32Array/AudioBuffer, the real bb_profile.h, and the BB-PURE hash block of
  bb_profile.cc). Zero warnings in the owned files. Run: inert without profile; with profile (seed 123456): 1.0f -> 0.99999994f,
  1.0 -> 0.99999991257..., 0 and inf preserved, NaN preserved, nullptr tolerated, a 2-channel buffer scaled once, `Enabled()` true.
  This validates the helper only, NOT the Chromium integration.
* Python/IEEE-754 float32 emulation of the factor (section 2, Numerics).

## 8. Series check (executed)

Fresh sparse worktree of the tag (core.autocrlf=false) holding every file touched by any of the 13 patches (41 files), `files/` copied
over, then for each line of patches/series in order `git apply --check` followed by `git apply`: 13/13 OK (incl. the current 03-ua-headers
of another group). 22-audio.patch and 31-timezone.patch are LF-only, BB-BEGIN/BB-END balanced (7/7 in each). The resulting source of the
seven touched files is byte-identical to the worktree in which the edits were made.

## 9. Still UNVERIFIED

* Every Chromium compile / link / gn check: nobody compiled. Items with the highest residual compile risk in my files are low: the new
  `if (init; cond)` in document.cc (C++17, used elsewhere in blink) and the `UBool`/`UErrorCode` locals (copied from CanonicalEquals).
* Runtime of the pin on a real sandboxed Windows renderer (first `new Date().getTimezoneOffset()` and
  `Intl.DateTimeFormat().resolvedOptions().timeZone` in a fresh profile, in a Worker, SharedWorker and a service worker) - by reading
  only.
* `base::Time::LocalExplode` / OS-zone users outside third_party/blink/renderer (content/, components/, net/) - not enumerable on the
  blobless clone.
* Reach of the AudioWorklet / MediaStreamTrackProcessor bypasses (section 6.2).
* Interaction with YouTube specifically: no hook is on a playback path (decode, MediaSource, audible graph); analyser/offline/
  scriptprocessor read-back only. Not run.

## 10. Independent verification (verifier pass, worktree wt-v-audio-timezone, tag 159.0.8154.59)

Method: own sparse worktree of the tag, files/ copied over, all 13 patches applied in series order (13/13 OK), every claim of
sections 2-6 re-derived from the tree or from the DEPS-pinned sources (V8 f2f87d7723b0, ICU d3c612f44146, fetched as text from
chromium.googlesource.com). A second sparse worktree held every .cc/.h of third_party/blink/renderer/{core,modules,platform,
bindings,controller} and content/renderer for a text search. Both worktrees were removed afterwards. Nobody compiled Chromium.

Verdicts on the defects of sections 3, 5, 6 (ids A1, A2, T1, L1-L5):
* A1 CONFIRMED + fix correct. script_processor_handler.cc:125-132 (tag): AutoTryLock, silence when the lock is held.
  script_processor_node.cc:280 (tag): the main-thread copy takes the same lock. The hook now sits after the closing brace of
  the lock scope. `input_buffers_.at(double_buffer_index).Get()` is the same expression that already appears in the lock scope
  (tag :286-287); `external_input_buffer_` is a separate AudioBuffer (tag :122) whose memory the audio thread never reads
  (it reads shared_input_buffers_ made from input_buffers_). Each event overwrites every channel (copy_from, equal sizes by
  BufferTopologyMatches), so one perturbation per event, no compounding. Null input buffer (0 channels): skipped.
* A2 CONFIRMED + fix correct. Per-element loops: realtime_analyser.cc:161-173 and :217-229 (tag). `static const double gain`
  inside ActiveGain() is initialised only from a non-null profile (no latch while GetProfile() is null). Residual cost per
  element is still one exported call GetProfile() (CommandLine pointer test + static guard load); acceptable, not changed.
* T1 CONFIRMED + fix correct. document.cc:7228-7234 (tag) formats time.LocalExplode(); base::Time::LocalExplode is OS-based
  (base/time/time.h:811). The fix re-explodes with (UnixEpoch() + ConvertToLocalTime(time)).UTCExplode(): signatures verified
  at date_math.h:70 (WTF_EXPORT, namespace blink, base::Time -> base::TimeDelta), time.h:626 (static constexpr UnixEpoch),
  time.h:488 (TimeBase::operator+(TimeDelta)), time.h:810 (UTCExplode const, public). ConvertToLocalTime uses
  icu::TimeZone::createDefault() (date_math.cc:253), i.e. the pinned zone. Inert without a profile timezone key.
  Text search over blink/renderer {core,modules,platform,bindings,controller} + content/renderer for LocalExplode,
  LocalMidnight, FromLocalExploded, localtime, tm_gmtoff, GetTimeZoneInformation, icu::TimeZone, icu::Calendar, udat_open,
  ucal_open, kRedetect, adoptDefault, DateTimeConfigurationChangeNotification: only document.cc:7231 (fixed),
  modules/ml/webnn/.../ml_graph_dump.cc:1038 (debug file name), platform/wtf/date_math.cc:253 (ICU default),
  platform/text/locale_icu.cc:138 (explicit GMT) and :152 (default zone, created lazily after the pin),
  core/inspector/locale_controller.cc:24 and timezone_controller.cc:46 (DateTimeConfigurationChangeNotification with the
  default kSkip), content/renderer/renderer_main_platform_delegate_win.cc:57 (see 10.1). Closes the blink/renderer part of
  the earlier "not enumerated" item; content/ outside renderer/, components/, net/ stay UNVERIFIED.
* L1 CONFIRMED (limitation, not fixable inside rule 5). Arithmetic: byte value = 255*(db-min)/(max-min); a relative 1e-7
  change of db=-80 is 8e-6 dB, i.e. 3e-5 of one byte step.
* L2 CONFIRMED, and the one UNVERIFIED part is now verified by reading: modules/breakout_box/media_stream_track_processor.cc
  creates audio_underlying_source_ (lines 93-99, 159-176), so MediaStreamAudioDestinationNode -> MediaStreamTrackProcessor
  yields unperturbed realtime samples. AudioWorkletProcessor.process() inputs likewise. Owner decision, unchanged.
* L3 CONFIRMED, re-executed independently (pure Python, float32 rounding via struct): 482 376 (value, gain) pairs, 0 unchanged,
  max relative change 1.33333e-7.
* L4 CONFIRMED as nit (DevTools protocol only; kLazyBlinkTimezoneInit is FEATURE_DISABLED_BY_DEFAULT, tag :41).
* L5 CONFIRMED (patch-gpu.md:174 still describes the old in-loop hook; patch-system.md:115 lists lastModified as unfixed).

### 10.1 Timezone pin: ordering re-derived (not assumed)
* blink_initializer.cc (tag): InitializeCommon() calls GetBlinkInitializer().Initialize() (:150, comment :142-144 says this is
  where CoreInitializer::Initialize runs) -> core_initializer.cc:173 TimeZoneController::Init() -> instance() (static local,
  timezone_controller.cc:124) -> constructor -> pin. The first isolate is created later, in blink::Initialize() at
  blink_initializer.cc:195 (V8Initializer::InitializeMainThread); content/renderer/render_thread_impl.cc has no isolate use
  before blink::Initialize (:840). V8 at f2f87d77: DateCache() builds ICUTimezoneCache (date.cc:31-39), whose constructor only
  calls Clear(kSkip); GetTimeZone() calls icu::TimeZone::createDefault() lazily (intl-objects.cc:2797-2802); only kRedetect
  calls adoptDefault(detectHostTimeZone()) (:2833-2840) and Blink never passes it. DateTimeConfigurationChangeNotification
  defaults to kSkip (v8-isolate.h:1885). icu_timezone_data defaults true (flag-definitions.h:410); gin/ and blink v8_initializer
  set no timezone flag (text search of gin/v8_initializer.cc, gin/isolate_holder.cc, blink v8_initializer.cc and content/renderer/render_thread_impl.cc for "timezone|icu": no hit except the word PARTICULAR in a licence comment).
* Windows renderer: content/renderer/renderer_main_platform_delegate_win.cc:57 calls icu::TimeZone::createDefault() BEFORE the
  sandbox is lowered, only to cache the host zone (registry access). The pin replaces that default later through
  adoptDefault(createTimeZone(id)), which needs only the in-memory ICU data (no registry), so it also works inside the sandbox.
* ICU d3c612f4: getCanonicalID 4-argument overload timezone.h (id, canonicalID, UBool& isSystemID, UErrorCode&), body
  timezone.cpp:1540-1564; createTimeZone never returns nullptr (timezone.h:172-175); getUnknown() returns const TimeZone&.
* Funnel: no re-entrancy (BbProfileTimezoneId / GetCurrentTimezoneId never call instance()), so no deadlock on the static-local
  guard or on lock_. Without a profile the funnel is byte-identical to vanilla (effective_timezone_id == timezone_id).

### 10.2 Audio: re-derived
* Main-thread only: realtime_analyser.cc DCHECK(IsMainThread()) at tag :114,138,179,204; script_processor_node.cc:271
  CHECK(IsMainThread()); offline_audio_context.cc:563 DCHECK(IsMainThread()). Offline: NotifyComplete resets
  shared_render_target_ (offline_audio_destination_handler.cc:306) before OnChunkRendered (:318), tail frames are zeroed in
  FinishOfflineRendering (:270-275), target popped at offline_audio_context.cc:593 after Resolve (:582) -> once per target.
* New-file symbols (all read): AudioBuffer::numberOfChannels (audio_buffer.h:91), getChannelData(unsigned) public overload
  (:94, returns NotShared<DOMFloat32Array>), NotShared explicit operator bool / operator-> (array_buffer_view_helpers.h:64-65),
  DOMTypedArray::AsSpan() const -> base::span<ValueType> (dom_typed_array.h:96), LinearToDecibels(float) -> float
  (audio_utilities.h:51), AudioArray::operator[](size_t) -> T& (audio_array.h:133), ReductionValue() const -> float
  (dynamics_compressor_handler.h:40). DEPS: modules/DEPS +base/containers/span.h, +third_party/blink/public/common,
  +third_party/blink/renderer/core; webaudio/DEPS re-allows +third_party/blink/renderer/modules/webaudio. GN: both new files
  are in blink_modules_sources("webaudio") sources; bb_profile.h lives in public/common:headers, the same source_set as
  features.h, which webaudio already includes. No export macro is needed (all callers in the modules target).
* Blob ids: the pre-image `index` hashes of all 7 file diffs of 22 and 31 equal the tag blobs, the post-image hashes equal the
  blobs of the patched worktree (git hash-object), so `git apply --3way` has the correct base on a rebase.

### 10.3 Result of the verifier pass
No defect found beyond sections 3 and 5; no patch or file was changed by the verifier. Series check repeated at the end on a
pristine worktree + files/ (state of patches/ at that moment, 13 patches in series order): 13/13 apply, BB-BEGIN/END 7/7 in
22 and in 31. Still UNVERIFIED: every compile/link/gn step; runtime of the pin inside a real sandboxed renderer; ICU tzdata
coverage of the ids the generator emits (an id unknown to the bundled ICU makes BbProfileTimezoneId() return null and the pin
silently stays inert: the Rust side should only emit ids that `icu::TimeZone::getCanonicalID` accepts as system ids).
