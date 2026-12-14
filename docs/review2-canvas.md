# review2-canvas: adversarial compile-and-runtime review of patches 10-canvas, 11-rects and the 4 new canvas/geometry files

Reviewer group "canvas" (worktree wt-r-canvas, removed after the review). Tag 159.0.8154.59.
NOBODY compiled Chromium. Every statement is one of: "symbol verified at <file:line>", "signature verified",
"executed" (a stand-alone MSVC harness, section 5), or UNVERIFIED because <reason>. The words "it compiles" are not used.

Owned: patches/10-canvas.patch, patches/11-rects.patch, files/.../core/html/canvas/bb_canvas_noise.{h,cc},
files/.../core/geometry/bb_geometry_noise.{h,cc}. Not edited: bb_profile.h (binding), any other patch.

## 0. Result in one paragraph

No compile, link, gn, dep-rule or plugin defect was found by reading every declaration the 4 files and 8 hunks rely on (list in
section 2). One robustness defect was fixed in bb_canvas_noise.cc (a null `StaticBitmapImage::Create()` result could turn a readable
canvas into "no image"). patches/10 and 11 were NOT regenerated (no change needed). The whole series still applies in order on a
pristine tag (section 6). Open behaviour findings (not defects of the build): float ImageData is a bypass, rect noise flips exact
`<=` boundary checks, ExtendedTextMetrics and a few non-DOM read-backs are not covered (section 4/7).

## 1. Method

* Own sparse worktree of the tag (core.autocrlf=false), `files/` copied over, patches 10 and 11 applied with `git apply`.
  Later widened to core/, modules/, platform/fonts/ to grep callers.
* Skia is a DEPS repo: `skia_revision` = 0426edc17189413179d678b2cb18ba27d97a364b (DEPS:325). Fetched as text from
  https://chromium.googlesource.com/skia/+/0426edc17189413179d678b2cb18ba27d97a364b/<path>?format=TEXT :
  include/core/{SkImageInfo,SkData,SkColorType,SkAlphaType,SkColorSpace,SkPixmap,SkImage}.h, src/core/SkImageInfo.cpp, src/core/SkData.cpp.
* cc/paint/paint_image.{h,cc}, ui/gfx/hdr_metadata.h, build/config/unsafe_buffers_paths.txt via `git show HEAD:<path>`.
* base/containers/span.h read from the reference clone (base/ is in its sparse set).

## 2. Symbols and shapes verified (all "verified by reading the declaration")

Skia at 0426edc1:
* `SkImageInfo::Make(int w, int h, SkColorType, SkAlphaType, sk_sp<SkColorSpace>)` : SkImageInfo.h:239-240. Same 5-argument call exists at
  core/html/canvas/image_data.cc:386-388 (`GetSkPixmap`).
* `SkColorInfo::refColorSpace() const` : SkImageInfo.h:145 (same call at platform/image-encoders/image_encoder_utils.cc:69).
* `SkImageInfo::colorInfo()` :410, `colorType()` :379, `width()` :371, `height()` :377, `isEmpty()` :405, `minRowBytes()` :523,
  `computeByteSize(size_t)` :574, `static ByteSizeOverflowed(size_t)` :594 (== SIZE_MAX). Same calls at platform/graphics/image_data_buffer.cc:82-84.
* `computeByteSize` returns SIZE_MAX when the result exceeds INT32_MAX (SkImageInfo.cpp:108-121), so `ByteSizeOverflowed` also rejects >= 2 GB.
* `SkData::MakeZeroInitialized(size_t)` SkData.h:127 / SkData.cpp:154; `void* writable_data()` SkData.h:70. Same use at image_data_buffer.cc:90-91.
  Allocation is `::operator new` (SkData.cpp:118): OOM terminates, exactly like the vanilla ImageDataBuffer.
* `kRGBA_8888_SkColorType` SkColorType.h:48, `kBGRA_8888_SkColorType` :56, `kUnpremul_SkAlphaType` SkAlphaType.h:30.
* SkColorSpace.h / SkData.h / SkImageInfo.h exist at that revision (the includes in bb_canvas_noise.cc).

cc / blink platform:
* `PaintImage::readPixels(const SkImageInfo&, void*, size_t, int, int) const` cc/paint/paint_image.h:296; `GetSkImageInfo(AuxImage = kDefault) const` :310;
  `explicit operator bool` :329; `IsPaintWorklet()` :336. Implementation cc/paint/paint_image.cc:153-177 (texture-backed and cached-image branches;
  the `reinterpret_as_srgb_` CHECK needs a null or sRGB destination colour space, which `GetSkImageInfo()` already reports, so our `dst_info` satisfies it).
