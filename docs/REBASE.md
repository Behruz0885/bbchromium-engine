# Rebasing the engine patches onto a new Chromium release

Chrome ships a new stable build about every two weeks (point releases such as 159.0.8154.59 -> 159.0.8154.7x and, less often, a new major).
Security fixes matter: this browser holds Google logins, so a stale engine is a liability. The patches are small by design (ENGINE.md rules 6-7),
so a point release usually applies with **zero** changes; a new major sometimes needs hunk fixes. Budget: point release 30 min of attention + one build; major 1-4 h + one build.

## 1. Pick the tag

* Stable Windows versions: https://chromiumdash.appspot.com/releases?platform=Windows (or `git ls-remote --tags https://chromium.googlesource.com/chromium/src.git "refs/tags/160.*"`).
* Take the tag that Google Chrome stable is on (the Rust manager's `ua` major must equal the engine's real major, ENGINE.md section 1).
* Same major, newer build number -> "point release" (section 2). New major -> also read section 5 (API drift).

## 2. Apply on a pristine tree (do not "update in place")

```powershell
cd C:\engine
.\scripts\sync.ps1 -Root C:\cr -Tag <NEW_TAG>              # resets src to the new tag and re-syncs DEPS (discards local changes)
.\scripts\apply-patches.ps1 -Src C:\cr\src -Reset          # -Reset = git reset --hard + remove engine\files copies, then copy + apply
```
Reading the output: `[applied ]` clean, `[already ]` nothing to do, `[3-way   ]` applied with fuzz -> review that hunk and regenerate the patch (section 4);
a stop with "Patch does not apply" = conflict.

Equivalent manual flow on the sparse reference clone `C:\BrowserBest\engine\chromium` (read-only; use a worktree, never edit there).
Review 2 ran this recipe on the 159 tag (all 13 patches `git apply --check` and apply in series order):
```
git fetch --depth 1 origin tag <NEW_TAG>
git worktree add --no-checkout ../wt-rebase <NEW_TAG>
cd ../wt-rebase
git config core.autocrlf false
git sparse-checkout init --no-cone       # --no-cone: the patches touch single files, not whole directories
git sparse-checkout set --no-cone <dirs and/or files the patches touch, e.g. /third_party/blink/common/BUILD.gn>
git checkout -f HEAD                     # a plain `git checkout` / `git checkout .` does NOTHING in a --no-checkout worktree
cp -r ../files/. .                       # new files (files\), dotfiles included
git apply --3way ../patches/NN-name.patch   # one at a time, in patches\series order
```
Git Bash (MSYS) rewrites arguments that start with `/` into `C:/Program Files/Git/...` and silently corrupts the sparse set: use PowerShell, `MSYS_NO_PATHCONV=1`,
or write `$(git rev-parse --git-path info/sparse-checkout)` by hand.

## 3. Resolving conflicts (finding BB-BEGIN / BB-END)

