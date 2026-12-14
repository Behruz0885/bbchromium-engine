# Building bbchromium (patched Chromium 159.0.8154.59) - requirements, options, recommendation

Status of every claim: **[tree]** = read in the Chromium tag 159.0.8154.59 (file:line given), **[dep]** = read in a DEPS
repository at the revision DEPS pins, **[ugc]** = read in the ungoogled-chromium-windows repo (GitHub, fetched 2026-12-14),
**[gh]** = GitHub docs page (summarised by a tool, numbers copied), **UNVERIFIED** = my estimate or memory, nobody ran it.
Nothing here was compiled: the scripts parse (PowerShell 5.1 and 7), `apply-patches.ps1` was run for real (5.1 and 7) on a sparse
worktree of the tag, `build.ps1` / `package.ps1` were run against fake gn/autoninja and a synthetic out dir (exit codes 0 / 7 / 124),
the workflows were validated structurally. `sync.ps1`, `install-winsdk.ps1` and the workflows were NOT executed (they download and
run binaries). A real build will find things this document cannot. Review 2 details: `docs/review2-infra.md`.

## 0. Recommendation (read this first)

1. **Do not build on the owner's PC** (34 GB disk, 7.6 GB RAM; Chromium's own doc asks >= 100 GB disk and >= 8 GB RAM,
   "more than 16 GB highly recommended", "64 GB is not excessive" [tree: docs/windows_build_instructions.md]).
2. **Primary: rent one Windows Server VM by the hour** (32 vCPU, 64 GB RAM, 300 GB NVMe/SSD), run
   `scripts\sync.ps1`, `apply-patches.ps1`, `build.ps1`, `package.ps1` once (about 3-5 h wall time, UNVERIFIED), download the zip, and
   **stop (not delete) the VM or snapshot the disk**. The next Chromium point release is then an *incremental* build.
   Cost for ONE full build about 12-16 USD on-demand, about 5-8 USD on spot; incremental rebuild 1.5-5 USD (section 6; ESTIMATES, nobody ran it).
3. **Automation / fallback: `.github/workflows/build-engine.yml`.** It works on a *self-hosted runner installed on that same VM*
   (`runner=["self-hosted","windows","x64"]`, `stage_limit_minutes=1440`: one stage) or on GitHub-hosted runners in up to 8
   chained stages. Hosted 4 vCPU runners need roughly 12-20 h = 4-6 stages (UNVERIFIED) and a state artifact of tens of GB
   (UNVERIFIED that GitHub accepts it); on a private repo with the Free plan the artifact quota is 500 MB [gh], so staged
   hosted builds are only realistic in a **public** repo, which has the codec-distribution problem of section 9.
4. Secrets: none. Permissions: `contents: read`; the final job adds `actions: write` with the built-in `GITHUB_TOKEN` to delete
   intermediate artifacts. The Widevine CDM never touches CI.

## 1. What this exact tag requires (Windows x64)