* `Image::PaintImageForCurrentFrame()` platform/graphics/image.h:295 (public); `Image::Size()` :148; `StaticBitmapImage::Orientation()` static_bitmap_image.h:102;
  `GetHdrMetadata()` :120 (public); `Create(sk_sp<SkData>, const SkImageInfo&, const gfx::HDRMetadata&, ImageOrientation)` :33-37, defined static_bitmap_image.cc:30-39
  (calls `SkImages::RasterFromData(info, data, info.minRowBytes())`; our `row_bytes` equals `dst_info.minRowBytes()`).
* `UnacceleratedStaticBitmapImage::Create(sk_sp<SkImage>, ...)` returns nullptr for a null image (unaccelerated_static_bitmap_image.cc:30-35): see defect D1.
* `ImageEncoderUtils::GetColorInfoForEncoder(const SkColorInfo&, const gfx::HDRMetadata&)` PLATFORM_EXPORT static, image_encoder_utils.h:30, .cc:59-99.
  For an 8-bit input it returns the same colour type, `kUnpremul_SkAlphaType` and the same colour space, so the noised copy is a fixed point of it:
  `ImageDataBuffer` (image_data_buffer.cc:76-104) therefore takes the `peekPixels` branch (no third copy, no DLOG, image_data_buffer.cc:120).
* `gfx::HDRMetadata::IsEmpty() const` ui/gfx/hdr_metadata.h:93.
* `ImageData::IsBufferBaseDetached()` image_data.h:192, `GetSkColorType()` :194, `RawByteSpan() const` -> `base::span<uint8_t>` :198 (impl image_data.cc:369-381,
  CHECK only when detached; we test it first), `width()/height()` :182-183.
* base::span: `UNSAFE_BUFFER_USAGE span(It, StrictNumeric<size_type>)` span.h:1075; deduction guide `span(It, EndOrSize)` span.h:1557-1559
  (`MaybeStaticExt<size_t>` = dynamic_extent), so `base::span(uint8_t*, size_t)` deduces `span<uint8_t>`; same idiom base/files/memory_mapped_file_posix.cc:129;
  `subspan(StrictNumeric offset, StrictNumeric count)` :1319-1332 (CHECKs `offset <= size && count <= size - offset`); `operator[]` is CHECKed.
  `UNSAFE_BUFFERS(...)` is variadic (compiler_specific.h:1074-1081), commas inside are fine.
* `-Wunsafe-buffer-usage`: build/config/unsafe_buffers_paths.txt checks `.buffers,libc,unique_ptr` and re-enables `+third_party/blink/`, so the new files ARE checked.
  They contain no pointer arithmetic, no indexing of raw pointers, no libc call: only span indexing/subspan and one `UNSAFE_BUFFERS(span(ptr, size))` with a SAFETY comment.
  No hunk adds pointer arithmetic to the touched existing files.
* `DOMRect::setX/setY` dom_rect.h:37-38 (double), `DOMRectReadOnly::x()/y()/width()/height()` const dom_rect_read_only.h:35-38, `DOMRect::FromRectF` dom_rect.cc:24,
  `DOMRectList::length() const` / `item(unsigned)` (null on out of range) dom_rect_list.cc:39-47, the templated and QuadF constructors dom_rect_list.h.
* `TextMetrics::TextMetrics(ShapedText&)` text_metrics.cc:71-81 (patched); `width_` is read only by the getter text_metrics.h:67 (grep of core/html/canvas, modules/canvas).
* Callers: `BaseRenderingContext2D::measureText` base_rendering_context_2d.cc:2261-2262 is the only `MakeGarbageCollected<TextMetrics>(ShapedText&)` outside tests;
  `GlyphRun::textMetrics` (glyph_run.cc:29) uses the other constructor.
* DEPS: renderer/DEPS `+base/compiler_specific.h`, `+base/containers/span.h`, `+ui/gfx/hdr_metadata.h`, `+third_party/blink/renderer/platform`;
  core/DEPS `+base/memory/scoped_refptr.h`, `+third_party/blink/public/common`, `+third_party/skia/include`, `+third_party/blink/renderer/core`, `-...renderer/modules`;
  modules/DEPS:20 `+third_party/blink/renderer/core` (base_rendering_context_2d.cc includes the core header). No new include is rejected.
* GN: `canvas/bb_canvas_noise.{cc,h}` in `blink_core_sources_html` (core/html/build.gni), `bb_geometry_noise.{cc,h}` in `blink_core_sources_geometry`
  (core/geometry/build.gni); both lists are consumed by core/BUILD.gn:310,312 via `rebase_path(..., "", "<dir>")`. `core/BUILD.gn:435` depends on the blink common component.
  CORE_EXPORT is on all 5 cross-target functions (core_export.h defines it; the only cross-target caller is modules/canvas -> bb_canvas::MaybeNoiseImageData).
