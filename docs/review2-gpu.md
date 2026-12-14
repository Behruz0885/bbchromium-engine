# review2-gpu: adversarial compile-and-runtime review of 20-webgl, 21-webgpu, bb_webgl_identity.{h,cc}

Reviewer group "gpu". Tag 159.0.8154.59. Nobody compiled Chromium. Every statement is one of: "symbol verified at <file:line>",
"signature verified", "executed" (a stand-alone harness, see section 6), or UNVERIFIED because <reason>. The words "it compiles"
are not used for the Chromium integration.

Result in one line: no compile / link / gn / dep-rule / plugin / crash defect found in the owned files; NO source file was
changed (patches 20 and 21 and bb_webgl_identity.{h,cc} are byte-identical to the input). Behaviour limits and open
questions are listed in sections 4 and 5. The whole series (13 patches, series order) was re-proved to apply (section 7).

## 1. Evidence base

Line numbers of webgl_rendering_context_base.cc, webgl2_rendering_context_base.cc and gpu_adapter.cc refer to the worktree with 20-webgl and 21-webgpu applied; line numbers of every other tag file are the tag's.

* Chromium tree: own sparse worktree wt-r-gpu of the tag (removed at the end). 20-webgl + 21-webgpu applied on top, files/ copied.
* ANGLE (DEPS repo): DEPS line 333 `angle_revision` = 2ec7b6db14f29fe82a4e69f8037811717b9cd92f. Headers fetched as text from
  https://chromium.googlesource.com/angle/angle/+/2ec7b6db14f29fe82a4e69f8037811717b9cd92f/include/{GLES2/gl2.h,GLES2/gl2ext.h,
  GLES2/gl2ext_angle.h,GLES2/gl2platform.h,GLES3/gl3.h,GLES3/gl3platform.h,KHR/khrplatform.h} and
  .../+/<rev>/src/libGLESv2.gni, .../BUILD.gn (GN header registration).
* Single files from the tag via `git show HEAD:<path>`: base/containers/span.h, gpu/command_buffer/client/gles2_implementation.cc,
  build/config/unsafe_buffers_paths.txt, third_party/blink/renderer/platform/runtime_enabled_features.json5.

## 2. Verified by reading the declaration (prior reviews had these as UNVERIFIED)

### 2.1 GL constants (the open item of patch-review.md section 3 risk 2 and patch-gpu.md "ANGLE headers could NOT be read")
All 47 distinct GL_* names used in bb_webgl_identity.cc (48 matches of the regex minus the literal prefix "GL_" in a comment) are
`#define`d at the pinned ANGLE revision, with the values the WebGL code expects:
* gl3.h: all WebGL2-only names (MAX_3D_TEXTURE_SIZE 0x8073, MAX_ARRAY_TEXTURE_LAYERS, MAX_COLOR_ATTACHMENTS :823 = 0x8CDF, MAX_DRAW_BUFFERS 0x8824,
  MAX_TEXTURE_LOD_BIAS :685, MAX_ELEMENT_INDEX :973, MAX_SERVER_WAIT_TIMEOUT, MAX_UNIFORM_BLOCK_SIZE, UNIFORM_BUFFER_OFFSET_ALIGNMENT, ...),
  and `typedef khronos_int64_t GLint64;` at gl3.h:50.
* gl2.h and gl3.h: the WebGL1 names (MAX_TEXTURE_SIZE 0x0D33, MAX_VIEWPORT_DIMS, ALIASED_*_RANGE, SUBPIXEL_BITS, GL_RGB, GL_RGBA,
  GL_UNSIGNED_BYTE, GL_NO_ERROR ...).
* gl2ext.h:2314 `#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF` (the only name that is NOT in gl2.h/gl3.h). bb_webgl_identity.cc includes
  gl2ext.h explicitly (line 20), the header includes gl2.h + gl3.h only: correct, the header itself needs none of the _EXT names.