| Item | Value | Source |
|---|---|---|
| Version | `159.0.8154.59` (MAJOR=159 MINOR=0 BUILD=8154 PATCH=59), commit `feb46ee808abee961e9321277b70b55697d3f8ad` | [tree] chrome/VERSION, `git rev-parse HEAD` of the reference clone |
| Visual Studio | **2026 (>= 18.0.0)**, workload "Desktop development with C++" + sub-component "MFC/ATL support" (`Microsoft.VisualStudio.Workload.NativeDesktop`, `Microsoft.VisualStudio.Component.VC.ATLMFC`) | [tree] docs/windows_build_instructions.md |
| VS fallback | `MSVS_VERSIONS` = 2026 (18.0), 2022 (17.0), 2019, 2017; toolset dirs `VC145`/`VC143`/`VC142`/`VC141`. With `DEPOT_TOOLS_WIN_TOOLCHAIN=0` the first installed one wins. VS 2022 is accepted by the script; the official doc only names 2026 -> **a 2022 build is UNVERIFIED** | [tree] build/vs_toolchain.py:69-84, 241-263 |
| Windows SDK | **10.0.28000.0** (doc: "10.0.28000.2270"), hard requirement: `#error Windows 10.0.28000.0 SDK or higher required` | [tree] build/vs_toolchain.py:63, build/toolchain/win/setup_toolchain.py:24, base/win/windows_version.cc:31 |
| SDK Debugging Tools | 10.0.26100.3323 or higher (large-page PDBs) - install the "Debugging Tools for Windows" feature. Hard requirement of the build: `build/vs_toolchain.py` `_CopyDebugger()` raises when `<SDK>\Debuggers\x64\dbghelp.dll` is missing (`build.ps1` checks it) | [tree] docs/windows_build_instructions.md, build/vs_toolchain.py:474-520 |
| Googler packaged toolchain | hash `3bfcb536c8` (VS 2026 + SDK 28000) - only for `DEPOT_TOOLS_WIN_TOOLCHAIN=1`, which external users cannot download. We always use `=0` | [tree] build/vs_toolchain.py:62 |
| Host | Windows 10 or newer, NTFS (FAT32 impossible: pack files > 4 GB), path without spaces, long paths on | [tree] docs |
| depot_tools | pinned by DEPS to `c4cdaeebba9b9ed92d041997317ffdbd042158ac` (sync.ps1 checks that out, runs `bootstrap\win_tools.bat` ONCE because `gclient.bat` skips the bootstrap when `DEPOT_TOOLS_UPDATE=0`, then sets `DEPOT_TOOLS_UPDATE=0`) | [tree] DEPS:2229; [dep] depot_tools gclient.bat, update_depot_tools.bat, bootstrap/win_tools.bat, python-bin/python3.bat @ `c4cdaeeb` |
| Python | depot_tools bootstraps its own CIPD CPython (3.11.8.chromium.35, [dep] depot_tools bootstrap/manifest.txt @ `c4cdaeeb`) into `depot_tools\bootstrap-*_bin` and writes `python3.bat`; the build uses `//third_party/cpython3/host` (3.11.9.chromium.38, DEPS:288 `cpython3_version`, DEPS:2371; `.gn` `script_executable`). Do not rely on a system python; App Execution Aliases for python must be off; `where python3` must show depot_tools\python3.bat first | [tree] DEPS:288, .gn, docs/windows_build_instructions.md; [dep] depot_tools |
| Compiler | clang `llvmorg-24-init-17044-gc3223914` (sub-revision 1), `clang_version = "24"`; downloaded by gclient as a GCS object into `src/third_party/llvm-build/Release+Asserts` - **no clang install needed** | [tree] tools/clang/scripts/update.py:43-47, build/toolchain/toolchain.gni:44, DEPS:927 |
| Rust | prebuilt `rust-toolchain-96a18bf5...-llvmorg-24-init-17044-gc3223914` (Win object) into `src/third_party/rust-toolchain`, plus `llvm-libclang` package; `enable_rust = build_with_chromium`; `rust_bindgen_root = //third_party/rust-toolchain` - **no rustup needed** | [tree] DEPS:1103-1135, 1140, build/config/rust.gni:34,65 |
| gn / ninja / siso | CIPD deps `src/buildtools/win` (gn), `src/third_party/ninja`, `src/third_party/siso/cipd` | [tree] DEPS:1199, 2783, 2793 |
| Node | `src/third_party/node/win` (GCS) - downloaded by gclient | [tree] DEPS:883 |
| Git | system git on PATH (depot_tools "will soon stop bundling git") | [tree] docs |

The owner's PC has Visual Studio under `C:\Program Files\Microsoft Visual Studio\18\` (= VS 2026, matches). Whether SDK 28000
and its Debugging Tools are installed there is unknown; `scripts\install-winsdk.ps1` installs them (admin).

## 2. What changed since 2025 (for people who remember the old flow)

* **Siso is the default build tool.** `use_siso` defaults to true when `//build/config/siso/.sisoenv` exists (hook `configure_siso`)
  and no `.ninja_deps` is present [tree: build/toolchain/siso.gni:7-20]. `autoninja` dispatches to siso or ninja by that arg.
  Our `args.gn` sets `use_siso = false` (plain ninja, same as ungoogled-chromium-windows CI [ugc: build.py:357-365]) to avoid a
  second moving part. Siso also works locally; try it after the first successful build.
