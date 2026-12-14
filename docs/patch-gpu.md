# patch-gpu: WebGL / WebGL2, WebGPU adapter info, Web Audio read-back

Author role: `gpu`. Series: `patches/series.gpu` = `20-webgl.patch`, `21-webgpu.patch`, `22-audio.patch`.
New files (NOT in the patches, copied from `files/`): `modules/webgl/bb_webgl_identity.{h,cc}`, `modules/webaudio/bb_audio_noise.{h,cc}`.

Status vocabulary: **applies cleanly, symbols verified** (grep/`git show` against tag 159.0.8154.59) - never "compiles".
The two `bb_*` translation units were also compiled with MSVC `/W4` against shim headers and run against a unit harness
(logic only, see "Local logic test"); that proves the C++ in my own files, not the Chromium integration.

Evidence of application: `git apply --check` of each patch on a pristine sparse worktree of the tag with `files/*` copied over: OK for all three,
and `git apply` of all three in series order: OK. Patches contain no CR bytes. All hooks are fenced by `// BB-BEGIN <area>` / `// BB-END`.

Common design (ENGINE.md rules):
* Rule 1 (inert): every entry point starts with `blink::bb::GetProfile()` and returns the original value when it is null / the field is absent / `level <= 0`.
* Rule 2 (deterministic): only `bb::Hash32` / `bb::UnitNoise` of (seed, salt, value). No time, no RNG, no static or global state, no caching of `WTF::String`s (their refcounts are not thread-safe).
* Rule 3 (same everywhere): `GetProfile()` is the process-wide immutable object (bb_profile.h). WebGL and WebGPU are `Exposed=(Window,Worker)` and the worker contexts are the SAME C++ classes (see each patch). Web Audio is `Exposed=Window` only; there is no worker copy to keep in sync.
* Rule 4 (native): only C++ read-back paths are changed; no JS wrappers, prototypes or error messages are touched.
* Rule 8: nothing is logged.
* `-Wunsafe-buffer-usage` is enabled for `third_party/blink/` (`build/config/unsafe_buffers_paths.txt` line `+third_party/blink/`): all new code uses `base::span` APIs only (no pointer arithmetic, no raw indexing).

---------------------------------------------------------------------------------------------------

## 20-webgl.patch (+ `bb_webgl_identity.{h,cc}`)

### Purpose
1. `WEBGL_debug_renderer_info` `UNMASKED_VENDOR_WEBGL` / `UNMASKED_RENDERER_WEBGL` return `profile->webgl->vendor/renderer`.
2. The numeric parameters in `profile->webgl->params` replace the GPU's value, matched by WebGL constant name ("MAX_TEXTURE_SIZE", no `GL_`), returned with exactly the JS type the original path produces.
3. `readPixels()` results (the copy that script receives) get a deterministic +-1 LSB perturbation (`profile->canvas.level > 0`, salt `kSaltWebGl`).

`VENDOR` / `RENDERER` (`"WebKit"` / `"WebKit WebGL"`), `getShaderPrecisionFormat`, `getSupportedExtensions`, `getExtension` are untouched (no hunk in them).

### Hooks (file:function)
| File | Function | Hook |
|---|---|---|
| `webgl_rendering_context_base.cc` | `WebGLRenderingContextBase::getParameter`, `case WebGLDebugRendererInfo::kUnmaskedRendererWebgl` / `kUnmaskedVendorWebgl` | if `bb_webgl::UnmaskedRenderer()/UnmaskedVendor()` is engaged return it, else original `ContextGL()->GetString(...)` path. Both cases sit behind the existing `ExtensionEnabled(kWebGLDebugRendererInfoName)` check, so `getParameter(UNMASKED_*)` without the extension still produces the original INVALID_ENUM error. |
| same | `GetIntParameter` | after `GetIntegerv`: `bb_webgl::OverrideInt(pname, &value)` |
| same | `GetFloatParameter` | after `GetFloatv`: `OverrideFloat` |
| same | `GetWebGLIntArrayParameter` | after the `length` switch: `OverrideIntArray(pname, first(length))` (only `MAX_VIEWPORT_DIMS` is in the table; `VIEWPORT`/`SCISSOR_BOX` are state and never touched) |
| same | `GetWebGLFloatArrayParameter` | `OverrideFloatArray` (`ALIASED_LINE_WIDTH_RANGE`, `ALIASED_POINT_SIZE_RANGE`; not `DEPTH_RANGE`/`BLEND_COLOR`) |
| same | `getParameter` `case GL_MAX_COLOR_ATTACHMENTS_EXT` / `GL_MAX_DRAW_BUFFERS_EXT` (WebGL 1 + `WEBGL_draw_buffers`) | these two return `WebGLAny(MaxColorAttachments())` directly, not through `GetIntParameter`; wrapped in `bb_webgl::PinnedInt(pname, ...)` |
| `webgl2_rendering_context_base.cc` | `WebGL2RenderingContextBase::GetInt64Parameter` | `OverrideInt64` (MAX_ELEMENT_INDEX, MAX_SERVER_WAIT_TIMEOUT, MAX_UNIFORM_BLOCK_SIZE, MAX_COMBINED_*_UNIFORM_COMPONENTS) |
| `webgl_rendering_context_base.cc` | `WebGLRenderingContextBase::ReadPixelsHelper` | after the synchronous `ContextGL()->ReadPixels(...)`: `bb_webgl::PerturbReadPixels(...)` on `pixels->ByteSpanMaybeShared().subspan(offset)` |
| `modules/webgl/BUILD.gn` | `blink_modules_sources("webgl")` `sources` | `bb_webgl_identity.cc`, `bb_webgl_identity.h` (alphabetical slot after `angle_instanced_arrays.h`) |