* No identifier clash: `bb_canvas` / `bb_geometry` do not exist elsewhere in the tree; inside `blink::bb_canvas` the name `bb` resolves to `blink::bb` (bb_profile.h).

UNVERIFIED: that clang accepts the files (no compiler); that `gn check` accepts `bb_profile.h` from core (the header is added to `//third_party/blink/public/common:headers`
by patch 01 and `:common` has `public_deps` on it; patch 01 belongs to another group).

## 3. Entry points

| Surface | Class that implements it | Hooked? |
|---|---|---|
| `CanvasRenderingContext2D.getImageData` | override `getImageDataInternal` (canvas_rendering_context_2d.cc:741) calls `BaseRenderingContext2D::getImageDataInternal` (:753) | yes (base) |
| `OffscreenCanvasRenderingContext2D.getImageData` (window or worker) | derives `BaseRenderingContext2D` (offscreen_canvas_rendering_context_2d.h:28-30), NO override (grep of `getImageDataInternal`: base.h:167, canvas_rendering_context_2d.h:223 only) | yes, same function |
| `HTMLCanvasElement.toDataURL` (2D, WebGL, WebGPU, bitmaprenderer, transferred-offscreen frame) | `ToDataURLInternal` right after `Snapshot()` (html_canvas_element.cc:1472, hook at :1487) | yes |
| `HTMLCanvasElement.toBlob` | `CanvasAsyncBlobCreator` ctor | yes |
| `OffscreenCanvas.convertToBlob` | `OffscreenCanvas::convertToBlob` (offscreen_canvas.cc:560) builds the same `CanvasAsyncBlobCreator` (:613) | yes, in the worker too |
| `HTMLCanvasElement::ImageSourceURL()` (context menu "save image", AX) | calls `ToDataURLInternal` | yes (the saved image carries the noise; invisible) |
| `measureText().width` (window + OffscreenCanvas) | `BaseRenderingContext2D::measureText` -> `TextMetrics(ShapedText&)` | yes |
| `Element.getBoundingClientRect` | IDL `ImplementedAs=GetBoundingClientRectForBinding` (element.idl:148) | yes (binding only) |
| `Element.getClientRects` | element.cc:3487 (the early `rects.empty()` return is an empty list, nothing to noise) | yes |
| `Range.getBoundingClientRect/getClientRects`, `Selection` ranges, `CaretPosition.getClientRect`, `OpaqueRange.*` | all end in `Range::getBoundingClientRect/getClientRects` (caret_position.cc:41, opaque_range.cc:154,165): noised exactly once, no double noise | yes |
| internal callers of `GetBoundingClientRect()`, `BoundingRect()`, `GetClientRectsNoAdjustment()` | not touched (grep of core, modules, platform: no other caller of the two binding functions) | n/a (correct) |

Not covered (all read-back or geometry paths that bypass the noise; none owned by me):
* `getImageData(..., {pixelFormat: "rgba-float16" | "rgba-float32"})` returns un-noised floats (bb_canvas_noise.cc, `MaybeNoiseImageData`, deliberate, see D2).
* float16 / HDR / non-8888 canvases in the encode paths are returned un-noised (`MaybeNoiseBitmap`, deliberate).
* `new VideoFrame(canvas)` + `copyTo()`, `createImageBitmap` -> `VideoFrame`, `canvas.captureStream()` + MediaRecorder expose pixels without passing through these hooks.
* `IntersectionObserverEntry`, `ResizeObserverEntry.contentRect`, SVG `getBBox`, `getBoxQuads` (already known, patch-review.md 3.4).
* `ShapedText.width`, `GlyphRun.width`, `GlyphRun.textMetrics().width`, `TextMetrics.getSelectionRects` exist only with RuntimeEnabled `ExtendedTextMetrics`
  (runtime_enabled_features.json5:3004-3008: status "experimental", origin trial with third-party allowed), so a page with an OT token sees the real width.
* WebGL `readPixels` / WebGPU map-readback (other groups).

## 4. Semantics, proofs

Private copy only / never displayed:
* getImageData: noise runs on the `ImageData` that `ValidateAndCreate` just allocated (base_rendering_context_2d.cc:1497-1499); `snapshot` is only passed to
  `readPixels` and `Size()`. The canvas surface is never written.
* Encode paths: `MaybeNoiseBitmap` reads the snapshot with `PaintImage::readPixels` into a NEW zero-initialised `SkData` and wraps that in a NEW
  `UnacceleratedStaticBitmapImage`; the snapshot (possibly sharing memory with the live surface) is not written. The noised image is only given to the encoder,
  never to a draw call, so no premultiplied pixel is ever produced. Premultiplied invariant (colour <= alpha): not applicable, every buffer that is noised is
  UNPREMULTIPLIED (ImageData::GetSkPixmap uses `kUnpremul_SkAlphaType`, image_data.cc:386; `dst_info` is `kUnpremul_SkAlphaType`), and alpha is never written
  (executed, section 5).