* gl2ext.h:1328/1329 `GL_MAX_COLOR_ATTACHMENTS_EXT 0x8CDF`, `GL_MAX_DRAW_BUFFERS_EXT 0x8824`: equal to GL_MAX_COLOR_ATTACHMENTS /
  GL_MAX_DRAW_BUFFERS, which is why `PinnedInt(pname, ...)` in the two WebGL1 case labels finds the table entry.
* gl2ext.h:4213 includes "gl2ext_angle.h" (same directory, fetched). Including gl2.h + gl2ext.h + gl3.h in one TU is what
  platform/graphics/gpu/webgl_image_conversion.h:10-12 already does.
* GN: `libangle_includes` (src/libGLESv2.gni:237ff) lists include/GLES2/gl2ext.h and include/GLES3/gl3.h; target `//third_party/angle:includes`
  (BUILD.gn:463). modules/webgl already includes GLES2/gl2.h from the same target, so `gn check` reaches it.

### 2.2 Blink / base / Skia-free symbols used by the owned code
* `String::FromUtf8(std::string_view)`: platform/wtf/text/wtf_string.h:97. `blink::String` is the class itself at this tag (wtf_string.h:46,56), no `using WTF::String` needed.
* `WebGLAny(ScriptState*, int | int64_t | float | String | DOMFloat32Array* | DOMInt32Array*)`: bindings/modules/v8/webgl_any.h:15-28; `int64_t` -> `v8::Number` (webgl_any.cc:49-52).
* `base::span`: array ctor `span(element_type (&arr)[N])` (base/containers/span.h:1142), `first(StrictNumeric<size_type>)` :775/:1267, `subspan(StrictNumeric<size_type>)` :821/:1310,
  `subspan(offset,count)` :830/:1319, `operator[]` CHECKs :952/:1463. `kIntParams` (const NamedParam[N]) converts to `span<const NamedParam>`; `GetWebGL*ArrayParameter` already
  use the identical expression `base::span(value).first(length)`.
* `DOMArrayBufferView::ByteSpanMaybeShared() const` -> `base::span<uint8_t>`: core/typed_arrays/dom_array_buffer_view.h:117-123 (works for detached/null backing: empty span).
* `DrawingBuffer::Size()` returns `gfx::Size` by value: platform/graphics/gpu/drawing_buffer.h:202; `ui/gfx/geometry/size.h` is included by webgl_rendering_context_base.cc:174.
* `WebGLImageConversion::PixelStoreParams{alignment,row_length,image_height,skip_pixels,skip_rows,skip_images}` and
  `static GLenum ComputeImageSizeInBytes(GLenum,GLenum,GLsizei,GLsizei,GLsizei,const PixelStoreParams&,unsigned*,unsigned*,unsigned*)`:
  platform/graphics/gpu/webgl_image_conversion.h:113-162, class is `PLATFORM_EXPORT`, member public; implementation webgl_image_conversion.cc:3677-3793.
* `WebGLRenderingContextBase::GetPackPixelStoreParams()` (virtual, .h:1395; WebGL2 override adds ROW_LENGTH/SKIP_PIXELS/SKIP_ROWS, webgl2_rendering_context_base.cc:5903),
  `GLint MaxDrawBuffers()/MaxColorAttachments()` (.h:1869-1870), `read_buffer_of_default_framebuffer_` (.h:945).
* bb_profile.h (binding): `Profile::{seed,webgl,webgpu,canvas}`, `WebGlProfile::{vendor,renderer,params}`, `WebGlParam::{name,values}`, `WebGpuProfile::{vendor,architecture,device,description}`,
  `NoiseProfile::level`, `kSaltWebGl`, `Hash32(uint32_t,uint32_t,uint64_t)`, `GetProfile()` all used with the declared types.