Why the value hook sits in the `Get*Parameter` helpers and not at the top of `getParameter`: both `WebGL2RenderingContextBase::getParameter` (webgl2_rendering_context_base.cc, ~line 4837) and the base `getParameter` funnel every numeric result through these helpers. Patching the helpers keeps the original validity checks (WebGL1 vs WebGL2 pnames, "extension not enabled" errors, lost context -> `null`) and the original JS type (`WebGLAny(int)` -> number, `DOMInt32Array`, `DOMFloat32Array`, `WebGLAny(int64_t)` -> number) by construction, with two hooks fewer than a top-level override and no way to turn an INVALID_ENUM into a value.

Param table (`bb_webgl_identity.cc`, one constexpr table per helper, pname -> name): Int: MAX_TEXTURE_SIZE, MAX_CUBE_MAP_TEXTURE_SIZE, MAX_RENDERBUFFER_SIZE, MAX_VERTEX_ATTRIBS, MAX_VERTEX_UNIFORM_VECTORS, MAX_VARYING_VECTORS, MAX_FRAGMENT_UNIFORM_VECTORS, MAX_COMBINED_TEXTURE_IMAGE_UNITS, MAX_VERTEX_TEXTURE_IMAGE_UNITS, MAX_TEXTURE_IMAGE_UNITS, SUBPIXEL_BITS and the WebGL2 limits (MAX_3D_TEXTURE_SIZE, MAX_ARRAY_TEXTURE_LAYERS, MAX_COLOR_ATTACHMENTS, MAX_DRAW_BUFFERS, MAX_SAMPLES, MAX_*_UNIFORM_BLOCKS/COMPONENTS, MAX_ELEMENTS_*, MAX_*_COMPONENTS, MAX_PROGRAM/MIN_PROGRAM_TEXEL_OFFSET, MAX_TRANSFORM_FEEDBACK_*, MAX_UNIFORM_BUFFER_BINDINGS, UNIFORM_BUFFER_OFFSET_ALIGNMENT). Float: MAX_TEXTURE_MAX_ANISOTROPY_EXT, MAX_TEXTURE_LOD_BIAS. Int array: MAX_VIEWPORT_DIMS. Float array: ALIASED_LINE_WIDTH_RANGE, ALIASED_POINT_SIZE_RANGE. Every name the generator emits in `gpu-table.json` (`flat_for_bb_profile`, union over all 28 rows = 23 names) is in the table (checked by script). A value is applied only if it is well formed for its parameter (exact element count, integral for int parameters, inside int32 / 2^53 / float range); otherwise it is ignored (C++ never repairs a profile).

`readPixels` perturbation (`PerturbReadPixels`):
* Only `RGBA/UNSIGNED_BYTE` and `RGB/UNSIGNED_BYTE`; float/half-float/packed formats are left alone. Reads of < 16 pixels are left alone (same constant as `bb_canvas::kMinNoisedPixels`).
* Per pixel one `Hash32(seed, kSaltWebGl, (fb_x << 32) | fb_y)`; bits 0..11 are three 4-bit selectors (channel c is selected when its nibble is 0, 1/16), bits 12..14 the LSB to force. `p' = (p & 0xFE) | bit`: |delta| <= 1, idempotent, and a sub-rectangle read equals the matching region of a full read, because (fb_x, fb_y) are ABSOLUTE framebuffer coordinates (not window-relative). About 1/32 of the channels actually change (the forced bit equals the old LSB half of the time).
* Alpha is never written; `alpha == 0` pixels are skipped; for `0 < alpha < 255` a perturbed colour that would exceed alpha (invalid premultiplied pixel) is reverted to the original byte (still deterministic and idempotent).
* Layout: rows are located exactly like `GLES2Implementation::ReadPixels` does (gpu/command_buffer/client/gles2_implementation.cc:4641: `dest += skip_size`, rows `padded_row_size` apart, padding bytes not written): `WebGLImageConversion::ComputeImageSizeInBytes` with `GetPackPixelStoreParams()` (virtual; WebGL2 override adds ROW_LENGTH/SKIP_PIXELS/SKIP_ROWS, webgl2_rendering_context_base.cc:~5900) yields skip/padding/size, and the whole region is bounds-checked against the view before a single byte is touched.
* Pixels GL does not write are not touched: negative framebuffer coordinates always; coordinates beyond the framebuffer when it is the default framebuffer (size from `GetDrawingBuffer()->Size()`); for FBOs only the negative-coordinate rule applies.
* The drawing buffer / what is displayed is never modified; the perturbation is on the script's destination bytes after the real read.