* **reclient is deprecated**, remote execution goes through Siso: `use_remoteexec` asserts `use_siso`; `rbe_cfg_dir` -> `reclient_cfg_dir`
  [tree: build/toolchain/rbe.gni:8-40]. The doc says "Siso's remote execution with rbe-chromium-untrusted does not support Windows builds"
  for external contributors -> **no remote cache/execution for us**. `cc_wrapper = "sccache"` is the documented local alternative (not used).
* **VS 2026 + SDK 10.0.28000** replaced VS 2022 + 22621/26100 (section 1).
* **Rust is part of the Chrome build** (`enable_rust = build_with_chromium`) and comes as a DEPS `gcs` dependency, as does clang (DEPS `dep_type: 'gcs'`).
  There is no separate "update clang" step any more: `gclient sync` + hooks does it. (Note: `tools/rust/update_rust.py` does not exist at this tag.)
* **DEPS repos are git submodules/gitlinks of src** (DEPS:583 "git submodules should be accepted"): `v8/`, `third_party/ffmpeg`, skia, dawn, angle are
  not in a plain `git clone` of src without `gclient sync`. Consequence for verification: GN args declared in those repos (`ffmpeg_branding`,
  `v8_symbol_level`) were verified on googlesource at the pinned revisions (ffmpeg `50888952b939`, v8 `f2f87d7723b0`).
* `fetch --git-cache` and `--no-history` exist to make the 10+ GB checkout faster [tree: docs].

## 3. GN arguments (scripts/args.gn) - each name grep-verified at this tag

| Arg | Value | Declared at |
|---|---|---|
| target_cpu | "x64" | build/config/BUILDCONFIG.gn:59 |
| is_debug / is_official_build / is_component_build | false / false / false | BUILDCONFIG.gn:160 / :136 / :171 |
| symbol_level | 0 (the default for a non-official Windows release is 2: `default_symbol_level` branch at compiler.gni:145-150) | build/config/compiler/compiler.gni:161 |
| blink_symbol_level | 0 | third_party/blink/renderer/config.gni:40 |
| v8_symbol_level | 0 | [dep] v8/gni/v8.gni:108 |
| chrome_pgo_phase | 0 | build/config/compiler/pgo/pgo.gni:26 |
| use_thin_lto | false (default is false when not official; explicit for clarity) | compiler.gni:90 |
| dcheck_always_on / treat_warnings_as_errors | false / false | build/config/dcheck_always_on.gni:25 / compiler.gni:169 |
| use_siso | false | build/toolchain/siso.gni:20 |
| proprietary_codecs / ffmpeg_branding | true / "Chrome" | build/config/features.gni:31 / [dep] third_party/ffmpeg/ffmpeg_options.gni:24 |
| enable_widevine | true (default only for Chrome-branded builds) | third_party/widevine/cdm/widevine.gni:14 |
| google_api_key / google_default_client_id / google_default_client_secret | "no" (any value but the dummy token counts as "keys configured": `HasAPIKeyConfigured()` is `api_key_ != "dummytoken"`, google_apis/api_key_cache.cc:341, and chrome/browser/ui/startup/infobar_utils.cc:256 shows the "Google API keys are missing" infobar only when it is false [tree]. A key "no" cannot authenticate to Google; it does not stop requests from being sent. `HasOAuthClientConfigured()` stays false, which matters for browser sign-in/sync only) | google_apis/BUILD.gn:25,28,31 |
| disable_fieldtrial_testing_config | true (default builds ship the test field-trial config) | components/variations/service/BUILD.gn:14 |
| enable_reporting | false | net/features.gni:36 |

**Dropped because they do not exist at this tag:** `enable_nacl` (no `declare_args` member anywhere in .gni/BUILD.gn I searched; NaCl is gone). A
GN arg that is not declared makes `gn gen --fail-on-unused-args` fail, which build.ps1 uses on purpose.
**Considered and not set:** `is_clang` (default true on Windows), `enable_swiftshader` (keep software WebGL fallback), `safe_browsing_mode`
(components/safe_browsing/buildflags.gni:23, optional), `rust_crubit_root`/`v8_metagen_libclang_*` (only needed when assembling your own toolchain from a
tarball; ungoogled-chromium-windows sets them, the gclient flow does not [dep: v8/gni/v8.gni:49-57 "platforms that have no prebuilt llvm-libclang package (ppc64, s390x)"]).
**Risk:** `enable_reporting = false` is requested by the project but is an unusual combination on desktop (default `use_blink`, net/features.gni:36). Read in the tree
(git grep over services/network, net, content/browser, chrome/browser/net): every production use of `ENABLE_REPORTING` in `services/network/network_context.{cc,h}`,
`content/browser/devtools/protocol/network_handler.{cc,h}`, `chrome/browser/net/profile_network_context_service.cc:1443`, `services/network/public/cpp/parsed_headers.cc:139`
and the `if (enable_reporting)` blocks of net/BUILD.gn, chrome/browser/net/BUILD.gn, services/network/public/mojom/BUILD.gn:2051 sits inside `#if BUILDFLAG(ENABLE_REPORTING)` /
`if (enable_reporting)`. NOT checked: the rest of chrome/, components/, extensions/, third_party/blink. If `//net`, `//content` or `//chrome` fail to compile around
`ENABLE_REPORTING`, remove that line first.