* WebGPU: `GPUAdapter` members `String vendor_, architecture_, device_, description_, driver_` (gpu_adapter.h:81-87); `GPUAdapterInfo` ctor
  (gpu_adapter_info.h:23-35: 5 required args, rest default); `requestAdapterInfo` does NOT exist at this tag (gpu_adapter.idl has only `info`, `features`, `limits`, `requestDevice`);
  `GPUDevice.adapterInfo` (gpu_device.idl:13) is built by the same `CreateAdapterInfoForAdapter()` (gpu_device.cc:196). `device` and `description` in gpu_adapter_info.idl are NOT
  runtime-gated but the constructor only receives them when `WebGPUDeveloperFeaturesEnabled()` (gpu_adapter.cc:157ff of the patched file): stock Chromium returns "" for both, the patch keeps that.
* Include rules: modules/DEPS has `+third_party/blink/public/common`, `+base/containers/span.h`; modules/webgl/DEPS has `+third_party/angle/include`;
  modules/webgpu/DEPS inherits. `bb_profile.h` is listed in `//third_party/blink/public/common:headers` by 01 (visibility `//third_party/blink/*`), the same target that already provides
  `features.h` (BUILD.gn:147) to modules/webgl and `thread_safe_browser_interface_broker_proxy.h` (:295) to modules/webgpu. No new `deps` needed.
* Unsafe buffers: `+third_party/blink/` in build/config/unsafe_buffers_paths.txt:29 (enabled). The owned code only uses `base::span` indexing and range-for, `std::vector::operator[]`, no pointer arithmetic.

### 2.3 Does every pname reach the branch the table assumes? (read in the case labels, both context classes)
| table | pnames | path in webgl_rendering_context_base.cc / webgl2_rendering_context_base.cc | JS type (unchanged) |
|---|---|---|---|
| kIntParams WebGL1 | MAX_TEXTURE_SIZE, MAX_CUBE_MAP_TEXTURE_SIZE, MAX_RENDERBUFFER_SIZE, MAX_VERTEX_ATTRIBS, MAX_VERTEX_UNIFORM_VECTORS, MAX_VARYING_VECTORS, MAX_FRAGMENT_UNIFORM_VECTORS, MAX_COMBINED_TEXTURE_IMAGE_UNITS, MAX_VERTEX_TEXTURE_IMAGE_UNITS, MAX_TEXTURE_IMAGE_UNITS, SUBPIXEL_BITS | base getParameter -> `GetIntParameter` (case labels at .cc:4232-4326 of the patched file); WebGL2 falls through `default:` (webgl2 .cc:5052) | number |
| kIntParams WebGL2 | MAX_3D_TEXTURE_SIZE ... UNIFORM_BUFFER_OFFSET_ALIGNMENT (24 names) | WebGL2 getParameter -> `GetIntParameter` (webgl2 .cc:4864-4969 of the patched file) | number |
| MAX_COLOR_ATTACHMENTS / MAX_DRAW_BUFFERS | WebGL2 -> `GetIntParameter` (hooked via kIntParams); WebGL1+WEBGL_draw_buffers -> `WebGLAny(MaxColorAttachments())` case labels `_EXT` (patched with `PinnedInt`) | number |
| kInt64Params (5) | MAX_COMBINED_FRAGMENT/VERTEX_UNIFORM_COMPONENTS, MAX_ELEMENT_INDEX, MAX_SERVER_WAIT_TIMEOUT, MAX_UNIFORM_BLOCK_SIZE | `WebGL2RenderingContextBase::GetInt64Parameter` (the derived function hides the dead base one, called at webgl2 .cc:4873-4907) | number (v8::Number) |
| kFloatParams | MAX_TEXTURE_LOD_BIAS (WebGL2 case), MAX_TEXTURE_MAX_ANISOTROPY_EXT (base case after `ExtensionEnabled(kEXTTextureFilterAnisotropicName)`) | `GetFloatParameter` | number |
| kIntArrayParams | MAX_VIEWPORT_DIMS | `GetWebGLIntArrayParameter`, length 2 | Int32Array |
| kFloatArrayParams | ALIASED_LINE_WIDTH_RANGE, ALIASED_POINT_SIZE_RANGE | `GetWebGLFloatArrayParameter`, length 2 | Float32Array |
All 23 names that `docs/gpu-table.json` / bb-fingerprint emit are in the tables. A WebGL2-only name on a WebGL1 context still takes the original INVALID_ENUM path
(the hooks sit after the validity checks and after `isContextLost()`), so `loseContext()` / context loss is not affected: lost context -> `getParameter` returns null before any hook.
UNMASKED_*: both case labels are inside the original `ExtensionEnabled(kWebGLDebugRendererInfoName)` branch (original INVALID_ENUM error kept); WebGL2 reaches them through `default:` -> base.
`getParameter(VENDOR/RENDERER)` stay "WebKit"/"WebKit WebGL" (constants, no GPU data).