### Symbols / headers / deps verified (tag 159.0.8154.59)
* `WebGLRenderingContextBase::getParameter`, `GetIntParameter`, `GetFloatParameter`, `GetInt64Parameter`, `GetUnsignedIntParameter`, `GetWebGLFloatArrayParameter`, `GetWebGLIntArrayParameter`, `ReadPixelsHelper`, `GetPackPixelStoreParams`, `MaxDrawBuffers`, `MaxColorAttachments`: modules/webgl/webgl_rendering_context_base.{h,cc} (decls .h:1156-1161, 1395, 1869-1870, 1943). `WebGL2RenderingContextBase::getParameter` (`default:` falls through to the base at webgl2_rendering_context_base.cc:5050), its own non-virtual `GetInt64Parameter` (.h:971, .cc:5055) and `GetPackPixelStoreParams() override` (.h:988).
* `WebGLDebugRendererInfo::kUnmaskedVendorWebgl/kUnmaskedRendererWebgl`, `kWebGLDebugRendererInfoName`: modules/webgl/webgl_debug_renderer_info.h.
* `WebGLAny(ScriptState*, int | int64_t | float | String | DOMFloat32Array* | DOMInt32Array*)`: bindings/modules/v8/webgl_any.h:15-29 (`int64_t` -> `v8::Number`, webgl_any.cc:49-52).
* `DOMArrayBufferView::ByteSpanMaybeShared()`: core/typed_arrays/dom_array_buffer_view.h:117. `String::FromUtf8(std::string_view)`: platform/wtf/text/wtf_string.h:97 (note the spelling `FromUtf8`). `DrawingBuffer::Size()`: platform/graphics/gpu/drawing_buffer.h:202.
* `WebGLImageConversion::{PixelStoreParams, ComputeImageSizeInBytes}`: platform/graphics/gpu/webgl_image_conversion.h (signature 9 args, `padding_in_bytes`/`skip_size_in_bytes` optional; implementation .cc:3677-3790).
* GL constants: every constant in the tables occurs in the existing switch statements of webgl_rendering_context_base.cc / webgl2_rendering_context_base.cc (grep, 0 missing). `third_party/angle` is a gitlink (mode 160000) in this clone, so the ANGLE headers themselves could NOT be read: UNVERIFIED beyond "used identically by existing code" (`GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT` comes from `GLES2/gl2ext.h`, included explicitly).
* Include / DEPS: `modules/DEPS` has `+third_party/blink/public/common` (bb_profile.h), `+base/containers/span.h`; `webgl/DEPS` has `+third_party/angle/include`; `+third_party/blink/renderer/platform` via renderer DEPS (webgl_rendering_context_base.h already includes webgl_image_conversion.h). BUILD: only `sources` of `blink_modules_sources("webgl")` changes; no new `deps` (the module already includes `third_party/blink/public/common/features.h`, so the target reaches `//third_party/blink/public/common`, where the core patch adds `bb_profile.h`).

### Thread / process model
Renderer process only. `getParameter` / `readPixels` run on the thread that owns the context: main thread, or a dedicated/shared worker for `OffscreenCanvas` contexts (`Host()->IsOffscreenCanvas()`, webgl_rendering_context_base.cc:1163 and others; `WebGLRenderingContext`/`WebGL2RenderingContext` are `Exposed=(Window,Worker)`, .idl:30 / :9). `GetProfile()` is thread-safe and immutable, helpers are pure functions of it, so every thread answers identically; iframes are the same renderer process or another renderer process that receives the same forwarded switch (core patch 02). `GLES2Implementation::ReadPixels` is synchronous (`WaitForCmd` + `memcpy`), so the bytes are final when the hook runs. The GPU process is untouched (the switch is also forwarded to it by the core patch, but nothing here depends on it).

