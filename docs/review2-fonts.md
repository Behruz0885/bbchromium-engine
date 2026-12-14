# review2-fonts: adversarial compile-and-runtime review of patch 32-fonts

Reviewer group "fonts". Tag 159.0.8154.59. Nobody compiled anything. Every statement is one of:
"executed" (a command was run and its output read), "symbol verified at <file:line>", "signature verified",
or UNVERIFIED with the reason. The words "it compiles" are not used.

Files owned: patches/32-fonts.patch (regenerated, see section 3). No file under files/ belongs to this group.
files/third_party/blink/public/common/bb/bb_profile.h was NOT edited.

## 1. Executed checks

* Pristine sparse worktree of the tag + files/ copied over + the 13 patches of patches/series applied in series
  order with `git apply --check` then `git apply`: 13/13 OK (snapshot of patches/ taken after 32-fonts was
  regenerated). The 5 source files produced by that run are byte-identical to the ones I edited (cmp).
* BB-BEGIN / BB-END: 15 + 15 in the patch; balanced in each of the 5 files and in all 48 files of the series.
* LF only: 0 CR bytes in the patch and in the 5 files (tr -cd '\r' | wc -c).
* checkdeps (buildtools/checkdeps/checkdeps.py from the tag, run through a tiny wrapper because the script calls
  `git.bat`; the wrapper only replaces the `git ls-files` helper) on the patched tree:
  third_party/blink/renderer/platform/fonts -> SUCCESS, third_party/blink/renderer/modules/font_access -> SUCCESS,
  third_party/blink/renderer/core/css -> SUCCESS. Negative control: a scratch file including chrome/browser/foo.h
  and renderer/core/dom/document.h was reported ("no rule applying" / "-third_party/blink/renderer/core"), a scratch
  include of third_party/blink/public/common/bb/bb_profile.h was NOT reported. So the new includes
  (bb_profile.h, base/containers/flat_set.h, base/no_destructor.h, base/containers/span.h, platform/fonts/font_cache.h
  from modules/font_access) are accepted by the DEPS chain of the tag.
* gn check / gn gen / a real compile: NOT run (no GN, no clang on this machine). UNVERIFIED.

## 2. Verified by reading (symbol verified at ...)

Placement and visibility
* `FontCache::IsFamilyHiddenByProfile(const AtomicString&)` is declared `static`, in the `public:` section
  (font_cache.h:142; `public:` at :99, `private:` at :259) of `class PLATFORM_EXPORT FontCache final` (:97), so
  modules/font_access can call it and it is exported from blink_platform. Defined font_cache.cc:283.
* menu_/small_caption_/status_font_family_name_ are `static AtomicString*` private members (font_cache.h:333/335/337),
  defined in win/font_cache_skia_win.cc:67/69/71 (nullptr initial), written by Set*FontMetrics (:137/144/151,
  `new AtomicString`, leaked, never freed). A static member function may read them; the loop is under
  BUILDFLAG(IS_WIN) like the declarations. They are set from WebViewImpl::UpdateFontRenderingFromRendererPrefs
  (core/exported/web_view_impl.cc:3758-3766), i.e. at WebView creation, before page script runs.
* A braced list of three `AtomicString*` in a range-for deduces std::initializer_list<AtomicString*>; the loop
  variable `const AtomicString*` is initialised from `AtomicString*`. `EqualIgnoringAsciiCase(AtomicString,
  AtomicString)` is the same call shape as alternate_font_family.h:44-52 (StringView overload, string_view.h:565).

APIs used
* base::NoDestructor: `template <typename... Args> explicit NoDestructor(Args&&...)` (base/no_destructor.h:97-99);
  static_assert needs a non-trivially-destructible T: BbFontAllowlist holds a flat_set -> OK.
* base::flat_set<std::string>(std::vector<std::string>&&): `flat_tree(container_type&& items, const key_compare& = ...)`
  (base/containers/flat_tree.h:186); default Compare is std::less<>; `contains(const KeyT<K>&)` (flat_tree.h:358)
  with a std::string temporary.