### 2.4 readPixels geometry against the real client implementation
gpu/command_buffer/client/gles2_implementation.cc:4641-4825 (tag): synchronous (`WaitForCmd`, :4782) so the bytes are final when the hook runs; rejects
`pack_skip_pixels + width > (row_length ? row_length : width)` with INVALID_OPERATION (:4660) so row_length < width never reaches a write; `dest += skip_size` (:4745);
rows `padded_row_size` apart, padding not written, leading/trailing out-of-framebuffer pixels left untouched (:4800-4825). This is exactly the layout `PerturbReadPixels` assumes.
WebGL1 `ValidateReadPixelsFormatAndType` (webgl_rendering_context_base.cc:5332) accepts Uint8Array and Uint8ClampedArray for UNSIGNED_BYTE (both perturbed, byte level);
a DataView is rejected with INVALID_OPERATION before the hook (`GetType()` is kTypeDataView), FLOAT / HALF_FLOAT / packed 16-bit types / GL_ALPHA / WebGL2 formats other than RGB, RGBA
(+UNSIGNED_BYTE) are intentionally not perturbed (`type != GL_UNSIGNED_BYTE` / format switch).

## 3. Executed evidence (harness, section 6)
* bb_webgl_identity.cc compiled unchanged with MSVC 19 (VS 18 Insiders) `/std:c++20 /W4` against the REAL ANGLE headers of the pinned revision (not shims): 0 errors, 0 warnings.
  Shims only for base::span (CHECK-ing, same semantics), WTF::String, WebGLImageConversion declaration, bb_profile Hash32 (the shipped BB-PURE region) and GetProfile.
  The real bodies of `ComputeFormatAndTypeParameters` and `ComputeImageSizeInBytes` were copied verbatim from webgl_image_conversion.cc:3599-3793 (CheckedNumeric shimmed).
* 300,672 layout cases: format RGB/RGBA x PACK_ALIGNMENT 1/2/4/8 x width {1..31} x height {1..16} x ROW_LENGTH {0,3,40} x SKIP_PIXELS {0,3} x SKIP_ROWS {0,2} x x {0,5,-3} x y {0,4,-2}
  x framebuffer {unknown, 20x20, 8x6} x view byte offset {0,7} x alpha {all 255, mixed 0/128/255}, with the write pattern of GLES2Implementation::ReadPixels emulated.
  Result: no span CHECK, only RGB bytes inside written pixels changed, every change is |delta| = 1 on the LSB, alpha and padding and out-of-framebuffer bytes and 64 guard bytes
  after the image never touched, result deterministic and idempotent, sub-rectangle read equals the matching region of the full read, a different seed gives a different result,
  FLOAT / GL_ALPHA / < 16 pixel reads untouched, no-profile case inert. About 2.8 percent of RGB bytes change (documented ~1/32).
* Override* semantics: well formed value applied, 2 values for an int param / non-integral / out of int32 range ignored, wrong span length ignored, unknown name ignored, int64 pname not matched by OverrideInt.

## 4. Findings (nothing in this list required a source change; none is a compile/link/gn error)