### Could still break at compile time (UNVERIFIED, nobody can build)
* ANGLE header contents (see above) and exact `base::span::first(size_t)` use on `std::array` (same expression as the existing code).
* `bb_profile.h` export/GN registration is the core patch's job (patch 01): `Hash32`, `UnitNoise`, `GetProfile` must be `BLINK_COMMON_EXPORT`ed and linked into blink_modules in component builds.
* PCH/IWYU: `bb_webgl_identity.h` includes `GLES2/gl2.h`, `GLES3/gl3.h`, `webgl_image_conversion.h`, `wtf_string.h`, `<optional>`.
* `-Wunsafe-buffer-usage`: only `base::span`/`std::vector` indexing is used.

### Known gaps (documented, not hidden)
* WebGL2 `readPixels(..., offset)` into a `PIXEL_PACK_BUFFER` followed by `getBufferSubData` is not perturbed (data never passes through script memory in `readPixels`).
* `canvas.toDataURL()/toBlob()/convertToBlob()` of a WebGL canvas and `drawImage(glCanvas)` + `getImageData` are covered by the canvas patch (salt `kSaltCanvas`), so two read-back routes of the same pixels differ by <= 1 LSB where vanilla is bit-identical. Task text requires `kSaltWebGl` here; switching `PixelHash` to `kSaltCanvas` (and calling the canvas helper) makes all routes agree (open question).
* `WebGLRenderingContextWebGPUBase` (WebGL implemented on WebGPU, modules/webgl/webgl_rendering_context_webgpu_base.cc) has its own `getParameter`/`readPixels`; it is behind a runtime flag and not hooked.
* A claimed limit above what the host GPU can really do (e.g. MAX_TEXTURE_SIZE 16384 on an 8192 host) is applied as given; the generator must only emit rows the host can satisfy (DESIGN-INPUT section 2.2).

### Acceptance tests (run each first WITHOUT the switch as the vanilla baseline)
Prelude: `const R=(n,p,d)=>console.log(p?'PASS':'FAIL',n,d??'');`, `const P=<same JSON as --bb-profile>;`, `const fnv=u8=>{let h=2166136261;for(let i=0;i<u8.length;i++){h^=u8[i];h=Math.imul(h,16777619)>>>0}return h.toString(16)};`; every `VANILLA_*` constant is captured from the baseline run of the same binary without the switch.
```js
// G1 unmasked strings, masked strings untouched, same on WebGL1/2
for (const t of ['webgl','webgl2']) { const gl=document.createElement('canvas').getContext(t), e=gl.getExtension('WEBGL_debug_renderer_info');
  R(t+'.unmasked', gl.getParameter(e.UNMASKED_VENDOR_WEBGL)===P.webgl.vendor && gl.getParameter(e.UNMASKED_RENDERER_WEBGL)===P.webgl.renderer);
  R(t+'.masked', gl.getParameter(gl.VENDOR)==='WebKit' && gl.getParameter(gl.RENDERER)==='WebKit WebGL'); }
// expected: 4x PASS. Without the switch the first two print the host's real ANGLE strings.

// G2 params: value, JS type, validity rules
const gl1=document.createElement('canvas').getContext('webgl'), gl2=document.createElement('canvas').getContext('webgl2');
R('type.int', gl1.getParameter(gl1.MAX_TEXTURE_SIZE)===P.webgl.params.MAX_TEXTURE_SIZE && typeof gl1.getParameter(gl1.MAX_TEXTURE_SIZE)==='number');
R('type.int32array', gl1.getParameter(gl1.MAX_VIEWPORT_DIMS) instanceof Int32Array && gl1.getParameter(gl1.MAX_VIEWPORT_DIMS).join()===P.webgl.params.MAX_VIEWPORT_DIMS.join());
R('type.float32array', gl1.getParameter(gl1.ALIASED_POINT_SIZE_RANGE) instanceof Float32Array);
R('webgl2only', gl2.getParameter(gl2.MAX_3D_TEXTURE_SIZE)===P.webgl.params.MAX_3D_TEXTURE_SIZE);
gl1.getParameter(0x8073 /* MAX_3D_TEXTURE_SIZE */); R('webgl1.stillInvalidEnum', gl1.getError()===gl1.INVALID_ENUM);   // no value invented for a WebGL2-only pname
const ext=gl1.getExtension('EXT_texture_filter_anisotropic'); if (ext) R('aniso', gl1.getParameter(ext.MAX_TEXTURE_MAX_ANISOTROPY_EXT)===P.webgl.params.MAX_TEXTURE_MAX_ANISOTROPY_EXT);
R('untouched', JSON.stringify(gl1.getSupportedExtensions())===VANILLA_EXTENSIONS && JSON.stringify(gl1.getShaderPrecisionFormat(gl1.FRAGMENT_SHADER,gl1.HIGH_FLOAT))===VANILLA_PRECISION); // constants captured from the vanilla run
// expected: all PASS; any param not listed in P.webgl.params equals the vanilla value.

// G3 readPixels: deterministic, <= 1 LSB vs vanilla, never alpha, sub-rect == region of full read
const c=document.createElement('canvas'); c.width=c.height=128; const g=c.getContext('webgl',{preserveDrawingBuffer:true});
g.clearColor(.2,.5,.8,1); g.clear(g.COLOR_BUFFER_BIT); g.enable(g.SCISSOR_TEST); for(let i=0;i<64;i++){g.scissor(i*2,i,40,1);g.clearColor(i/64,1-i/64,.3,1);g.clear(g.COLOR_BUFFER_BIT);}
const rd=(x,y,w,h)=>{const u=new Uint8Array(w*h*4); g.readPixels(x,y,w,h,g.RGBA,g.UNSIGNED_BYTE,u); return u;};
const a=rd(0,0,128,128), b=rd(0,0,128,128), s=rd(20,30,16,16);
R('rp.repeatable', a.every((v,i)=>v===b[i]));
R('rp.subrect', Array.from({length:16},(_,j)=>Array.from(s.subarray(j*64,j*64+64)).join()===Array.from(a.subarray(((30+j)*128+20)*4,((30+j)*128+20)*4+64)).join()).every(Boolean));
R('rp.hash', fnv(a)); // vanilla vs patched: |a_i - vanilla_i| <= 1 for all RGB, alpha bytes identical, 1%..5% of RGB bytes differ; different seed => different hash, same seed => identical across restarts
R('rp.tiny', rd(3,3,3,3).join()===VANILLA_TINY);   // 9 pixels: untouched
// expected: PASS, PASS; hash identical for seed S across browser restarts and differs from vanilla and from another seed.

// G4 worker parity (OffscreenCanvas uses the same class)
const w=new Worker(URL.createObjectURL(new Blob([`const gl=new OffscreenCanvas(128,128).getContext('webgl2'),e=gl.getExtension('WEBGL_debug_renderer_info');
  postMessage([gl.getParameter(e.UNMASKED_VENDOR_WEBGL),gl.getParameter(e.UNMASKED_RENDERER_WEBGL),gl.getParameter(gl.MAX_TEXTURE_SIZE),Array.from(gl.getParameter(gl.MAX_VIEWPORT_DIMS))])`])));
const wr=await new Promise(r=>w.onmessage=e=>r(e.data));
R('worker.parity', wr[0]===P.webgl.vendor && wr[1]===P.webgl.renderer && wr[2]===P.webgl.params.MAX_TEXTURE_SIZE && wr[3].join()===P.webgl.params.MAX_VIEWPORT_DIMS.join());
```