**Legal combination (asserts read at this tag):** `enable_widevine=true` without Chrome branding is allowed (widevine.gni:9-14 (component installer: widevine.gni:42; missing signing cert ignored: :68); the only assert, third_party/widevine/cdm/BUILD.gn:15,
concerns `bundle_widevine_cdm`, false here); `proprietary_codecs` has no assert against `is_chrome_branded=false` (media/media_options.gni:185-215 assert only that features need
`proprietary_codecs`); `ffmpeg_branding` must be "Chromium" or "Chrome" ([dep] ffmpeg_options.gni:51); `is_official_build=false` with `is_debug=false` is legal (BUILDCONFIG.gn:175 forbids only official+debug).
`.gn` `default_args` sets `clang_unsafe_buffers_paths`, so `clang_use_unsafe_buffers_plugin` is true: `enable_precompiled_headers` is FALSE (pch.gni:18-20, clang/BUILD.gn:135-138).
**Which plugin diagnostics stop the build with `treat_warnings_as_errors=false` (corrected in review 3; review 2 and the review brief said "all of them"):** on Windows `/WX` is added only by
`config("treat_warnings_as_errors")` (build/config/compiler/BUILD.gn:1825-1829, applied at :2288/:2332). The **raw_ptr plugin is always a hard error** (raw pointer / `raw_ref` / `base::span`
class FIELDS, bad casts, raw_ptr to stack-allocated types: tools/clang/raw_ptr_plugin/FindBadRawPtrPatterns.cpp:47,138,179,221,305,357,361 use `DiagnosticsEngine::Error`; on because
`clang_use_chrome_plugins` defaults to true, build/config/clang/clang.gni:66, and `_raw_ptr_plugin_default` holds for non-official builds, clang.gni:53-59, plugin arguments clang/BUILD.gn:51-101).
The **unsafe-buffers** plugin (tools/clang/plugins/UnsafeBuffersPlugin.cpp:335-343), the **chromium-style** checks (tools/clang/plugins/ChromeClassTester.cpp:166-168) and the **Oilpan/blink GC**
plugin (tools/clang/blink_gc_plugin/DiagnosticsReporter.cpp:449-450) report `getWarningsAsErrors() ? Error : Warning`, i.e. only WARNINGS in this configuration (they print, and would fail a
`treat_warnings_as_errors=true` build). Patch authors must therefore make raw-pointer/`base::span` class fields compile-clean first; the other three are cleanup, not first-build blockers.

## 4. Where the source comes from