| # | class | where | finding | status |
|---|---|---|---|---|
| 1 | behaviour (bypass) | webgl2_rendering_context_base.cc:875-925 `readPixels(..., int64_t offset)` + :425 `getBufferSubData` | WebGL2 `readPixels` into a bound PIXEL_PACK_BUFFER followed by `getBufferSubData(PIXEL_PACK_BUFFER, ...)` hands the unperturbed GPU bytes to script. No hook exists on the getBufferSubData side. | NOT fixed. A fix needs per-WebGLBuffer metadata (rect, format, pack params, fb size) plus a second hook; too much untestable code for a 12-16 USD build. Documented limit (patch-gpu.md "Known gaps"). |
| 2 | behaviour (leak) | webgl_rendering_context_base.cc:769-790 `ExtractWebGLContextCreationError` (used at :828) | The `webglcontextcreationerror` event `statusMessage` contains the real PCI VENDOR/DEVICE id, GL_VENDOR, GL_RENDERER, GL_VERSION when context creation fails (GPU blocklisted, no GPU). | NOT fixed (only on failure; ids cannot be pinned, profile has no field). Open question 3. |
| 3 | behaviour (leak) | gpu_adapter.cc (all of it) | Only vendor/architecture/device/description are pinned. `adapter.limits`, `adapter.features`, `info.subgroupMinSize/subgroupMaxSize`, `isFallbackAdapter`, `GPUDevice.limits/features` stay the real GPU. A profile that claims a different GPU class than the host is detectable here (e.g. Intel 8..32 vs NVIDIA 32..32 subgroup size). | NOT fixable without schema fields (bb_profile.h is binding). Open question 2. |
| 4 | behaviour (leak) | WebGL untouched surfaces | `getShaderPrecisionFormat`, `getSupportedExtensions`, `getExtension` lists, `getInternalformatParameter(SAMPLES)`, pnames not in the tables (MAX_VIEWS_OVR, MAX_CLIP_DISTANCES_ANGLE, ...). On ANGLE/D3D11 FL11 most are identical across GPUs (gpu-table.json READ_THIS_FIRST); MAX_SAMPLES / MAX_VERTEX_UNIFORM_VECTORS are in the table. By design (ENGINE.md section 2). | By design. |
| 5 | behaviour (unhooked path) | modules/webgl/webgl_rendering_context_webgpu_base.cc (own getParameter :1398, readPixels :2053/:4190/:4215) | WebGL implemented on WebGPU has its own implementation, not hooked. `RuntimeEnabled=WebGLOnWebGPU` has no `status:` in runtime_enabled_features.json5:7702 -> disabled unless `--enable-blink-features=WebGLOnWebGPU`. | Inert in the shipped config; never pass that feature flag. |
| 6 | behaviour (page breakage risk) | `PerturbReadPixels`, kMinPerturbedPixels = 16 | Colour-ID GPU picking (deck.gl `pickObjects`, rectangular/radius picks >= 16 px, some CAD/map viewers) decodes object ids from RGB bytes; LSB noise on ~9 percent of pixels can decode to a neighbouring id. 1x1 and 3x3 picks (<16 px) are safe. GPGPU readback of non-image data through RGBA8 FBOs (packed floats) is also perturbed (FBO reads are noised like canvas reads). YouTube playback / MSE / WebAudio / text are not affected (no readPixels on those paths). | NOT changed: the 16 px floor is the binding ENGINE.md rule 5 number. Open question 1. |
| 7 | behaviour (edge) | webgl_rendering_context_base.cc ReadPixelsHelper hook | If the real `ContextGL()->ReadPixels` FAILS with a GL error (read buffer NONE, format/type not valid for the FBO), nothing is written but the hook still perturbs the script's own pre-filled buffer (<= 1 LSB, only if >= 16 px, not for zero-filled RGBA because alpha 0 is skipped). Also: for FBO reads the size is unknown (0x0) so a partially out-of-range RGB read perturbs the unwritten part. Only observable by a script that pre-fills a buffer and provokes an error. | NOT changed (no cheap success signal without a getError round trip). |
| 8 | perf | PerturbReadPixels | One exported `bb::Hash32` call (4 x fmix32) per pixel, no allocation: ~6 ms per 1 Mpixel read, ~50 ms for a 4K full-frame read. Only reads >= 16 px; getParameter hooks are O(table size) = 33 compares, no allocation, `UnmaskedVendor/Renderer` allocate one String per call (rare call). `getParameter` is not on a per-draw path. | Acceptable; if profiling ever shows it, inline a local fmix32 copy of the same function (must stay bit-identical). |
| 9 | nit (docs) | patch-review.md section 3 risk 2, patch-gpu.md "Symbols verified" | "ANGLE headers could not be read / UNVERIFIED" is now resolved (section 2.1). | Fixed by this document (those files are not owned). |