---------------------------------------------------------------------------------------------------

## 21-webgpu.patch

### Purpose
`GPUAdapter.info` (and `GPUDevice.adapterInfo`, which is built by the same function) report `profile->webgpu.vendor / architecture / device / description`. At this tag `requestAdapterInfo()` no longer exists: `GPUAdapter.info` is a `[SameObject]` attribute (gpu_adapter.idl:13), `GPUDevice.adapterInfo` likewise (gpu_device.idl:13).

### Hook
`gpu_adapter.cc`, `GPUAdapter::GPUAdapter(...)`, directly after the five `vendor_/architecture_/device_/description_/driver_` assignments from `wgpu::AdapterInfo` and before `d3d_shader_model_` is read: four optional overrides of the members. Those members are used ONLY by `CreateAdapterInfoForAdapter()` (gpu_adapter.cc:126-163), which is called from the constructor (`info_`, :123) and from `GPUDevice::Initialize` (gpu_device.cc:196, `adapter_info_`), so both JS-visible objects agree. `subgroupMinSize/MaxSize`, `isFallbackAdapter`, features, limits, `driver`, `backend`, `type` stay the real values (task: leave features/limits alone).
Include: `gpu_adapter.cc` gets `<string_view>` and `third_party/blink/public/common/bb/bb_profile.h` (allowed by `modules/DEPS`; `webgpu/DEPS` has no `noparent`). No BUILD.gn change (no new file).

Important consequence, same as stock Chromium: `device` and `description` are passed to the `GPUAdapterInfo` constructor ONLY when `RuntimeEnabledFeatures::WebGPUDeveloperFeaturesEnabled()` (gpu_adapter.cc:130-150; the 5-argument constructor defaults them to `String()`, gpu_adapter_info.h). So in a normal build both are `""` for script whatever the profile says; a non-empty `profile->webgpu.description` only becomes visible when developer features are on. This matches the only first-hand capture (research/03 6.1: `info.device === ''`) and the generator's `device:""`, `description:""` rows. (The ENGINE.md sample with a non-empty description would therefore NOT show it; see open_questions.)