`git apply --3way` writes conflict markers into the file and lists it as `U` (unmerged):
```
git -C C:\cr\src diff --name-only --diff-filter=U          # files with conflicts
git -C C:\cr\src grep -n -E "^(<<<<<<<|=======|>>>>>>>)"   # markers
git -C C:\cr\src grep -n -E "BB-(BEGIN|END)" -- <file>      # our hooks in that file
```
Rules while resolving:
1. Take upstream's new code as the base, then re-insert our hook between a fresh `// BB-BEGIN <area>` / `// BB-END` pair at the equivalent place. Never delete a marker alone: `apply-patches.ps1` fails if BEGIN and END counts differ in any touched file.
2. If upstream renamed/moved the function: find the new home (`git log -S"OldName"` is not available in a shallow clone - use https://source.chromium.org or `git grep` in the new tree), keep the hook one-line and `blink::bb::GetProfile()`-guarded (ENGINE.md rule 1).
3. If upstream deleted the surface entirely: drop the hook, record it in the patch description, and add a smoke test (section 6) that proves the surface is still covered some other way.
4. Never "repair" values in C++ (ENGINE.md section 1) and never add logging of values.

## 4. Regenerate the patch (only YOUR files)

```
git -C C:\cr\src diff --no-color --output=C:\BrowserBest\engine\patches\NN-area.patch HEAD -- <files of that patch only>
```
Use `--output=`, NOT the shell redirect `> NN-area.patch`: in Windows PowerShell 5.1 `>` writes UTF-16 with a BOM (a regenerated 1072-byte patch came out as 2194 bytes of UTF-16
with a BOM, which `git apply` cannot read; measured in review 2), and PowerShell redirection can also turn LF into CRLF. Check afterwards that the patch has LF endings and no BOM.
Then prove the series on a clean checkout of the NEW tag (this is the acceptance gate):
```
git worktree add --no-checkout ../wt-verify <NEW_TAG>   # same sparse set, git checkout, copy files\ over it
git apply --check ../patches/NN-area.patch              # for every patch, in series order (apply each one for real before checking the next if they overlap)
```
or simply run `.\scripts\apply-patches.ps1 -Src <fresh checkout> -Reset` twice: first run all `[applied ]`, second run all `[already ]`, exit code 0 both times.
Remove the worktrees afterwards (`git worktree remove --force`; disk is tight).

## 5. API drift to look for on a new MAJOR (cheap greps before building)

* Every symbol the patches use still exists: `blink::bb::GetProfile`, the include lines of each hook, `BLINK_COMMON_EXPORT`, `base::Base64UrlDecode`, `base::JSONReader` (grep in the new tree).
* `third_party/blink/common/BUILD.gn` still lists `bb/bb_profile.cc` and the export/visibility rules still allow `//third_party/blink/public/common/bb`.
* `kSwitchNames` arrays in `render_process_host_impl.cc` / `gpu_process_host.cc` and the UA functions in `components/embedder_support/user_agent_utils.cc` kept their shape.
* `build/vs_toolchain.py` (`SDK_VERSION`, `MSVS_VERSIONS`), `docs/windows_build_instructions.md` (VS/SDK versions) and `DEPS` (`depot_tools` pin, `clang`, `rust-toolchain`) - then update `scripts/sync.ps1` (`-DepotToolsRev` default), `scripts/install-winsdk.ps1`, `scripts/args.gn` and `docs/BUILD.md` section 1.
* Re-verify every name in `scripts/args.gn` against the new tree (the table in BUILD.md section 3 gives file:line to start from): `git show <TAG>:<file> | Select-String <arg>`
  (PowerShell) or `... | grep -n <arg>` (Git Bash). `gn gen --fail-on-unused-args` (build.ps1) then fails in seconds on any name that no longer exists.
* `.github/workflows/build-stage.yml`: `runs-on` label (check actions/runner-images README and its open "deprecation" issues; `windows-2025-vs2026` is deprecated since 2026-12-01), the action majors
  (`gh api repos/actions/checkout/releases/latest` etc.), the Visual Studio generation the image carries versus `MSVS_VERSIONS` in `build/vs_toolchain.py`.
* `chrome/installer/mini_installer/chrome.release` against the allow-list in `scripts/package.ps1` (new runtime files can appear with new majors; at 159 the list includes
  `libLiteRtWebGpuAccelerator.dll`, `optimization_guide_internal.dll`, `IwaKeyDistribution\`).
* Inherited DEPS repos: `ffmpeg_branding` (third_party/ffmpeg) and `v8_symbol_level` (v8) live outside src; read them at the revisions in the new DEPS.

## 6. Smoke tests (run the built zip with a test `--bb-profile`, then without)

Use two profiles A and B that differ only in `seed`/identity, `--user-data-dir` per profile, and a local test page (do not use third-party fingerprint sites with real accounts).

1. Without the switch: `chrome://version` shows `159.x`; page behaviour identical to stock (canvas hash equals an unpatched Chromium of the same version on the same GPU).
2. Bad input: `--bb-profile=` (empty), garbage base64, valid base64 but invalid JSON, `"v": 2`, 24 001 characters -> browser starts, engine behaves as vanilla, exactly one warning in the browser process log.
3. Consistency: `navigator.userAgent`, `navigator.userAgentData` (low and `getHighEntropyValues`), the request headers `User-Agent` / `sec-ch-ua*` / `Accept-Language` (a local echo server) agree - in the main frame, a cross-origin iframe, a dedicated worker, a shared worker and a service worker.
4. Determinism: reload and reopen -> identical canvas `toDataURL`, `getImageData`, WebGL `readPixels`, AudioBuffer/Analyser values, `getBoundingClientRect`; profile B differs from A; visible rendering unchanged (screenshot diff = 0).
5. Hardware/screen/timezone/locale: `hardwareConcurrency`, `deviceMemory`, `screen.*`, `Intl.DateTimeFormat().resolvedOptions().timeZone`, `new Date().getTimezoneOffset()`, `toLocaleString()` identical on main thread and in workers.
6. WebGL/WebGPU: `getParameter(UNMASKED_VENDOR/RENDERER_WEBGL)` and `OffscreenCanvas` in a worker match the profile; `getSupportedExtensions()` untouched; `navigator.gpu.requestAdapter().info` as configured.
7. Fonts: allowlist mode - a non-listed installed family resolves like an uninstalled one (measureText width equals the fallback width); `queryLocalFonts` consistent.
8. Native-looking: `Function.prototype.toString.call(HTMLCanvasElement.prototype.toDataURL)` is `[native code]`; property descriptors/prototypes unchanged; no `navigator.webdriver` (must be `false`).
9. Product sanity: YouTube (H.264/AAC/VP9/AV1 playback), YouTube Studio upload dialog and analytics, accounts.google.com sign-in page loads without "this browser may not be secure"; Widevine probe `requestMediaKeySystemAccess('com.widevine.alpha', ...)` result recorded (see BUILD.md section 8.3).
10. No phone-home regression: with the manager's proxy off, a short network capture shows no new endpoints versus the previous release (ENGINE.md section 0).
11. Process model: crash-free open of 10 tabs, an incognito window, a popup, a `window.open` cross-site iframe (switch forwarded to renderer, GPU and utility processes: `chrome://gpu` and `chrome://process-internals`).

## 7. Release bookkeeping

* Update the tag in `docs/BUILD.md` section 1, `ENGINE.md` section 0/5 text, the `chromium_tag` default in `.github/workflows/build-engine.yml` and the `$Tag` defaults in `scripts/sync.ps1` / `scripts/ci-stage.ps1`.
* Tell the Rust side the new engine version (its `ua` major and `full_version_list` must follow the engine).
* Keep the last two zips' SHA-256 (`dist\*.zip.sha256`) so a bad build can be rolled back.
* If a point release applies with all `[applied ]` and the smoke tests 1-5 pass, ship it; run the full list on every major.