## 5. Open questions (owner decision)
1. readPixels noise floor: keep the binding 16 px, or add a larger floor / "default framebuffer only" rule (changes ENGINE.md rule 5, protects colour-ID picking and GPGPU readback)?
2. Add `webgpu.subgroup_min/max` (and limits/features subsets) to the schema if WebGPU consistency matters; bb_profile.h is binding and was not edited.
3. `webglcontextcreationerror` message: add a profile-driven rewrite (needs VENDOR/DEVICE id fields) or accept the leak on failure.
4. Rust generator side: a pinned `MAX_*` larger than the host can really do (e.g. MAX_TEXTURE_SIZE 16384 on an 8192 host, MAX_SAMPLES 8 vs 4) is applied as given and makes real GL calls fail; the generator must only emit what the host satisfies (DESIGN-INPUT section 2.2).

## 6. How the executed evidence was produced (reproducible)
Directory `%TEMP%\rgpu-harness` (outside the repo): `harness.cc` (+ `pure.inc` extracted from the BB-PURE region of files/.../bb_profile.cc, `real_conv.inc` extracted from
webgl_image_conversion.cc:3599-3793), shim headers for base/containers/span.h, wtf_string.h, webgl_image_conversion.h, `third_party/angle/include` = the fetched ANGLE tree of section 1,
`run.bat` = `vcvars64.bat` + `cl /nologo /std:c++20 /EHsc /W4 /I. /Ithird_party\angle\include harness.cc ...\bb_webgl_identity.cc`. Output of the last run:
`layout cases=300672 bytes_changed=1022104`, `subrect equal=1 changed_fraction_of_rgb_bytes=0.0282`, `RESULT PASS`. This proves the logic and the layout arithmetic of the owned .cc
and its syntax/typing against real ANGLE headers; it does NOT prove the Chromium integration (clang plugin, -Wunsafe-buffer-usage, GN, link).

## 7. Series check (git apply, executed)
Sequential `git apply --cached --check` + `git apply --cached` of all 13 patches in `patches/series` order on a temporary index of the pristine tag: 13/13 OK
(01-core-profile ... 33-media). No owned file was modified, so no patch was regenerated. BB-BEGIN/BB-END: 10/10 in 20-webgl.patch, 1/1 in 21-webgpu.patch. All four owned artefacts are LF-only,
no tabs, no trailing whitespace in the .h/.cc.

## 8. Still UNVERIFIED (cannot be settled without the real build)
* The hooks inside webgl_rendering_context_base.cc / webgl2_rendering_context_base.cc / gpu_adapter.cc under the real clang with the Chromium plugin and `-Wunsafe-buffer-usage`
  (every symbol and signature they use is verified above; the expressions copied from existing code are byte-identical in form).