### Symbols verified
`GPUAdapter` ctor, members `vendor_ architecture_ device_ description_` (gpu_adapter.h:81-84), `CreateAdapterInfoForAdapter` (gpu_adapter.h:57), `GPUDevice::adapterInfo` (gpu_device.cc:505), `GPUAdapterInfo` ctor defaults (gpu_adapter_info.h), `String::FromUtf8(std::string_view)`, `bb::WebGpuProfile{vendor,architecture,device,description}` (bb_profile.h:80-85). `GPUAdapter`/`GPUAdapterInfo`/`GPU` are `Exposed=(Window, Worker)` (gpu_adapter.idl:8, gpu_adapter_info.idl:8, gpu.idl:26).

### Thread / process model
Renderer process; the adapter object is created on the thread that called `navigator.gpu.requestAdapter()` (main or worker) from the Dawn adapter handle; `GetProfile()` is process-wide, so `WorkerNavigator.gpu` sees the same strings. Nothing runs in the GPU process.

### Could still break
`bb::` name lookup inside `namespace blink` (no other `blink::bb` exists in the files I read); `String::FromUtf8(std::string_view)` overload (verified). Cross-surface consistency (WebGL vendor token == WebGPU vendor, architecture from the same table row) is the generator's job.

### Acceptance tests
```js
const A=await navigator.gpu.requestAdapter(), i=A.info, W=P.webgpu;
R('gpu.info', i.vendor===W.vendor && i.architecture===W.architecture, {v:i.vendor,a:i.architecture});   // expected PASS
R('gpu.devDescEmptyLikeStock', i.device==='' && i.description==='');                                   // PASS unless WebGPU developer features are enabled
const D=await A.requestDevice(); R('gpu.deviceAdapterInfo', D.adapterInfo.vendor===i.vendor && D.adapterInfo.architecture===i.architecture);
const w=new Worker(URL.createObjectURL(new Blob(['(async()=>{const a=await navigator.gpu.requestAdapter();postMessage([a.info.vendor,a.info.architecture,a.info.device,a.info.description])})()'])));
R('gpu.worker', (await new Promise(r=>w.onmessage=e=>r(e.data))).join()===[i.vendor,i.architecture,i.device,i.description].join());
R('gpu.vendorMatchesWebGL', gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL).toLowerCase().startsWith('angle ('+i.vendor));  // needs a profile row whose tokens agree
// vanilla baseline: vendor/architecture are the host GPU's real Dawn strings; A.features / A.limits are identical with and without the switch.
```

---------------------------------------------------------------------------------------------------

## 22-audio.patch (+ `bb_audio_noise.{h,cc}`)

### Model and the 1e-7 decision
`x' = x * (1 + e)`, ONE `e` per profile: `n = UnitNoise(seed, kSaltAudio, 1)`, `|e| = 6.0e-8 + 4.0e-8 * |n|` (so 6e-8 <= |e| <= 1e-7), sign of `n`. Computed in `double`, rounded to `float`, non-finite results and 0/inf/NaN inputs are left unchanged. `profile->audio.level <= 0` disables everything. The two constants are in one place (`kMinRelativeShift`, `kMaxRelativeShift`, bb_audio_noise.cc) so the owner can widen them.

Why constant-multiplicative (DESIGN-INPUT 2.3, D5): exact zeros stay zero (0 Hz oscillator still renders one distinct value), silent analyser stays -Infinity, equal inputs give equal outputs so the number of distinct sample values can only shrink (no "all samples unique" tell; a per-sample random jitter would turn a 441-value periodic render into thousands of distinct values), results do not depend on read offsets or call counts, and `copyFromChannel` agrees with `getChannelData`. The lower bound 6e-8 is >= half a float32 ULP at mantissa 1.0, so EVERY non-zero sample really moves (measured: 100% of non-zero samples changed by exactly 1 ULP; without that floor many samples would round back to themselves and some profiles would equal vanilla).
Rule-5 conflict, stated plainly: 1e-7 bounds the pre-rounding factor. One float32 ULP is 6e-8..1.19e-7 relative, so the observed change of a changed sample is 1 ULP (<= 1.19e-7 relative, 2 ULP worst case). DESIGN-INPUT open question 3 argues for 1e-6..1e-5; I kept ENGINE.md/task `1e-7` and made it a one-line change.