| Path | How | Pros | Cons |
|---|---|---|---|
| **A. gclient (what the scripts do)** | `scripts\sync.ps1`: pinned depot_tools, shallow `git clone --branch <tag>` of src, `.gclient` with `managed: False`, `gclient sync --nohooks --no-history -D`, `gclient runhooks` | exactly what Google documents; every toolchain piece (clang, rust, gn, ninja, node, ...) comes with correct hashes from DEPS; `git apply --3way` works (real git repo) | 1-2 h and about 30-40 GB download/disk (UNVERIFIED); the `managed:False` + shallow tag combination is our construction (gclient's unmanaged handling was read, section 8.5) -> not run; fallback: `fetch --nohooks --no-history chromium` then `git checkout <tag>` then `gclient sync -D --no-history` |
| B. Official tarball + toolchain pieces (what ungoogled-chromium-windows does) | `chromium-<ver>.tar.xz` from the Chromium release bucket, then a `downloads.ini` list of clang, rust x64, nodejs, ninja, gn bootstrap, esbuild, typescript, directx-headers, webauthn, ... and `pip install clang` for V8 metagen [ugc: build.py, downloads.ini] | small download (xz ~1.5 GB, UNVERIFIED), no `.git` | you re-implement what DEPS does and must keep ~20 hashes current; it also builds bindgen and Crubit with cargo [ugc: build.py:326-355]; no git history -> no `--3way` |

Choice: **A**. B only if A's DEPS sync turns out to be impractical on the chosen machine.

## 5. How ungoogled-chromium-windows fits the 6-hour limit (primary source) and what we copy

[ugc] `.github/workflows/reusable-build.yml`: **16 chained jobs** `build-1..build-16` on `windows-2022`; `build-N` has `needs: build-(N-1)`
and receives `finished` from the previous stage; a final `complete` job fails if stage 16 did not finish. Each job runs the composite action
`.github/actions/stage` (node24 `index.js`): `python build.py --ci -j 2` (`-j 2` as given there); `build.py` runs ninja with a **4.5 h timeout**
(`_run_build_process_timeout(..., timeout=4.5*60*60)`); on timeout (exit 124) the action runs `7z a -tzip artifacts.zip build\src -mx=3`
and uploads it with `retentionDays: 4, compressionLevel: 0`; the next stage downloads and unpacks it, and ninja resumes (incremental). When the
build ends it uploads the `ungoogled-chromium*` packages. Before building it installs **Windows SDK 10.0.28000.0** with `winsdksetup.exe /features OptionId.DesktopCPPx64
OptionId.DesktopCPPx86 OptionId.DesktopCPPArm64 OptionId.WindowsDesktopDebuggers OptionId.UWPCPP OptionId.SigningTools` [ugc: .github/actions/prepare/action.yml].
That is existence proof that a full official-flags build fits into at most 16 x 4.5 h = 72 h of 4 vCPU time on a public runner; it does **not** tell how many
stages are actually used (UNVERIFIED).

Ours is the same pattern, simpler: `build-engine.yml` = 8 chained reusable calls of `build-stage.yml` (YAML cannot loop jobs); each stage
runs `scripts\ci-stage.ps1`, which stops ninja at `limit - 60 min` (60 min reserved for 7z + upload), packs everything except `.git` and `depot_tools`
into 1 GB volumes (`7z -mx=1`) and uploads them as `bb-state-N`. Stage N+1 downloads, unpacks, re-clones only depot_tools and resumes. If the build finishes,
`package.ps1 -NoWidevine` produces the zip, which is the ONLY non-intermediate artifact (`bbchromium-win-x64`). The `finish` job deletes `bb-state-*`.
Not copied: their `-j 2` (we use `min(CPU, RAM/1.6)`), their domain-substitution/patch set, their Rust/Crubit assembly.

## 6. Resource numbers and cost (ESTIMATES unless marked)

Official requirement [tree: docs]: >= 8 GB RAM (16+ recommended), >= 100 GB free disk. For our configuration (release, no LTO, no PGO, symbol_level=0, non-component):

| Resource | Estimate (UNVERIFIED) |
|---|---|
| Disk, no-history checkout incl. DEPS | 30-40 GB |
| Disk, `out\bb` | 25-40 GB |
| Disk total with headroom | **>= 120 GB free** (CI preflight demands 120) |
| RAM per compile job | about 1.5 GB (UNVERIFIED); Chromium's own default budget for a Windows link without LTO is 10 GB per link (build/toolchain/concurrent_links.gni:68-69 [tree]) -> 16 GB RAM can run only about 4-8 compiles and 1 link; 64 GB is comfortable |
| Wall time, 32 vCPU / 64 GB | 2-3 h build + 1-1.5 h sync = **3-5 h** |
| Wall time, 16 vCPU | 4-6 h build |
| Wall time, 4 vCPU hosted runner | 12-20 h = **4-6 stages** |
| Incremental rebuild after a blink-only patch change | 15-60 min on 32 vCPU (relinks chrome.dll); after a point-release DEPS bump 1-2.5 h |

Prices: GitHub per-minute [gh: billing/reference/actions-runner-pricing]: Windows 2-core 0.010, **4-core 0.022, 8-core 0.042, 16-core 0.082, 32-core 0.162, 64-core 0.322 USD/min**;
"larger runners are not free for public repositories"; usage rounded up per job minute. Standard hosted runners in public repos: 4 vCPU / 16 GB / "14 GB SSD" (private: 2 vCPU / 8 GB) [gh: github-hosted-runners].
AWS c7a.8xlarge (32 vCPU, 64 GiB): on-demand 1.642 USD/h and spot 0.642 USD/h for the base price [instances.vantage.sh summary]; the Windows licence surcharge
was not shown -> I assume about +1.5 USD/h (about 0.046 USD per vCPU-hour, from memory of public EC2 price pairs) => about **3.1 USD/h Windows on-demand (UNVERIFIED)**.

| Option | ONE full build | Incremental rebuild | Notes |
|---|---|---|---|
| Rented Windows VM, 32 vCPU (AWS/Azure/other) | 4-5 h x about 3.1 = **12-16 USD** (spot about 5-8) | 0.5-1.5 h = 1.5-5 USD + disk 200-300 GB about 15-25 USD/month while kept (UNVERIFIED) | best control, one stage, no artifact limits |
| Self-hosted runner on that VM | same + 0 | same | lets `build-engine.yml` drive it; set `stage_limit_minutes` 1440 |
| GitHub larger runner, Windows 32-core | about 4.5 h x 60 x 0.162 = **about 44 USD** | needs a persisted state artifact per release -> about 15-40 USD | needs a paid plan for larger runners (UNVERIFIED) and artifact quota |
| GitHub larger runner, Windows 16-core | about 7 h x 60 x 0.082 = about 34 USD (2 stages) | similar | |
| GitHub hosted standard, public repo | **0 USD** (free for public repos, general GitHub policy - not stated on the pages I read) | same, 4-6 stages every release | 14 GB listed SSD vs. need of 120 GB: the C: free space of the images is **not documented** on the pages I read (UNVERIFIED; ungoogled builds under `C:\` on `windows-2022`, so C: must be large) |
| GitHub hosted standard, private repo | 2 vCPU/8 GB: 12-20 h x 2 = 25-40 h = about 15-24 USD at 0.010/min **but** artifact quota 500 MB (Free plan) [gh: limits] kills the state hand-off | - | not viable |
| The owner's PC | impossible (34 GB disk, 7.6 GB RAM) | | |

Actions limits [gh: actions/reference/limits]: job 6 h; workflow run 35 days; matrix 256 jobs; **cache 10 GB per repository** (the tree is 30+ GB, so
`actions/cache` cannot hold it; hence artifacts); artifact storage by plan 500 MB Free / 1 GB Pro / 2 GB Team / 50 GB Enterprise Cloud.

## 7. How to run

### 7.1 On a rented VM (recommended)
```powershell
# one-time on the VM (admin PowerShell): Git for Windows, 7-Zip, Visual Studio 2026 Build Tools/Community with
#   Microsoft.VisualStudio.Workload.NativeDesktop + Microsoft.VisualStudio.Component.VC.ATLMFC (--includeRecommended)
git config --global core.autocrlf false            # BEFORE cloning anything: Git for Windows defaults to autocrlf=true (CRLF breaks every patch)
git clone <your engine repo> C:\engine ; cd C:\engine
.\scripts\install-winsdk.ps1                       # SDK 10.0.28000.0 + Debugging Tools
.\scripts\sync.ps1 -Root C:\cr -Tag 159.0.8154.59  # depot_tools + shallow src + DEPS + hooks (1-2 h)
.\scripts\apply-patches.ps1 -Src C:\cr\src         # copies files\, applies patches\series (idempotent)
.\scripts\build.ps1 -Src C:\cr\src -KeepGoing 0     # gn gen + autoninja chrome   (-Jobs N, -ConcurrentLinks 1 if RAM is tight)
.\scripts\package.ps1 -Src C:\cr\src               # dist\bbchromium-159.0.8154.59-win-x64[-LOCAL-widevine].zip
```
**Line endings of the engine repo itself (review 3):** Git for Windows ships `core.autocrlf=true` in its system config (read here: `C:\Program Files\Git\etc\gitconfig`; the GitHub hosted
runner image script passes no line-ending option to the Git installer and only adds `safe.directory` [gh: actions/runner-images Install-Git.ps1], so the installer default should apply there too
- UNVERIFIED by a real run), so a plain `git clone` / `actions/checkout` of the engine repo turns `patches\*.patch` and `files\**` into CRLF.
A CRLF patch does not apply to the LF Chromium tree (reproduced: 13/13 `git apply --check` fail with "patch does not apply", also with `--3way`). `apply-patches.ps1` now applies every
patch from an LF copy and copies `files\` with LF endings (it prints a note when it had to), but keep the repo clean anyway: commit a `.gitattributes` with `* text=auto eol=lf` (and
`*.ps1 text eol=crlf` if you want CRLF scripts) at the repo root, or set `core.autocrlf=false` before cloning as above.
If PowerShell refuses to run the scripts (execution policy `Restricted` on a client Windows; Windows Server defaults to `RemoteSigned`), start them with `powershell -ExecutionPolicy Bypass -File .\scripts\x.ps1`.
Exclude `C:\cr` from Windows Defender (docs: Defender is the usual cause of slow builds). Lowering `-Jobs` is the answer to swapping/OOM. **First build of the (never compiled) patches: keep `-KeepGoing 0`** (ninja `-k 0`): ninja then does not stop at the first failing
compile but builds everything that does not depend on a failed step and lists ALL failing translation units in one run (the next fix round then covers every error, not one). Without it
the default `-k 1` stops after the first failure. The exit code is non-zero if anything failed; the CI stages do not pass it.
Run the scripts from a normal PowerShell prompt (`.\scripts\x.ps1`) or with `powershell -File`; both work in review 2 (before it, `-File` on Windows PowerShell 5.1 died in
`apply-patches.ps1`/`build.ps1`/`package.ps1` because `$PSScriptRoot` is empty inside `param()` defaults). `build.ps1 -ProprietaryCodecs` takes `false`/`0`/`$false` (string).
`sync.ps1` needs Git for Windows on PATH, network access to chromium.googlesource.com, chrome-infra-packages.appspot.com (CIPD) and storage.googleapis.com (GCS deps), and runs
gclient through cmd.exe as the official doc requires.

### 7.2 In GitHub Actions
```
gh workflow run build-engine.yml -f chromium_tag=159.0.8154.59 -f runner=windows-2025-vs2026 -f stage_limit_minutes=355 -f proprietary_codecs=true
gh workflow run build-engine.yml -f runner='["self-hosted","windows","x64"]' -f stage_limit_minutes=1440   # self-hosted VM
```
Runner label `windows-2025-vs2026` exists today [runner-images README, checked 2026-12-14; image 20261207.335] and its image carries "Visual Studio Enterprise 2026 18.12.x" with
`Microsoft.VisualStudio.Component.VC.ATLMFC` at `C:\Program Files\Microsoft Visual Studio\18\Enterprise`, Windows SDK 10.0.26100.0 only, Python 3.12.10, 7-Zip, Git 2.56, PowerShell 7.6
[runner-images Windows2025-VS2026-Readme] -> the SDK step installs 28000 (about 10 min, estimate). **But** runner-images issue #15373 (opened 2026-11-20) announces that the
`windows-2025-vs2026` label begins deprecation on 2026-12-01 and tells users to move to `windows-latest` / `windows-2025`; the current `windows-2025` readme
(Windows2025-Readme.md, image 20261129.346.1) lists only Visual Studio Enterprise 2022 17.14, and the announcement says those labels move to Visual Studio 2027, which
`build/vs_toolchain.py` (MSVS_VERSIONS 2026, 2022, 2019, 2017) does not know. Also from 2026-11-30 the hosted `D:` drive is ReFS (issue #15315); the preflight accepts NTFS drives only.
Consequence: expect the hosted path to break at any time; the rented VM / self-hosted runner (7.1) is the dependable route. Action majors (GitHub API, 2026-12-14): checkout v7.0.1,
upload-artifact v7.0.2, download-artifact v8.0.2 (all node24; a self-hosted runner needs >= 2.327.1).
The self-hosted runner needs `pwsh` (PowerShell 7), 7-Zip, git, and the VS workload. Download the zip from the run's `bbchromium-win-x64` artifact.

## 8. First-build checklist and known unknowns

1. `gn gen` with `--fail-on-unused-args` is the first gate: a typo/removed arg fails in seconds. Then `autoninja` fails fast if the SDK/VS check fails.
2. Packaging allow-list (`package.ps1`), aligned in review 2 with `chrome/installer/mini_installer/chrome.release` (the installer's own file list): the script aborts if
   `chrome.exe, chrome.dll, chrome_elf.dll, <version>.manifest, libEGL.dll, libGLESv2.dll, resources.pak, chrome_100_percent.pak, icudtl.dat, v8_context_snapshot.bin, locales\en-US.pak`
   are missing (the version manifest is the side-by-side assembly chrome.exe depends on, chrome/app/version_assembly/BUILD.gn; the CI stages pass `-AllowMissing`, which downgrades a missing entry other than chrome.exe/chrome.dll to a warning plus `missing_required=` in BUILD-INFO.txt, because on a hosted runner a failed packaging step would discard the whole state), warns for the other chrome.release names that are absent,
   and prints the top-level files it did **not** package. Still UNVERIFIED: which of them the build really emits. Start the unzipped browser once; a missing DLL shows up immediately.
3. **Widevine on Windows is not "copy and done".** `DIR_BUNDLED_WIDEVINE_CDM` = `<component dir>\WidevineCdm` [tree: chrome/common/chrome_paths.cc:312-317; folder name
   third_party/widevine/cdm/widevine_cdm_common.h:22], but `chrome/common/media/cdm_registration.cc` says that on Windows/Mac "CDM registration is handled by Component Update".
   Whether a CDM copied from Chrome is picked up without the component updater contacting Google is UNVERIFIED and conflicts with ENGINE.md section 0 (no phone-home). Test:
   `navigator.requestMediaKeySystemAccess('com.widevine.alpha', ...)`. YouTube Studio and ordinary YouTube playback do not need Widevine (research/02-engines.md).
4. Without API keys Chromium may show a "Google API keys are missing" infobar and disable sync-ish features: UNVERIFIED at this tag; the usual mitigation is the env vars
   `GOOGLE_API_KEY=no GOOGLE_DEFAULT_CLIENT_ID=no GOOGLE_DEFAULT_CLIENT_SECRET=no` set by the launcher (the Rust manager), or `--test-type` (not recommended).
5. `gclient sync` with `managed: False` plus a shallow tag clone: the pinned depot_tools never touches an unmanaged solution (gclient_scm.py "unmanaged solution; skipping"), so the patches
   survive `gclient sync --force --reset`; DEPS has `git_dependencies = 'SYNC'` (DEPS:37), gclient then reads the gitlinks of the tag, which a depth-1 clone has. Still UNVERIFIED end to
   end (nobody ran it; fallback in section 4). `git apply --3way` needs the pre-image blobs: present for the checked-out commit.
6. State artifact size/limits (section 6) are UNVERIFIED in practice. The action majors exist (checkout v7, upload-artifact v7, download-artifact v8: GitHub API on 2026-12-14); see 7.2 for the runner label deprecation.
7. `enable_precompiled_headers` is OFF in this configuration (the unsafe-buffers plugin is on, see section 3): no PCH disk/time effect, and a full build is slower than a PCH build (estimate).
8. `enable_reporting=false` (section 3).

## 9. Legal / distribution notes (not legal advice)

* `proprietary_codecs=true` + `ffmpeg_branding="Chrome"` builds H.264/AAC decoders. Using them privately is the project's stated intent (ENGINE.md section 5). **Handing the binary to
  others (a public GitHub artifact is downloadable by every logged-in GitHub user) is distribution** and can need patent licences. Use a private repo/VM, or build with `-ProprietaryCodecs $false`
  (workflow input `proprietary_codecs=false`).
* The Widevine CDM is not redistributable (`third_party/widevine` licence; widevine.gni comment "see //src/third_party/widevine/LICENSE"). `package.ps1` copies it only on the user's PC from the user's own Chrome,
  names that zip `...-LOCAL-widevine.zip`, adds a warning file, and `dist\.gitignore` is `*`. The CI path uses `-NoWidevine` and re-opens the zip to prove no `WidevineCdm` entry exists.
* The build is not Chrome-branded (`is_chrome_branded` stays false, build/config/chrome_build.gni:12): it is "Chromium"; do not call it Chrome.