* Inert: `GetProfile()` null or `canvas.level == 0` -> `CanvasNoiseProfile()` null -> `MaybeNoiseBitmap` returns its argument (a move in, a move out; no copy, no
  allocation) and `MaybeNoiseImageData` returns before touching anything. Rects: `RectNoiseProfile()` null -> early return.

Determinism:
* Pure function of (seed, absolute x, absolute y, channel); no state, no clock, no RNG. `ApplyCanvasNoise` is a projection (LSB := hash bit), executed idempotent.
* Sub-rectangle read == matching region of the full read: executed 4000 random cases (section 5), origins from -1500..1500 and extreme values
  (INT32_MIN/INT32_MAX, uint32 wrap), padded rows, exact-size buffers.
* toDataURL / toBlob / getImageData agree: all three call the same primitive with the same key and absolute coordinates (0,0 for whole-canvas exports).
  The only residual difference is the colour conversion Skia performs (sRGB canvas: none), so for sRGB canvases the noised LSBs match bit for bit.
* Worker == main thread: no thread-dependent input; `GetProfile()` is a function-local static (bb_profile.cc:489-501).

Size / flat-colour rule: the 16-pixel rule is on the CANVAS size (so a sub-rect read stays equal to the full read). A flat 4x4 canvas is unchanged for
21.6 % of seeds (the expected change count is 1.5); larger canvases always differ (flat 64x64: 3.13 % of the colour channels change, max |delta| = 1).

Encoders: the noised image is RGBA_8888 + unpremul + the encoder colour space, i.e. a fixed point of `GetColorInfoForEncoder`; `CanvasAsyncBlobCreator`
(`target_color_info.makeAlphaType(...) != colorInfo` is false -> no conversion, canvas_async_blob_creator.cc:200-209), progressive/idle PNG/JPEG, off-thread encode
and the `max_dimension` clamp (:227-231) all consume `src_data_` from `skia_image_->peekPixels` exactly as before. JPEG/WebP/PNG encoders accept RGBA_8888 unpremul
(it is what `getImageData`-based exports already use). A 1-LSB change on 1/32 of the channels cannot change the container structure.
`HTMLCanvasElement::toDataURL` on a WebGL canvas: `Snapshot()` is unchanged, `MaybeNoiseBitmap` only post-processes its result and falls back to the original image
on any failure (null, paint worklet, F16/HDR/exotic format, overflow, readback failure, and now also a failed raster wrap).

Cost, 4K canvas (executed, MSVC /O2, this dev machine, random RGBA with ~1/3 alpha-0 pixels):
the noise pass over 3840x2160 (8.3 Mpx) = 62 to 80 ms in two runs (7-10 ns/px, includes span bounds checks). Chromium's clang build is expected to be the same order or faster.
On top: one `readPixels` into a 33 MB buffer (vanilla getImageData and vanilla toDataURL already pay that conversion; vanilla toBlob of a premultiplied canvas
does NOT copy, so toBlob gains one 33 MB allocation + the pass). Typical fingerprint canvases (<= 500x200) cost about 1 ms. A 16384x16384 canvas would add a
1 GB temporary to toBlob (vanilla: none): accepted, not optimised (D5).

Rect / measureText:
* Offsets: `(Hash32(seed, 'RECT', ctx) % 104 + 1) * 2^-20` px, executed over 600000 (seed, ctx) pairs: range [9.54e-07, 9.918e-05], always on the 2^-20 grid, never 0.
* `right - left == width` and `a.right == b.left` stayed exact in 2 000 000 random multiples of 1/64 px up to +-50000 px (executed, 0 violations): sums stay exact in a double.
* Noise lives on the freshly allocated `DOMRect` objects (`DOMRect::FromRectF`, `DOMRectList` ctor) after layout; a new object is built on every call, so offsets never accumulate.
  `TextMetrics::width_` has no reader except the getter, so no layout, shaping, cluster or hit-test code sees the noised value; `fillText` does not use `TextMetrics`.
* Layout cannot become nondeterministic: no hook writes to any Blink object other than the script-visible result.

## 5. Executed: stand-alone MSVC harness (not shipped)