* Link in a component build: needs `BLINK_COMMON_EXPORT` Hash32/GetProfile and bb_profile.cc in `source_set("common")` (patch 01, not owned; bb_profile.h shows the export macro on all three).
* Run-time behaviour on a real ANGLE/D3D11 GPU (values, dstOffset/PBO paths, OffscreenCanvas in a worker); the acceptance tests in patch-gpu.md are the plan.
* First-build triage for this group: `use of undeclared identifier GL_*` in bb_webgl_identity.cc -> check the include list (all names verified in section 2.1); `no member named 'row_length'` ->
  webgl_image_conversion.h:113-122; `ambiguous call to WebGLAny` in the two UNMASKED hooks -> `*bb_renderer` is `String&`, overload `WebGLAny(ScriptState*, String)` (webgl_any.h:24).

## 9. Independent verification (verifier role, worktree wt-v-gpu, same tag 159.0.8154.59)
Method: own sparse worktree with 20-webgl + 21-webgpu applied and files/ copied; every claim of sections 2 and 4 re-derived from the tree or from fetched DEPS text. Nothing was changed in
patches/20-webgl.patch, patches/21-webgpu.patch or bb_webgl_identity.{h,cc} (all LF, no tabs, no non-ASCII, BB-BEGIN/BB-END 10/10 and 1/1).

### 9.1 Re-derived (same result as sections 2-4)
* ANGLE pinned revision 2ec7b6db14f29fe82a4e69f8037811717b9cd92f (DEPS:333). Re-fetched gl2.h, gl2ext.h, gl3.h from googlesource and re-checked all 47 distinct GL_* names of
  bb_webgl_identity.cc with a script: 0 missing, values as expected (gl2ext.h:2314 GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF; gl2ext.h:1328/1329 *_EXT aliases 0x8CDF/0x8824; gl3.h:50 GLint64;
  gl3.h:685/823/973). //third_party/angle:includes (BUILD.gn:463) takes sources = libangle_includes, which lists include/GLES3/gl3.h and include/GLES2/gl2ext.h (src/libGLESv2.gni:237-267).
* webgl_rendering_context_base.cc ReadPixelsHelper (patched file 5461-5555): the hook sits after the synchronous ContextGL()->ReadPixels, uses offset_in_bytes (CheckedNumeric<size_t>,
  validated <= byteLength() before), DOMArrayBufferView::ByteSpanMaybeShared() (dom_array_buffer_view.h: span over BaseAddressMaybeShared(), byteLength()), gfx::Size from
  DrawingBuffer::Size() const (drawing_buffer.h:202), GetPackPixelStoreParams() (virtual, .h:1395, WebGL2 override). subspan(offset) cannot CHECK: offset <= byteLength() was established above
  and no script runs in between.
* GLES2Implementation::ReadPixels (gles2_implementation.cc:4641-4825, tag): client rejects pack_skip_pixels + width > (row_length ? row_length : width) (:4660), advances dest by skip_size (:4745),
  copies row by row at padded_row_size, skips rows with y_index + yy < 0 and rows beyond result->num_rows, offsets by skip_row_bytes for x < 0. This is the layout PerturbReadPixels assumes.
  ComputeImageSizeInBytes (webgl_image_conversion.cc:3677-3793): image_size = padded_row*(rows-1) + last_row (last_row = width*bytes_per_group in both branches), skip not included, so the last
  row ends exactly at image_size: image.subspan(row*stride, row_bytes) cannot CHECK.
* Re-ran the first reviewer's stand-alone harness (%TEMP%\rgpu-harness, copies byte-identical to files/): layout cases=300672, RESULT PASS, changed fraction of RGB bytes 0.0282.
* getParameter reachability re-read in both context classes: WebGL2 sends MAX_COLOR_ATTACHMENTS / MAX_DRAW_BUFFERS / all kIntParams WebGL2 names to GetIntParameter, the five int64 names to
  WebGL2RenderingContextBase::GetInt64Parameter, MAX_TEXTURE_LOD_BIAS to GetFloatParameter; everything else falls to the base switch. isContextLost() is checked at the top of getParameter
  before any hook. UNMASKED_* sit inside the original ExtensionEnabled(kWebGLDebugRendererInfoName) branch. WebGLAny overloads (webgl_any.h:15-28): int, int64_t, float, String (by value),
  DOMInt32Array*, DOMFloat32Array*; no ambiguity for String& (String has only an explicit operator bool, wtf_string.h:229).