### Preferred strategy for AudioBuffer: ONE perturbation at render completion
Chosen: perturb the rendered `AudioBuffer` in place exactly once, in `OfflineAudioContext::OnChunkRendered()` before `resolver->Resolve(rendered_buffer)` and before `FireCompletionEvent`. Reasons: (a) the buffer is not reachable by script before that point (`CreateUninitialized` buffers are only handed out on resolve), (b) the render thread has finished and posted `NotifyComplete` (`PostCrossThreadTask`, offline_audio_destination_handler.cc:280/310) after `shared_render_target_.reset()`, so there is no race, (c) the same live `Float32Array` is returned by every `getChannelData()` call and read by `copyFromChannel()`, so perturbing on every read would compound (`x*(1+e)^n`) and per-read copies would break `getChannelData === getChannelData`; once at completion gives identical values for the promise, `oncomplete`, `getChannelData`, `copyFromChannel` at any offset, repeated reads, (d) `OnChunkRendered` runs once per render target (it pops the target after `Resolve`; early `return`s happen before the hook only when the context was cleared/closed, i.e. when script can no longer see the buffer), (e) the constant factor does not depend on the absolute sample index, so chunked rendering/`suspend()` cannot cause discontinuities. Buffers created by script (`createBuffer`, `new AudioBuffer`, `decodeAudioData`) are NOT touched. The audio graph, the render quantum, and what a real `AudioContext` plays are never modified.