* String::FoldCase() const (wtf_string.h:587, wtf_string.cc:220), String::Utf8() (wtf_string.h:390), AtomicString ->
  const String& (atomic_string.h:163), AtomicString::FromUtf8(span<const uint8_t>) and (std::string_view)
  (atomic_string.h:89-92). `AtomicString::FromUtf8(element.family())` (std::string) picks the string_view overload
  (std::string is not convertible to span<const uint8_t>); same shape as the existing String::FromUtf8(element.family())
  at font_access.cc:178.
* Skia at the DEPS revision 0426edc17189413179d678b2cb18ba27d97a364b (fetched from
  chromium.googlesource.com/skia/+/<rev>/include/core/SkTypeface.h?format=TEXT): `struct LocalizedString {SkString fString;
  SkString fLanguage;}` (:261), `class LocalizedStrings` with `virtual bool next(LocalizedString*)` and non-const `void
  unref() { delete this; }` (:265-272), `LocalizedStrings* createFamilyNameIterator() const` (:281). SkString.h (same
  rev): `size()` :131, `data()` :132. Same call shapes are already used in-tree (font_platform_data.cc:171-181,
  win/font_cache_skia_win.cc:313-325), including `base::as_byte_span(SkString)`.
* FontPlatformData::Typeface() const returns SkTypeface* (font_platform_data.h:98); FontFamily::FamilyName() returns
  const AtomicString& (font_family.h:59); AdjustFamilyNameToAvoidUnsupportedFonts / AlternateFamilyName return
  const AtomicString& to statics (alternate_font_family.h), so the references bound in the hooks do not dangle;
  alternate_font_family.h is already included by font_cache.cc:70 and font_cache_skia.cc:47.
* font_family_names::kSystemUi exists (font_family_names.json5:9), already used at font_cache.cc:249/267 (unpatched).
* GN: font_cache.cc/.h and skia/font_cache_skia.cc and win/font_cache_skia_win.cc are already in
  renderer/platform/BUILD.gn (lines 716-717, 871, 1797); no new source file. bb_profile.h is added to
  public/common:headers by 01-core-profile; platform depends on //third_party/blink/public/common (BUILD.gn:318),
  which is `component("common")` with public_deps = [":headers", "//third_party/blink/common"] and the
  BLINK_COMMON_EXPORT symbol bb::GetProfile().
* -fno-threadsafe-statics is NOT set anywhere in build/config/compiler/BUILD.gn, so the function-local
  `static const base::NoDestructor<BbFontAllowlist>` is initialised thread-safely.
* Unsafe-buffers: the added code has no raw pointer arithmetic or indexing (range-for over arrays, std::size,
  flat_set); nothing needs UNSAFE_BUFFERS.

Where lookups by name reach the hook (every call site)
* FontCache::GetFontData <- FontFallbackList::GetFontData (font_fallback_list.cc:158,170), CSSFontSelector
  (css_font_selector.cc:256,264, generic families + size-adjust), OffscreenFontSelector (offscreen_font_selector.cc:55:
  workers / OffscreenCanvas use the same function), LocalFontFaceSource::CreateFontData (local_font_face_source.cc:108,
  kLocalUniqueFace), FontCache::MaybePreloadSystemFonts.
* IsPlatformFamilyMatchAvailable <- CSSFontSelectorBase (css_font_selector_base.cc:32) <- FontFaceSet::check()
  (font_face_set.cc:257). check() returns true for any family that is not an @font-face family, so it cannot be used
  to enumerate system fonts with or without the patch.
* IsPlatformFontUniqueNameMatchAvailable <- LocalFontFaceSource::IsLocalFontAvailable (local_font_face_source.cc:46).
* FallbackOnStandardFontStyle (skia/font_cache_skia.cc:121) <- Windows PlatformFallbackFontForCharacter (:281).
* GetDWriteFallbackFamily (win/font_cache_skia_win.cc:225) <- PlatformFallbackFontForCharacter (:299).
* FontCache::GetFontPlatformData is private; the only friends are FontGlobalContext, SimpleFontData, FontFallbackList,
  FontPlatformDataCache, tests (font_cache.h:373-377); none of them calls it by a page-controlled name.
* `FontCache::Get()` is per thread (FontGlobalContext is a ThreadSpecific<Persistent<>>, font_global_context.cc:17-25);
  the hook is a static function over the immutable process-global profile, so main / worker / iframe answer the same.