* Chromium clang plugin (tools/clang/plugins at the tag): CheckCtorDtorWeight exempts aggregates (FindBadConstructsConsumer.cpp:495), so the bb_profile.h structs (no user ctor, public members) are
  not flagged; Blink-only checks for ctor/dtor are ignored anyway (:661). BlinkDataMemberTypeChecker (discouraged std::vector/std::map/... data members under /third_party/blink/renderer/) does not
  fire on the owned code: NamedParam holds a GLenum and a std::string_view; it reports as a warning when -Werror is off. No `auto` pointer, no raw-pointer field, no virtual in the new code.
* DEPS / gn: modules/DEPS "+third_party/blink/public/common", modules/webgl/DEPS "+third_party/angle/include"; webgl and webgpu already include other headers of
  //third_party/blink/public/common:headers (features.h, thread_safe_browser_interface_broker_proxy.h), the target that 01 extends with bb_profile.h.
* Whole series (13 patches, series order) applied sequentially on a temporary index of the pristine tag: 13/13 OK.

### 9.2 Verdicts on section 4 (first reviewer)
1 getBufferSubData after PBO readPixels: confirmed real (webgl2_rendering_context_base.cc:875-926 has no hook; the bytes are written by the GPU process). Not fixable without per-buffer
  state; left as documented limit.
2 webglcontextcreationerror leak: confirmed (webgl_rendering_context_base.cc:769-790, :828).
3 WebGPU limits/features/subgroup sizes: confirmed (gpu_adapter.cc: subgroup_min_size_/subgroup_max_size_ = info.subgroup*, limits_/features_ from the handle).
4/7 readPixels noise on FBO reads / failed reads: confirmed; additionally a read that GL rejects client-side (pack_skip_pixels + width > row_length, or WebGL2 readBuffer(NONE)) still perturbs the
  script's own pre-filled bytes. Cosmetic, <= 1 LSB, only visible to a script that provokes the error on purpose.
5 WebGL on WebGPU: confirmed, with a correction: in webgl_rendering_context_webgpu_base.cc:1570-1572 UNMASKED_* return null (NOTIMPLEMENTED), so no unmasked leak there; the MAX_* getParameter
  values and readPixels are the unhooked part. WebGLContextFactory::Create (webgl_context_factory.cc:40) takes that path only when RuntimeEnabledFeatures::WebGLOnWebGPUEnabled();
  runtime_enabled_features.json5:7702 gives the feature no status, i.e. off unless --enable-blink-features=WebGLOnWebGPU.
6 perf: confirmed (bb::Hash32 = 4 chained Fmix32, bb_profile.cc:51-61; one call per pixel, no allocation).
9 docs: confirmed fixed.

### 9.3 Additional gaps (not defects of the code, answers to checklist item 4 "can the real value still leak")
* readPixels with type FLOAT / HALF_FLOAT_OES / UNSIGNED_SHORT_* is intentionally not perturbed (bb_webgl_identity.cc: `type != GL_UNSIGNED_BYTE` returns). A script that renders into a float
  colour buffer and reads floats sees the unperturbed GPU result (float precision of transcendental functions differs between GPU/driver families).
* WebGPU read-back (copyTextureToBuffer + mapAsync/getMappedRange) is not perturbed; WebGPU is only identity-pinned (info). Same limit class as WebGPU limits/features.
* A failed or partial FBO read perturbs unwritten bytes of RGB (no alpha) reads: a zero-filled destination then shows 1s where GL wrote nothing (RGBA is safe: alpha 0 is skipped).

### 9.4 Still UNVERIFIED
Same list as section 8 (no clang plugin / -Wunsafe-buffer-usage run on the Chromium TUs, no component-build link, no run on a real ANGLE/D3D11 GPU).