Built in a temp dir from the SHIPPED text of `ApplyCanvasNoise` (extracted between the anonymous-namespace constants and `MaybeNoiseImageData`), the shipped
BB-PURE `Hash32`, the shipped geometry constants/`OffsetFor`, and a `base::span` stub with the same CHECK semantics as the real `subspan` / `operator[]`
(abort on violation). `cl /std:c++20 /O2 /W4`, Visual Studio 18 vcvars64. Result: ALL PASS.
* 4000 random (width 1..70, height 1..40, row padding 0..32 bytes, exact-size buffer + 8 guard bytes, random alpha incl. all-255 and many 0, random origin) cases:
  alpha unchanged; `|delta| <= 1` per channel; alpha-0 pixels unchanged; row padding and guard bytes untouched; idempotent; random sub-rectangle equals the same
  region of the full buffer; no span CHECK abort (so the `(height-1) * row_bytes + pixel_bytes <= size` guard and `subspan` arithmetic are correct).
* 8 degenerate argument sets (width/height 0 or negative, row_bytes < width*4 or 0, buffer too small for the rows, empty span): return without abort.
* Seeds 1 and 2 give different output; flat 64x64: 3.13 % of the colour channels changed.
* 4K pass: 62.0 / 79.8 ms (two runs). Rect offsets and adjacency: see section 4.
This proves the arithmetic of the shipped primitive; it does not prove that the surrounding Blink/Skia calls compile.

## 6. Series check

`git apply --cached` of all 13 patches, in `patches/series` order, on a temporary index of the pristine tag (every patch applied on top of the previous one),
`--whitespace=error` for 10 and 11: all OK, 13/13, after my edit (only files/ changed). BB-BEGIN/BB-END balanced: patch 10 = 7/7, patch 11 = 9/9; the 4 new
files have no markers, LF only, ASCII only. No patch file was regenerated.

## 7. Defects and decisions

| id | class | file | status |
|---|---|---|---|
| D1 | nit (robustness) | bb_canvas_noise.cc `MaybeNoiseBitmap`, last statement | FIXED. `StaticBitmapImage::Create(sk_sp<SkData>, ...)` returns nullptr when `SkImages::RasterFromData` fails (static_bitmap_image.cc:36-38 -> unaccelerated_static_bitmap_image.cc:30-35). The old code returned that null: `toDataURL` would yield "data:,", `toBlob` would call the callback with null. Now the original image is returned (the inert path). |
| D2 | behaviour (bypass) | bb_canvas_noise.cc `MaybeNoiseImageData` | NOT fixed. `getImageData(.., {pixelFormat:"rgba-float32"/"rgba-float16"})` returns the real, un-noised values. Fixing needs typed float access plus a float16 converter; neither API was verified at this tag and nothing can be compiled, so a half fix (float32 only) was rejected. Exact fix when wanted: in `MaybeNoiseImageData` handle `kRGBA_F32_SkColorType` by reading each float with `base::FloatFromNativeEndian` over `RawByteSpan()` chunks (base/numerics/byte_conversions.h, UNVERIFIED at this tag), quantise a selected channel with `q = lround(v*255)`, force the LSB with the same hash bits, write `q/255.f`; float16 needs gfx half-float conversion (UNVERIFIED). Practical risk: low, fingerprinting scripts use the default 8-bit array. |
| D3 | behaviour (compat) | bb_geometry_noise.cc `ApplyRectNoise` | NOT changed (design, ENGINE.md rule 5, documented in patch-canvas.md 2.5). The offset is always > 0 and applies to x and y, so right = x+w+off and bottom = y+h+off: exact flush checks `rect.right <= innerWidth`, `rect.bottom <= innerHeight`, `rect.top <= 0`, `rect.left === 0` flip for an element exactly at the edge (full-viewport or fullscreen element, programmatic scroll-to-top). Width/height are untouched, so every size-based layout code is unaffected. Impact on YouTube: size logic uses width/height and IntersectionObserver (un-noised); a boundary flip is transient. If it ever shows up: skip the coordinate when it is exactly 0 (keeps `top`/`left` checks) - it does not help `right`/`bottom`. |
| D4 | behaviour (bypass) | text_metrics.cc / glyph_run / shaped_text | NOT fixed. `ExtendedTextMetrics` (experimental, origin-trial) exposes `ShapedText.width`, `GlyphRun.width` and the glyph-run `TextMetrics.width` un-noised. Not reachable on a default stable-feature profile. Would need hunks in shaped_text.cc/glyph_run.cc (outside the current patch 11 files). |
| D5 | perf | bb_canvas_noise.cc `MaybeNoiseBitmap` | NOT changed. toBlob of a premultiplied canvas gains a full-size temporary (vanilla: none). 4K = 33 MB, 16384^2 = 1 GB (`ByteSizeOverflowed` rejects >= 2 GB and returns the original, i.e. leaves such a canvas un-noised). |
| D6 | semantics | context menu / AX | `ImageSourceURL()` goes through `ToDataURLInternal`, so "Save image as" of a canvas stores the noised pixels. Invisible (+-1 LSB), left as is. |
| D7 | open question | VideoFrame / captureStream | `new VideoFrame(canvas).copyTo(...)`, `canvas.captureStream()` and ImageBitmap->VideoFrame read canvas pixels without passing through these hooks. Needs a hook in modules/webcodecs (another group). |