### Hooks (file:function)
| File | Function | Hook |
|---|---|---|
| `realtime_analyser.cc` | `RealtimeAnalyser::GetFloatFrequencyData` | after the dB loop: `PerturbSamples(destination.first(len))` |
| same | `GetFloatTimeDomainData` | after the copy loop: `PerturbSamples(destination.first(len))` |
| same | `GetByteFrequencyData` | `db_mag = PerturbValue(double(LinearToDecibels(...)))` before the byte scaling, so byte data stays the quantisation of the same (perturbed) dB value, as in vanilla |
| same | `GetByteTimeDomainData` | `value = PerturbValue(input_buffer_[...])` before `128*(value+1)` |
| `offline_audio_context.cc` | `OfflineAudioContext::OnChunkRendered` | `PerturbRenderedBuffer(rendered_buffer.Get())` once, before `Resolve` |
| `script_processor_node.cc` | `ScriptProcessorNode::DispatchEvent` | after `external_input_buffer_` is refilled from the backing buffer, `PerturbSamples` on each channel of that script-visible copy (the audio thread's backing buffer stays exact; each event re-copies, so there is no compounding) |
| `dynamics_compressor_node.cc` | `DynamicsCompressorNode::reduction` | `return PerturbValue(handler.ReductionValue())` (the compressor's other outputs reach script only through the paths above) |
| `modules/webaudio/BUILD.gn` | `blink_modules_sources("webaudio")` `sources` | `bb_audio_noise.cc/.h` after `base_audio_context.h` |

### Symbols / headers / deps verified
`RealtimeAnalyser` methods (realtime_analyser.cc:112-235), `AnalyserHandler` forwarders (analyser_handler.h:47-57), `AnalyserNode::get*Data` (analyser_node.cc:126-141); `audio_utilities::LinearToDecibels(float)` = `20*log10f(x)` (platform/audio/audio_utilities.cc:50; `-inf` for 0); `OfflineAudioContext::OnChunkRendered` (offline_audio_context.cc:562), `OfflineAudioDestinationHandler::NotifyComplete` (offline_audio_destination_handler.cc:310-320); `ScriptProcessorNode::DispatchEvent` + `external_input_buffer_` (script_processor_node.cc:269-313); `DynamicsCompressorNode::reduction` (dynamics_compressor_node.cc:173), `ReductionValue()` returns `float` (dynamics_compressor_handler.h:40); `AudioBuffer::getChannelData(unsigned)`, `numberOfChannels()` (audio_buffer.h), `NotShared<T>` with `explicit operator bool`/`operator->` (core/typed_arrays/array_buffer_view_helpers.h:26,64-65), `DOMFloat32Array::AsSpan()` (dom_typed_array.h:96; same pattern as `AudioBuffer::Zero`, audio_buffer.cc:316-320). `AnalyserNode`/`AudioBuffer`/`OfflineAudioContext` are `Exposed=Window` (idl). DEPS: `webaudio/DEPS` does not restrict `third_party/blink/public/common` or `core`; `modules/DEPS` allows both. No new GN deps.

### Thread / process model
Renderer main thread only for every hook (analyser reads, `OnChunkRendered`, `DispatchEvent` all `DCHECK(IsMainThread())`/`CHECK(IsMainThread())`). The audio render thread is never touched, so playback is bit-exact. There is no Web Audio in dedicated/shared/service workers; `AudioWorkletGlobalScope` is NOT covered (see gaps). The value is identical in every frame because `GetProfile()` is per process and `e` depends only on (seed, salt).

### Gaps / residual risks
* `AudioWorkletProcessor.process()` sees the internal graph; MediaStreamAudioDestinationNode + MediaRecorder / `MediaStreamTrackProcessor` are not perturbed.
* Known-answer probes: a constant-0.5 buffer rendered or analysed reads back `0.5*(1+e)` instead of exactly `0.5` (1 ULP). Inherent to any read-back noise; prior art (Camoufox) argues for none at all.
* `sampleRate`, `baseLatency`, `outputLatency` are deliberately not jittered.

### Acceptance tests (T7 of DESIGN-INPUT is the umbrella test; these are the patch-specific ones)
```js
const render=async()=>{const c=new OfflineAudioContext(1,5000,44100),o=c.createOscillator();o.type='triangle';o.frequency.value=10000;
 const k=c.createDynamicsCompressor();[['threshold',-50],['knee',40],['ratio',12],['attack',0],['release',.25]].forEach(([n,v])=>k[n].value=v);
 o.connect(k);k.connect(c.destination);o.start(0);return c.startRendering()};
const sum=a=>{let s=0;for(let i=4500;i<5000;i++)s+=Math.abs(a[i]);return s};
const b=await render(), b2=await render(), ch=b.getChannelData(0), s1=sum(ch);
// A1 determinism and no compounding
R('a.repeatRender', s1===sum(b2.getChannelData(0)), s1); R('a.getTwice', s1===sum(b.getChannelData(0)));
const cp=new Float32Array(5000); b.copyFromChannel(cp,0); const cq=new Float32Array(100); b.copyFromChannel(cq,0,4500);
R('a.copyEqualsGet', cp.every((v,i)=>v===ch[i]) && cq.every((v,i)=>v===ch[4500+i]));
// A2 vs vanilla (VANILLA_SUM from the baseline run): relative change in [4e-8, 1.4e-7] and the same for every restart with seed S; other seed => other sum
R('a.relativeShift', Math.abs(s1/VANILLA_SUM-1)>4e-8 && Math.abs(s1/VANILLA_SUM-1)<1.4e-7, s1/VANILLA_SUM-1);
// A3 detector traps: zeros, silence, uniqueness
const z=new OfflineAudioContext(1,100,44100), zo=z.createOscillator(); zo.frequency.value=0; zo.start(0);
R('a.zeroStaysZero',[...new Set((await z.startRendering()).getChannelData(0))].join()==='0');
const an=new OfflineAudioContext(1,100,44100).createAnalyser(), fd=new Float32Array(an.frequencyBinCount); an.getFloatFrequencyData(fd);
R('a.silentAnalyser', new Set(fd).size===1 && fd[0]===-Infinity);
R('a.notAllUnique', new Set(ch).size < new Set(VANILLA_CH).size+1);   // distinct count never grows
// A4 analyser, byte/float consistency, realtime context playback unaffected
const ctx=new OfflineAudioContext(1,44100,44100), osc=ctx.createOscillator(), an2=ctx.createAnalyser(); osc.connect(an2); an2.connect(ctx.destination); osc.start();
ctx.suspend(0.5).then(()=>{const f=new Float32Array(an2.frequencyBinCount),u=new Uint8Array(an2.frequencyBinCount); an2.getFloatFrequencyData(f); an2.getByteFrequencyData(u);
  const q=f.map(v=>Math.max(0,Math.min(255,Math.trunc(255*(v-an2.minDecibels)/(an2.maxDecibels-an2.minDecibels))))); R('a.byteIsQuantisedFloat', q.every((v,i)=>Math.abs(v-u[i])<=1)); ctx.resume();}); await ctx.startRendering();
```

---------------------------------------------------------------------------------------------------

## Local logic test (what was actually executed)
MSVC `/std:c++20 /W4` compiled `bb_webgl_identity.cc` and `bb_audio_noise.cc` unchanged against shim headers (std::span for `base::span`, a faithful copy of `ComputeImageSizeInBytes`, the real `bb_profile.h`, and the `BB-PURE` block of the core author's `bb_profile.cc` for `Hash32`/`UnitNoise`) with zero warnings in my files. Properties checked and passing: pinned/ignored parameter rules (non-integral, wrong count, out of range, other helper's pname), unmasked strings; RGBA 64x32 read: max |delta| = 1, alpha unchanged, 2.9% of colour bytes changed, transparent pixel untouched, idempotent, sub-rectangle read == region of full read, different seed differs, <16 pixels untouched, `canvas.level=0` inert, premultiplied pixels stay `colour <= alpha`, RGB with row padding + SKIP_ROWS/SKIP_PIXELS/ROW_LENGTH never writes outside the pixel rows, out-of-framebuffer pixels untouched, float format ignored; audio: all non-zero samples change by exactly 1 ULP (max relative 1.188e-7), zero/inf/NaN preserved, distinct-value count of a 441-value periodic signal stays 441, different seed => different factor, `PerturbSamples` equals `PerturbRenderedBuffer`. This does NOT validate the Chromium-side integration.