Resolution equals "uninstalled family": FontFallbackList::GetFontData (font_fallback_list.cc:147-193) continues with the
next family when GetFontData returns nullptr, then -webkit-standard through the selector, then
GetLastResortFallbackFont. A hidden family returns nullptr exactly where a missing one does. Generic keywords that
the selector cannot map reach FontCache as the literal "sans-serif" etc.; those are "hidden" by name and a real lookup
of that literal name also fails on Windows, so nothing changes.

Essential list (kBbEssentialFamilies) checked against the tag: locale_settings_win.grd:126-166 gives standard = Times New
Roman, fixed = Courier New (alt Consolas), serif = Times New Roman, sans-serif = Arial, cursive = Comic Sans MS,
fantasy = Impact, math = Cambria Math, NTP/arabic sans = Segoe UI. The form-control font is DefaultGUIFont() = "Arial"
(core/layout/layout_theme_font_provider.cc:47-50). `font: menu / small-caption / status-bar` read the three dynamic
OS UI families, which IsFamilyHiddenByProfile never hides. system-ui is never hidden. Windows alias adjustments
(Courier -> Courier New, MS Sans Serif -> Microsoft Sans Serif, MS Serif/Times -> Times New Roman) land on essential
names. So generic families, form controls, MathML and WebUI (chrome://) text keep their fonts.

Browser process / WebUI: blink_platform is `component("platform")` with visibility = [ "//third_party/blink/*" ]
(renderer/platform/BUILD.gn:432-434), so browser-process code (chrome/browser, content/browser) cannot link FontCache;
browser UI text is drawn by Views / gfx::Font / Skia and is not affected. WebUI pages are rendered by renderer processes
which receive the switch (02-switch-forwarding: render_process_host_impl.cc kSwitchNames) and are therefore subject
to the allowlist; the essential list keeps Segoe UI / Arial, and OS-UI-language fonts are covered by the menu/status/
small-caption exemption. A non-English OS whose WebUI `$i18n{fontfamily}` starts with e.g. "Meiryo UI" falls back to the
next family (Arial/sans-serif) plus system fallback for the glyphs: no tofu, a different face.

## 3. Defects found and changed in 32-fonts.patch

| # | file:line (patched tree) | class | before | after |
|---|---|---|---|---|
| 1 | platform/fonts/font_cache.cc:313-334 (GetFontData) | behaviour | A hidden family returned nullptr at once. A genuinely uninstalled family is still matched through its alias: FontPlatformDataCache::GetOrCreateFontPlatformData (font_platform_data_cache.cc:74-100) retries `AlternateFamilyName()` (Windows: Helvetica -> Arial). With the old hook `font-family: Helvetica, monospace` resolved to monospace although the same page on a real Windows machine without Helvetica resolves to Arial; detection scripts that probe "Helvetica" saw "absent" where real Windows Chrome says "present". | If the (adjusted) family is hidden and the call is kAllowAlternate, resolve only the alias, and only if the alias is visible: `GetFontData(desc, alias, kNoAlternate)`; otherwise nullptr. The hidden installed family itself is never looked up. Recursion depth is 1 (the inner call is kNoAlternate and returns before it can recurse). |
| 2 | platform/fonts/font_cache.cc:155-160 (BbIsTypefaceHidden) | perf | Checked only `bb::GetProfile()`: with a valid profile whose fonts.mode is "off" every local() lookup still created the family-name iterator (possible IPC to the font service on first use) and walked it. | Returns false immediately unless `profile->fonts.mode == bb::FontMode::kAllowlist`. |

No compile, link, gn, dep-rule or plugin defect was found in the 5 hunks. The regenerated patch differs from the old
one only in these two edits (diff of the two files with index lines removed).

## 4. Not changed (decisions, risks, UNVERIFIED)

Behaviour / fidelity
* Weight / stretch suffixed names (Segoe UI Light, Segoe UI Semibold, Calibri Light, Arial Narrow ...). On Windows,
  CreateFontPlatformData (win/font_cache_skia_win.cc:464-486) resolves "X Light" through the base family X.
  IsFamilyHiddenByProfile compares the whole string, so "Segoe UI Light" is hidden unless it is in fonts.list even
  though "Segoe UI" is essential. A real Windows machine with Segoe UI reports it as present. Not fixed (would
  duplicate the suffix tables). The Rust generator should list every suffixed name it wants visible.
* The essential list is always visible, so a profile that wants Impact / Comic Sans MS / Cambria Math / Microsoft Sans
  Serif / Consolas absent cannot have that. Intentional: they are the generic-family backing fonts.
* system-ui always resolves to the real OS UI font (SystemFontPlatformData via MenuFontFamily). It leaks the host UI
  font only through text metrics; by design (see essential-list reasoning).
* CJK / Indic default generic fonts (Meiryo, Yu Gothic, Microsoft YaHei, Malgun Gothic, Nirmala UI ... from
  locale_settings_win.grd:232-365) are hidden unless listed; pages in those languages render with Arial plus system
  fallback glyphs. No tofu (system fallback is unfiltered), but a profile for a CJK locale should list them.
* Sub-optimal but accepted: IsFamilyHiddenByProfile allocates (FoldCase + Utf8) per call in allowlist mode. The calls are
  not per glyph: FontFallbackList caches the resolved FontData per family index and FontFallbackMap caches the lists per
  FontDescription, so GetFontData runs once per (FontDescription, family) and FallbackFontForCharacter once per
  unsupported run; each costs far more than two small allocations. Without a profile the first statement returns before
  any allocation. The vanilla path additionally evaluates AdjustFamilyNameToAvoidUnsupportedFonts once more (four
  EqualIgnoringAsciiCase calls on Windows).
* Thread safety: the allowlist is built once under the C++11 static-init lock from the immutable profile and is read-only
  afterwards. The three UI-font pointers are plain loads of pointers that the main thread overwrites (leaking the old
  AtomicString) when renderer prefs change; a worker can read a pointer that is being replaced. Pointer-sized aligned
  loads, old and new objects both stay alive: benign, and the same pattern as the existing MenuFontFamily() accessors.
* BbIsTypefaceHidden fails open: a typeface that reports no family names (iterator null or empty) is NOT hidden.

Remaining ways a page can still learn about installed (hidden) fonts. NOT enumerations by name; side channels:
1. System fallback by glyph metrics. win/font_cache_skia_win.cc GetFallbackFamilyNameFromHardcodedChoices (:159-223:
   GetFallbackFamily() script table, kCjkFonts, kCommonFonts such as "arial unicode ms", "lucida sans unicode",
   "palatino linotype", "ms pgothic", "simsun" ...) calls GetFontPlatformData directly and is unfiltered, and so is the
   typeface looked up from the DirectWrite answer (:260). A page can pick characters that only one of these fonts covers
   and compare widths against a baseline: roughly one bit per font in those two lists, host dependent. Optional minimal
   fix (NOT applied, because it moves CJK/symbol fallback from a cheap cache hit to a DirectWrite call per distinct
   run and I cannot test rendering): in that function `if (IsFamilyHiddenByProfile(fallback_family)) skip` and
   `if (IsFamilyHiddenByProfile(AtomicString(font))) continue;` inside both loops; DirectWrite fallback
   (GetDWriteFallbackFamily) then supplies the glyphs.
2. system-ui metrics (host UI font).
3. Extension API chrome.fontSettings.getFontList() enumerates all system fonts, but only for an extension with the
   "fontSettings" permission, not for pages.
4. PDF viewer (PDFium) uses its own font mapper outside Blink.

Covered (enumeration or probing of a hidden family fails like an uninstalled one): CSS font-family by name (window,
iframe, dedicated/shared/service worker, OffscreenCanvas, canvas 2D font, measureText, SVG text, Range rects),
@font-face src: local() and FontFace load/status (both IsPlatformFontUniqueNameMatchAvailable and the
kLocalUniqueFace GetFontData), FontFaceSet.check() / load() / iteration (only author fonts; check() is always true for
non-@font-face families), getComputedStyle (reports the specified list only), queryLocalFonts (filter by family;
font_access.cc:163; the postscript-name filter runs after it so a hidden family cannot be reached by postscript name).

UNVERIFIED (reason)
* Everything that needs a compiler or GN: gn gen/check, template instantiation of NoDestructor/flat_set with the
  new class, clang plugin and -Wunsafe-buffer-usage results (no toolchain here).
* Run-time behaviour of DWriteFontTypeface::onCreateFamilyNameIterator for local() typefaces on Windows (Skia
  src/ports not fetched); BbIsTypefaceHidden assumes it lists the legacy and the typographic family name and fails open
  when it lists none.
* That Windows 10/11 always has Comic Sans MS, Impact, Cambria Math, Microsoft Sans Serif (taken from the
  locale_settings_win.grd defaults and Chromium's own use, not from a machine).

## 5. Open questions (owner decision)

1. Do you want the hardcoded-fallback filtering described in section 4, item 1 (privacy gain: host-only fonts such as
   Arial Unicode MS stop being detectable; cost: more DirectWrite fallback calls on CJK / symbol heavy pages)?
2. Should the Rust generator emit the weight/stretch suffixed names (Segoe UI Light/Semibold/Semilight, Calibri Light,
   Arial Narrow/Black) together with their base families, and the CJK defaults for CJK locales?

## 6. Independent verification (verifier role, worktree wt-v-fonts, tag 159.0.8154.59)

Nothing below trusts sections 1-5. Every claim was re-derived from the tree (or from Skia at the DEPS revision
0426edc17189413179d678b2cb18ba27d97a364b, fetched as text from chromium.googlesource.com). No compiler, no GN:
"symbol verified" means read at the cited line; nothing was compiled.

Executed
* Whole series, in series order, on the pristine tag tree + files/: built a scratch git index from `git read-tree
  feb46ee80`, added the 10 files/ blobs, then `git apply --cached` of the 13 patches one after the other:
  13/13 OK. The 5 font files in that index have the same blob ids as the files in the verifier worktree
  (git ls-files -s vs git hash-object). `git diff feb46ee80` of those 5 files is byte-identical to
  patches/32-fonts.patch (including index lines). 15 BB-BEGIN / 15 BB-END in the patch, 0 CR bytes, no trailing
  whitespace, no added line > 80 columns.
* DEPS: ran buildtools/checkdeps (builddeps.DepsBuilder + cpp_checker.CppChecker, git ls-files bypassed) on
  platform/fonts, platform/fonts/win, platform/fonts/skia, modules/font_access, core/css of the patched tree:
  0 violations. The rule that admits third_party/blink/public/common/bb/bb_profile.h from renderer/platform is
  "Default rule for third_party/blink" (rules.RuleApplyingTo); chrome/browser/foo.h and
  renderer/core/dom/document.h are rejected by the same query (negative control).

Defects of the first reviewer, re-derived
* F1 CONFIRMED real, fix CORRECT. font_platform_data_cache.cc:74-100 retries AlternateFamilyName() only for
  kAllowAlternate (and kLastResort behind a runtime flag); alternate_font_family.h: Helvetica -> Arial on Windows.
  Symbols used by the fix verified: AlternateFamilyName(const AtomicString&) -> const AtomicString&
  (alternate_font_family.h, included at font_cache.cc:70), AlternateFontName::{kAllowAlternate,kNoAlternate,
  kLocalUniqueFace,kLastResort} (font_cache.h:80-85), GetFontData(const FontDescription&, const AtomicString&,
  AlternateFontName) (font_cache.h:114-117). Recursion depth is 1 (inner call is kNoAlternate, returns before the
  alias branch). The only alias target that can be visible while its source is hidden is Helvetica -> Arial
  (Courier/MS Sans Serif/MS Serif/Times are rewritten to essential names by AdjustFamilyNameToAvoidUnsupportedFonts
  first).
* F2 CONFIRMED (perf), fix CORRECT (BbIsTypefaceHidden returns before createFamilyNameIterator unless mode ==
  kAllowlist; FontMode::kAllowlist verified in bb_profile.h:96).
* F3 CONFIRMED (fidelity gap, no crash). win/font_cache_skia_win.cc:341-486: after a failed whole-name lookup the
  Windows path strips a weight/stretch suffix and resolves through the base family, so a real machine with
  Segoe UI answers "Segoe UI Semibold" and "Arial Narrow" even without those faces. The hook compares the whole
  string. Left to the generator (docs/fonts-windows.json "derived" names); a C++ fix would copy the two suffix
  tables, not applied.
* F4 CONFIRMED side channel, decision NOT to filter is right: GetDWriteFallbackFamily (OS fallback) stays
  unfiltered by design, so filtering the hard-coded kCjkFonts/kCommonFonts lists would only change which
  candidate is tried first and the OS would still return the real installed font for the same glyph. Gain is
  marginal, cost is more DirectWrite calls.
* F5 CONFIRMED (nit). StringImpl::FoldCase always allocates for non-empty input (string_impl.cc:525-560), String::
  FoldCase (wtf_string.cc:220). Hot-path argument holds: font_fallback_list.cc:147-222 resolves once per
  (FontDescription, family index).
* F6 CONFIRMED (design). F7 CONFIRMED benign: win/font_cache_skia_win.cc:135-153 `new AtomicString`, never freed;
  the hook only reads them through const references (no ref-count traffic across threads).

UNVERIFIED items of section 4 that are now resolved
* DWriteFontTypeface::onCreateFamilyNameIterator (SkTypeface_win_dw.cpp:430-445, Skia 0426edc1) first builds
  SkOTUtils::LocalizedStrings_NameTable::MakeForFamilyNames, whose name ids are {1 FontFamilyName,
  16 PreferredFamily, 21 WWSFamilyName} (SkOTUtils.cpp:262-266), and falls back to the DWrite family names.
  So BbIsTypefaceHidden sees both the legacy and the typographic family: local("Segoe UI Light") is visible when
  "Segoe UI" is visible. SkTypeface.h:261-281 (LocalizedString{fString,fLanguage}, next(), unref(),
  createFamilyNameIterator() const) and SkString.h:131-136 (size/data/begin/end) re-read.
* base::flat_set is an alias template of flat_tree at this tag (flat_set.h:166-169); flat_tree has
  flat_tree(container_type&&, const key_compare& = key_compare()) (flat_tree.h:186), operator=(flat_tree&&) = default
  (:225) and `template <typename K = Key> constexpr bool contains(const KeyT<K>&) const` (:358): the used shapes
  compile on paper. NoDestructor: explicit variadic ctor plus explicit NoDestructor(const T&)/(T&&)
  (no_destructor.h:96-105); BbFontAllowlist(const FontsProfile&) is explicit, so the variadic overload is chosen.
* base::as_byte_span(SkString&) is the same call as font_platform_data.cc:181 (SkString has begin/end/data/size).
* The clang plugin's "complex class needs out-of-line ctor" check only runs for classes in headers; BbFontAllowlist
  lives in the .cc.

Entry points (every by-name path re-read): FontFallbackList::GetFontData (font_fallback_list.cc:158,170),
CSSFontSelector (css_font_selector.cc:256,264), OffscreenFontSelector (offscreen_font_selector.cc:55; workers and
OffscreenCanvas), LocalFontFaceSource (local_font_face_source.cc:46 via IsPlatformFontUniqueNameMatchAvailable,
:108 via GetFontData/kLocalUniqueFace), FontMetadata::BlobImpl (font_metadata.cc:71, kLocalUniqueFace, only reached
for entries that passed the queryLocalFonts filter), FontCache::MaybePreloadSystemFonts (font_cache.cc:615),
FontFaceSet::check -> CSSFontSelectorBase::IsPlatformFamilyMatchAvailable (font_face_set.cc:257; check() returns
true for every non-@font-face family, so it never enumerates system fonts). GetLastResortFallbackFont and the
Windows fallback functions call the private GetFontPlatformData directly and are not hooked (by design).

Remaining ways to learn about hidden installed fonts (not by name): system fallback by glyph coverage (OS
fallback and the hard-coded fallback lists), system-ui / OS UI fonts (menu, small-caption, status), timing of
lookups, extension chrome.fontSettings, PDF viewer. Not remaining: document.fonts / FontFaceSet iteration (author
fonts only), check(), load(), local() in @font-face and FontFace, canvas / OffscreenCanvas / SVG / Range rects,
measureText, getComputedStyle, queryLocalFonts (family filter runs before the postscript-name filter).

Changes by the verifier: none to patches/32-fonts.patch (no compile, link, gn, dep-rule, plugin or crash defect
found in the 5 hunks). Nits not changed: (a) without a profile GetFontData and IsPlatformFamilyMatchAvailable still
evaluate AdjustFamilyNameToAvoidUnsupportedFonts once more (4 EqualIgnoringAsciiCase on Windows, no allocation);
(b) FontAccess::DidGetEnumerationResponse atomizes every enumerated family name even without a profile (one
temporary AtomicString per entry, freed at the end of the iteration).