Everything else listed in the checklist (identifier, namespace, include path, member constness/arity/types, return type, template argument, enum, macro, BUILDFLAG,
IWYU, DEPS, GN sources, export macros, span/CTAD, designated initialisers, banned APIs) was checked and no defect was found.
No `BUILDFLAG`, designated initialiser, `std::hash`, `base::RandUint64`, time or logging call exists in the 4 files.

## 8. Remaining UNVERIFIED

1. A real compile (clang-cl) of the 4 files and the 8 hunks. Highest-risk lines, in order: `UNSAFE_BUFFERS(base::span(ptr, size))` CTAD (verified by declaration, idiom exists in
   base), `StaticBitmapImage::Create(std::move(data), dst_info, hdr_metadata, image->Orientation())` (4-argument overload verified), `ImageEncoderUtils::GetColorInfoForEncoder`.
2. `gn check` of `bb_profile.h` from core (depends on patch 01).
3. Runtime on a GPU-accelerated canvas: `PaintImage::readPixels` on a texture-backed image (same call that `ImageDataBuffer` makes, image_data_buffer.cc:92-93); not run.
4. That no Blink web test or unit test relies on exact encoded bytes WITH a profile (inert without the switch, so vanilla tests are unaffected).
5. YouTube behaviour with rect noise: reasoned, not exercised (section 7 D3).

## 9. Independent verifier pass (group "canvas", worktree wt-v-canvas, removed afterwards)

Role: second, independent reader of the same files. Nothing above was taken on trust; every claim was re-derived from the tree at
159.0.8154.59 or from Skia at the DEPS revision 0426edc17189413179d678b2cb18ba27d97a364b (DEPS:325, fetched as text from
https://chromium.googlesource.com/skia/+/<rev>/<path>?format=TEXT). NOBODY compiled Chromium; wording below is "symbol verified at <file:line>",
"executed" (stand-alone MSVC harness) or UNVERIFIED.

### 9.1 Verdicts on the section 7 defects

| id | verdict | evidence re-derived |
|---|---|---|
| D1 | confirmed, fix correct and complete | static_bitmap_image.cc:30-39 passes `SkImages::RasterFromData(...)` into `UnacceleratedStaticBitmapImage::Create(sk_sp<SkImage>,...)`, which returns nullptr for a null image (unaccelerated_static_bitmap_image.cc:29-36). The fix is `scoped_refptr<StaticBitmapImage> noised = StaticBitmapImage::Create(std::move(data), dst_info, hdr_metadata, image->Orientation()); if (!noised) return image; return noised;`. 4-argument overload verified at static_bitmap_image.h:33-37 (the `Create(PaintImage, ImageOrientation)` overload cannot match 4 arguments); `scoped_refptr::operator bool` is explicit and `if (!x)` is a contextual conversion; both returns are implicit moves. |
| D2 | confirmed (behaviour bypass, accepted) | image_data.cc:343-354 `pixelFormat()` lists kRGBA_F16 / kRGBA_F32; `MaybeNoiseImageData` returns early unless kRGBA_8888. Not fixed: no verified float access API, nothing can be compiled. Practical risk low. |
| D3 | confirmed (design, accepted) | bb_geometry_noise.cc `ApplyRectNoise`: x and y get a strictly positive offset in [9.5e-7, 9.918e-5], width/height untouched, so `right`/`bottom` move too. Additional note (not new class): `Math.ceil(rect.left/top/right/bottom)` of an integer-valued position now gives N+1; `Math.floor`/`Math.round` of non-half values are stable because the offset is positive and < 1e-4. Sizes (the usual `ceil` inputs) are exact. |
| D4 | confirmed (accepted) | runtime_enabled_features.json5:3004-3008 (`ExtendedTextMetrics`: experimental + origin trial, third party allowed); shaped_text.idl:6,10 and glyph_run.idl:6,14 expose `width` under that flag; the glyph-run TextMetrics constructor (text_metrics.cc:73-96 vanilla, `width_ = run_width` at :87) sets the width un-noised. Not reachable without the flag. |
| D5 | confirmed (perf, accepted) | canvas_async_blob_creator.cc:187-199 (vanilla numbering): vanilla keeps a premultiplied image and only converts when colour type/space differ, so the toBlob copy is new. Skia `computeByteSize` returns SIZE_MAX above INT32_MAX (SkImageInfo.cpp:108-121 at the Skia rev), so >= 2 GB canvases fall back to the un-noised path. Executed: 4K pass 33 ms in the verifier harness. A genuine OOM (not overflow) of the temporary aborts the renderer exactly like the vanilla ImageDataBuffer allocation (`SkData::MakeZeroInitialized`). |
| D6 | confirmed (open question) | modules/webcodecs/video_frame.cc builds frames from canvas sources; `copyTo` reads pixels without passing through these hooks. Not owned by this group. |
| D7 | confirmed (nit) | html_canvas_element.cc:1434-1439 `ImageSourceURL()` -> `ToDataURLInternal`; callers: local_frame.cc:3919, hit_test_result.cc:482, editing_utilities.cc:1965 (context menu / drag / copy image). Same cost class as vanilla toDataURL plus the noise pass; saved image carries +-1 LSB noise. |

### 9.2 Re-verified without finding a defect (symbol verified, with the file read in this pass)

* Skia: `SkImageInfo::Make(int,int,SkColorType,SkAlphaType,sk_sp<SkColorSpace>)` SkImageInfo.h:239-240; `SkColorInfo::refColorSpace() const` :145; `SkImageInfo::{colorInfo :410,
  isEmpty :405, width :371, height :377, colorType :379, minRowBytes :523, computeByteSize(size_t) :574, static ByteSizeOverflowed :594}`; `SkData::MakeZeroInitialized(size_t)` SkData.h:127,
  `void* writable_data()` :70; `kRGBA_8888_SkColorType` / `kBGRA_8888_SkColorType` / `kRGB_888x_SkColorType` SkColorType.h:48/56/52.
* base: span deduction guide `span(It, EndOrSize)` span.h:1556-1559 (`MaybeStaticExt<size_t>` = dynamic_extent :356), `span(It, StrictNumeric<size_type>)` UNSAFE_BUFFER_USAGE :1075,
  `subspan(offset, count)` :1319-1332 (CHECKs `offset <= size && count <= size - offset`), `UNSAFE_BUFFERS(...)` is variadic compiler_specific.h:1074-1080.
  `build/config/unsafe_buffers_paths.txt:8,29` checks third_party/blink: the files contain no pointer arithmetic, no libc call, one SAFETY-commented `UNSAFE_BUFFERS(span(ptr, size))`.
* cc: `PaintImage::readPixels(const SkImageInfo&, void*, size_t, int, int) const` paint_image.h:296-300, `GetSkImageInfo()` :310, `explicit operator bool` :329, `IsPaintWorklet()` :336;
  impl paint_image.cc:153-177: the `reinterpret_as_srgb_` CHECK needs a null or sRGB destination colour space, which `dst_info` has because `GetSkImageInfo()` already reports sRGB for such images
  and `GetColorInfoForEncoder` passes the colour space through for 8-bit types (image_encoder_utils.cc:59-99, the F16 branch is not reached).
* Blink: `Image::PaintImageForCurrentFrame()` is public (image.h:79 `public:` ... :295, `protected:` :347); `StaticBitmapImage::GetHdrMetadata()` / `Orientation()` public;
  `ImageEncoderUtils::GetColorInfoForEncoder` is already called from core (canvas_async_blob_creator.cc:187, vanilla numbering); `ImageData::{width,height,GetSkColorType,IsBufferBaseDetached,RawByteSpan}` image_data.h:182-198
  (`RawByteSpan()` CHECKs only when detached, tested first); `DOMRect::{setX,setY}` dom_rect.h:37-38; `DOMRectList::{length() const, item(unsigned)}` dom_rect_list.h (item returns `DOMRect*`).
* Includes / DEPS: core/DEPS:106 `+third_party/blink/public/common`, :112 `+third_party/blink/renderer/core`, :114 `+third_party/skia/include`, `+base/memory/scoped_refptr.h`;
  renderer/DEPS `+base/compiler_specific.h`, `+base/containers/span.h`, `+ui/gfx/hdr_metadata.h`, `+third_party/blink/renderer/platform`. core/geometry has no DEPS file.
* GN: `bb_profile.h` is a `sources` entry of `source_set("headers")` (patch 01, public/common/BUILD.gn:122-125 region), `component("common")` public_deps it; core/BUILD.gn:435 depends on
  `//third_party/blink/public/common`; core/BUILD.gn:310,312 consume `blink_core_sources_geometry` / `blink_core_sources_html` (the new lists, both in the owned build.gni files).
* Entry points: `Element.getBoundingClientRect` is `ImplementedAs=GetBoundingClientRectForBinding` (element.idl:148), `getClientRects` is element.idl:147; grep over core, modules, platform:
  the only C++ callers of `Range::getBoundingClientRect/getClientRects` are OpaqueRange (opaque_range.cc:154,165) and CaretPosition (caret_position.cc:41), each noised exactly once;
  `MakeGarbageCollected<CanvasAsyncBlobCreator>` appears only in html_canvas_element.cc:1596 and offscreen_canvas.cc:613; `getImageDataInternal` has exactly one non-override body
  (base_rendering_context_2d.cc:1363) and one forwarding override (canvas_rendering_context_2d.cc:741-753); `MakeGarbageCollected<TextMetrics>(ShapedText&)` only at
  base_rendering_context_2d.cc:2262 (glyph_run.cc:29 uses the 6-argument constructor).
* Encoders: Skia at the rev handles RGBA_8888 and BGRA_8888 in SkPngRustEncoderImpl.cpp:149-150 (and the JPEG/WebP encoders take the same pixmaps as the vanilla `getImageData` export).
* Texture-backed read-back: `MailboxTextureBacking::readPixels` CHECKs `thread_checker_` (mailbox_texture_backing.cc:87-96); `MaybeNoiseBitmap` calls it on the same thread and for the same image that the vanilla
  `ImageDataBuffer` would read (toDataURL: main thread; toBlob: after `MakeUnaccelerated()`, so a CPU image). `AcceleratedStaticBitmapImage::PaintImageForCurrentFrame()` is idempotent (accelerated_static_bitmap_image.cc:355-370).
* Series: all 13 patches applied in series order to a temporary index of the pristine tag (`git apply --cached --whitespace=error`): 13/13 OK, executed after my edit; no patch was regenerated.

### 9.3 Executed: independent MSVC harness (not shipped)

Fresh code, shipped text of `ApplyCanvasNoise` and the shipped `Hash32` (copied by script from the two files), a `base::span` stub with the CHECK semantics of span.h at the tag.
`cl /std:c++20 /O2 /W4`: ALL PASS. 6000 random buffers (width 1..40, height 1..30, row padding 0..24, exact-size buffer with 16-byte canaries on both sides, random alpha incl. 0 and 255,
origins -3000..3000, random seeds): canaries and row padding untouched, alpha untouched, every colour delta in {-1,0,+1}, alpha-0 pixels untouched, idempotent, random sub-rectangle equals the same
region of the full buffer (so also getImageData(sx, sy, ...) == region of getImageData(0, 0, ...)). 13 hostile argument sets (zero/negative sizes, row_bytes 0, row_bytes < width*4, rows that do not fit,
row_bytes = SIZE_MAX with 1 and 2 rows, INT_MAX x INT_MAX, empty span, origins INT32_MIN/INT32_MAX): return without a CHECK abort. 1024x1024 opaque random: 3.118 % of the colour channels change
(expected 3.125 %); different seeds give different output; 3840x2160 pass: 33.4 ms.

### 9.4 Defect found and fixed in this pass

| id | class | file | status |
|---|---|---|---|
| V1 | behaviour (bypass) | files/.../core/html/canvas/bb_canvas_noise.cc `MaybeNoiseBitmap`, colour-type filter | FIXED. The filter accepted only kRGBA_8888 and kBGRA_8888. GPU-backed canvases without alpha use the shared-image formats RGBX_8888 / BGRX_8888 (WebGL `{alpha:false}`: drawing_buffer.cc:1699-1702), and `ToClosestSkColorType` maps both to `kRGB_888x_SkColorType` (components/viz/common/resources/shared_image_format_utils.cc:147-150). `MailboxTextureBacking` reports exactly that type (mailbox_texture_backing.cc:25-29), so `toDataURL()` / `toBlob()` of such a canvas returned the REAL, un-noised pixels. Fix: add `src_info.colorType() != kRGB_888x_SkColorType` to the accepted set. The destination is still RGBA_8888 + unpremultiplied (alpha 255), `PaintImage::readPixels` already converts to that (the same destination type `getImageData` uses on GPU canvases), and any read-back failure still falls back to the original image. Symbol verified: SkColorType.h:52 at the Skia rev. 2D canvases are unaffected (their N32 formats are RGBA/BGRA with an opaque or premul alpha type: canvas_2d_color_params.cc:23-31). |

### 9.5 Still UNVERIFIED after this pass

1. A real clang-cl compile of bb_canvas_noise.cc, bb_geometry_noise.cc and the 8 hunks (no compiler for Chromium); everything above is by reading declarations.
2. Runtime of `PaintImage::readPixels` into RGBA_8888 unpremul from an RGBX/BGRX texture (new in V1; same destination type as getImageData on GPU canvases, failure falls back to the original image).
3. `gn check` of `bb_profile.h` from core (depends on patch 01, another group).
4. Exact YouTube behaviour with rect noise (reasoned, not exercised).
