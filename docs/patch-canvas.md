# patch-canvas: canvas read-back noise (10), ClientRects + measureText noise (11)

Role: patch author "canvas". Tag 159.0.8154.59. Status: both patches `git apply --check` clean on a pristine sparse checkout of the tag
(`wt-verify-canvas`, series order 10, 11, with `files/` copied over). Nothing here was compiled (nobody can); every symbol below was
grep-verified in the tree unless marked UNVERIFIED. Series file: `patches/series.canvas`.

Binding inputs honoured: ENGINE.md rules 1-8 (inert without a profile, deterministic, same everywhere, native-looking, small noise,
minimal diff with `BB-BEGIN/BB-END`, build hygiene, no logging), `bb_profile.h` (not edited, nothing renamed), DESIGN-INPUT 2.1 / 2.4.

## 0. Files

| Kind | Path |
|---|---|
| NEW (files/) | `third_party/blink/renderer/core/html/canvas/bb_canvas_noise.{h,cc}` (namespace `blink::bb_canvas`) |
| NEW (files/) | `third_party/blink/renderer/core/geometry/bb_geometry_noise.{h,cc}` (namespace `blink::bb_geometry`) |
| patch 10 | `core/html/build.gni`, `core/html/canvas/html_canvas_element.cc`, `core/html/canvas/canvas_async_blob_creator.cc`, `modules/canvas/canvas2d/base_rendering_context_2d.cc` |
| patch 11 | `core/geometry/build.gni`, `core/dom/element.cc`, `core/dom/range.cc`, `core/html/canvas/text_metrics.cc` |

Why the helper lives in `core/`, not `modules/canvas/`: two of the three hooks (`html_canvas_element.cc`, `canvas_async_blob_creator.cc`)
are in core, and `third_party/blink/renderer/core/DEPS` has `-third_party/blink/renderer/modules`; `modules/DEPS` has `+third_party/blink/renderer/core`
so the modules hook can call the core helper. `core/html/build.gni` is outside the ownership list but is the only place that lists
`core/html/canvas/*.cc` (2 lines, marked `# BB-BEGIN canvas`): see open question 1.

## 1. Patch 10-canvas.patch: canvas read-back noise

### 1.1 Algorithm (`bb_canvas::ApplyCanvasNoise`)

Projection noise keyed on ABSOLUTE canvas coordinates, copy-on-read, unpremultiplied RGBA8 bytes:

* For each pixel with `alpha != 0`: `h = Fmix32(row_key ^ (X * 0x85EBCA77))`, `row_key = Fmix32(key + Y * 0x9E3779B1)`,
  `key = Hash32(seed, kSaltCanvas, 'PIXL')`. X, Y are canvas coordinates (getImageData: `sx + i`, `sy + j`; exports: `i`, `j`), uint32 wrap-around.
  `Fmix32` is the MurmurHash3 32-bit finalizer (portable, no `std::hash`). Odd multipliers make X -> value a bijection per row.
* Channel `c` in {R,G,B} is selected when bits `[5c, 5c+4)` of `h` are 0 (1 in 16); its LSB is then forced to bit `5c+4` of `h`:
  `p' = (p & 0xFE) | bit`. Effects: |p'-p| <= 1; about 1/32 of the RGB channels actually change (measured 3.15 % in the local test);
  alpha never touched; alpha == 0 pixels never touched.
* Idempotent (`f(f(v)) == f(v)`): CreepJS `getPixelMods` (read, redraw at the same x,y, read) sees 0 modified pixels; any sub-rectangle read equals
  the matching region of a full read (coordinates are canvas coordinates, never read-window coordinates).
* Single O(n) pass, one `Hash`-free inner loop (2 multiplies + finalizer per pixel, alpha tested first), no allocation.
* Size rule: canvases (bitmaps) with fewer than 16 pixels are never touched (`kMinNoisedPixels`), whatever part is read. The rule is on the canvas, not
  on the read window, so a 1x1 read from a big canvas is consistent with the full read, while the 1x1 / 3x3 feature-test canvases that libraries use stay exact.
* Premultiplied vs unpremultiplied (read from the code): `getImageData()` always returns UNPREMULTIPLIED data (`ImageData::GetSkPixmap()` builds
  `kUnpremul_SkAlphaType`, image_data.cc:383) and the encoders get UNPREMULTIPLIED data (`ImageEncoderUtils::GetColorInfoForEncoder` always returns
  `kUnpremul_SkAlphaType`, image_encoder_utils.cc:68). The noise is applied to those unpremultiplied bytes AFTER Skia's own premul->unpremul conversion
  (`PaintImage::readPixels`), so it never creates an invalid premultiplied pixel and never runs in premultiplied space. Every unpremultiplied RGB triple is valid
  at any alpha, so semi-transparent pixels (antialiased text on a transparent canvas) are perturbed too; DESIGN-INPUT 2.1 proposed alpha==255 only, which
  would leave transparent-background text scenes unprotected. Round trips of semi-transparent pixels are already lossy in vanilla Chrome (premul rounding), so no
  detector can use them.
* Not perturbed: float16 ImageData / HDR / other non-8-bit canvases (left exact; 8-bit RGBA, BGRA and RGB_888x ARE perturbed on the encode paths), `alpha == 0`, canvases < 16 px.

### 1.2 Hooks (all marked `BB-BEGIN canvas`)

| Where | What |
|---|---|
| `modules/canvas/canvas2d/base_rendering_context_2d.cc` `BaseRenderingContext2D::getImageDataInternal` (end of the `if (snapshot)` block, after `readPixels`) | `bb_canvas::MaybeNoiseImageData(image_data, sx, sy, snapshot->Size().width(), snapshot->Size().height())`. `sx, sy` are the normalised (negative sw/sh already folded) origin. Shared by `CanvasRenderingContext2D` (its override calls the base, canvas_rendering_context_2d.cc:741-753) and `OffscreenCanvasRenderingContext2D` (no override). The `ImageData` is the private copy being returned; the canvas bitmap is never written. |
| `core/html/canvas/html_canvas_element.cc` `HTMLCanvasElement::ToDataURLInternal` (right after `Snapshot(source_buffer)`) | `image_bitmap = bb_canvas::MaybeNoiseBitmap(std::move(image_bitmap))`. Also covers `toDataURL` on a WebGL canvas (same `Snapshot()` path) and `ImageSourceURL()`. |
| `core/html/canvas/canvas_async_blob_creator.cc` `CanvasAsyncBlobCreator::CanvasAsyncBlobCreator` (right after `image_ = image->MakeUnaccelerated()`) | `image_ = bb_canvas::MaybeNoiseBitmap(std::move(image_))`. The creator is the single funnel for `HTMLCanvasElement::toBlob` (html_canvas_element.cc:1588 at the tag) and `OffscreenCanvas::convertToBlob` (offscreen_canvas.cc:560 ff, window or worker). `skia_image_`, `src_data_` and the encoder thread then work on the noised copy. |
| `core/html/build.gni` | adds `canvas/bb_canvas_noise.{cc,h}` to `blink_core_sources_html`. |

`MaybeNoiseBitmap(image)`: returns `image` itself when inert (no profile, `canvas.level == 0`, null, paint-worklet, float16/HDR/other non-8-bit (RGBA/BGRA/RGB_888x are handled), < 16 px,
read-back failure, allocation overflow). Otherwise `PaintImage::readPixels` into a NEW zero-initialised `SkData` as `kRGBA_8888 + kUnpremul +` the encoder colour space,
noise it in place, and wrap it with `StaticBitmapImage::Create(sk_sp<SkData>, SkImageInfo, HDRMetadata, ImageOrientation)` (an `UnacceleratedStaticBitmapImage`).
The result already has the encoder's target colour info, so `ImageDataBuffer` and the creator take their no-conversion branch (no third copy, no `DLOG` warning).
The original snapshot (possibly sharing memory with the live canvas surface) is only read.

Read-back paths checked and not hooked: `ImageBitmap` / `transferToImageBitmap` / `createImageBitmap` expose no pixels (only via draw + getImageData, covered);
`image_bitmap_rendering_context.cc:311` readPixels is the display path. WebGL `readPixels` belongs to the WebGL author (their patch has its own helper `bb_webgl::PerturbReadPixels`,
not this one; see open question 3 about agreeing with it).

### 1.3 Symbols verified (all at tag 159.0.8154.59)

| Symbol | Found in |
|---|---|
| `blink::bb::GetProfile`, `Profile::{seed, canvas.level, rects.level}`, `Hash32(uint32,uint32,uint64)`, `kSaltCanvas`, `kSaltRects` | `files/third_party/blink/public/common/bb/bb_profile.h` (read, unchanged) |
| `ImageData::{GetSkColorType, IsBufferBaseDetached, RawByteSpan, width, height}` (all public) | `core/html/canvas/image_data.h` (public section), `image_data.cc:356-389` |
| `StaticBitmapImage::Create(sk_sp<SkData>, const SkImageInfo&, const gfx::HDRMetadata&, ImageOrientation)`, `Orientation()`, `GetHdrMetadata()` (public) | `platform/graphics/static_bitmap_image.h:33-37,102,120`; impl `static_bitmap_image.cc:30-39` |
| `Image::PaintImageForCurrentFrame()` (public, non-const), `Image::Size()` | `platform/graphics/image.h:295,148` |
| `PaintImage::{operator bool, IsPaintWorklet, GetSkImageInfo, readPixels(info, ptr, rowBytes, x, y)}` | same calls in `platform/graphics/image_data_buffer.cc` (ctor) and base_rendering_context_2d.cc:1512; `PaintImage` alias: `platform/graphics/paint/paint_image.h` |
| `ImageEncoderUtils::GetColorInfoForEncoder(const SkColorInfo&, const gfx::HDRMetadata&)` (PLATFORM_EXPORT, static) | `platform/image-encoders/image_encoder_utils.h:30`, `.cc:59-99` |
| `gfx::HDRMetadata::IsEmpty()` | used in `image_encoder_utils.cc` (`hdr_metadata.IsEmpty()`) |
| `SkData::MakeZeroInitialized`, `writable_data()`, `SkImageInfo::{Make(w,h,ct,at,cs), minRowBytes, computeByteSize, ByteSizeOverflowed, isEmpty, width, height, colorInfo, colorType}`, `SkColorInfo::refColorSpace()` | `image_data_buffer.cc`, `image_data.cc:383-389`, `image_encoder_utils.cc` (Skia itself is not in the sparse clone: only in-tree usages were relied on) |
| `UNSAFE_BUFFERS(...)` and the `base::span(ptr, size)` idiom | `base/compiler_specific.h:1074`; same idiom in `ui/gfx/skia_span_util.cc` |
| `base::span::subspan(offset, count)`, `operator[]` (CHECKed) | `base/containers/span.h:830,952` |
| DEPS: `+base/compiler_specific.h`, `+base/containers/span.h`, `+ui/gfx/hdr_metadata.h`, `+third_party/blink/renderer/platform` | `renderer/DEPS`; `core/DEPS` has `+base/memory/scoped_refptr.h`, `+third_party/blink/public/common`, `+third_party/skia/include`; `modules/DEPS` has `+third_party/blink/renderer/core` |
| BUILD: sources list `blink_core_sources_html` (canvas files at lines 16-60) | `core/html/build.gni`; `core/BUILD.gn:435` already has `//third_party/blink/public/common` in deps |

### 1.4 Threads, processes, identity everywhere

* No global mutable state; `GetProfile()` is immutable and thread-safe (bb_profile.h contract). The noise is a pure function of `(seed, x, y, channel)`.
* `getImageData` (main thread or OffscreenCanvas in a dedicated/shared/service worker), `toDataURL` (main), `toBlob` (main thread constructs the creator, encoding on a
  worker-pool thread gets the already noised `skia_image_`), `convertToBlob` (constructor runs on the worker thread): all call the same function in the same process. No cross-thread object is created
  before the noise: the noised `SkImage` is immutable and raster, exactly what the creator already hands to the encoder thread.
* iframes and workers: the profile is per renderer process (the switch forwarded by the core patch); every frame of that profile, out-of-process iframes included, uses the same `seed`, so the same canvas
  content gives the same bytes in any frame or worker. Noise is not per-origin by design (stable identity per profile).

### 1.5 What can still break at compile time (be suspicious here first)

1. `third_party/blink/public/common/bb/bb_profile.h` and `Hash32/GetProfile` must be exported/linked by the core patch (01). Nothing else is needed from it.
2. Skia is not in the sparse clone: `kBGRA_8888_SkColorType`, `kRGBA_8888_SkColorType`, `kUnpremul_SkAlphaType` are used by name (standard, used elsewhere in blink). UNVERIFIED against the Skia checkout.
3. `UNSAFE_BUFFERS(base::span(static_cast<uint8_t*>(p), n))` copies the exact idiom of skia_span_util.cc; if the CTAD form is rejected use `base::span<uint8_t>(...)`.
4. `ImageData` is forward-declared in `bb_canvas_noise.h`; `modules/canvas` passes `ImageData*` (already complete there).
5. `-Wunsafe-buffer-usage`: `ApplyCanvasNoise` uses only checked `base::span` indexing/`subspan`.
6. The creator's `image_ = MaybeNoiseBitmap(std::move(image_))` relies on `MaybeNoiseBitmap` taking its argument by value (it does).

## 2. Patch 11-rects.patch: ClientRects, Range rects, measureText width

### 2.1 Algorithm (`bb_geometry`)

One constant offset per profile, derived from the seed: `off = (Hash32(seed, kSaltRects, ctx) % 104 + 1) * 2^-20` px, in `[9.5e-7, 9.92e-5]` (always non-zero, always < 1e-4).
`ctx` = 1 (x), 2 (y), 3 (text width), so the three offsets are uncorrelated.

* `ApplyRectNoise(DOMRect*)`: `x += off_x; y += off_y` in double precision on the already built DOMRect. Width/height are NOT touched: `width === 0`, equal sizes, `right-left===width`,
  adjacency `a.right === b.left` stay bit-exact (offsets are multiples of 2^-20, layout values multiples of 1/64, sums exact in a double). A rect that is entirely 0 (display:none, detached) is left at 0.
  Offsets are positive-only so that `top >= 0` / `left >= 0` checks of elements flush with the origin keep passing.
* `ApplyRectNoise(DOMRectList*)`: same for every item (the noise lives in the double-valued DOMRect: a `gfx::RectF` is float and would round 1e-4 away for coordinates above ~1000).
* `ApplyTextWidthNoise(double)`: `width + off_w` for `width > 0`; 0, negative and NaN unchanged (`measureText('').width === 0`). Only `width` is touched: the other TextMetrics members
  (ascent/descent/bounding boxes) are usually exact integers or halves, where any noise would be a glaring tell; `width` is an arbitrary float already.
* Guard: `profile->rects.level > 0` (measureText included: ENGINE.md groups it with rects).
* Deviation from the task text ("derived from rounded geometry"): a geometry-keyed offset breaks adjacency and `right-left===width`; DESIGN-INPUT 2.4 recommends the constant. Equal geometry still gives equal output.

### 2.2 Hooks (marked `BB-BEGIN rects`)

| Where | What |
|---|---|
| `core/dom/element.cc` `Element::getClientRects()` (line 3484 at the tag) | the returned `DOMRectList` is passed through `ApplyRectNoise` (layout and the adjusted `rects` vector are untouched). |
| `core/dom/element.cc` `Element::GetBoundingClientRectForBinding()` (3587) | only the IDL entry point (`ImplementedAs=GetBoundingClientRectForBinding`, element.idl:148) is noised; internal callers of `GetBoundingClientRect()` / `GetBoundingClientRectNoLifecycleUpdate()` keep exact values. |
| `core/dom/range.cc` `Range::getClientRects() const` (1660), `Range::getBoundingClientRect() const` (1674) | same, script-visible results only (`BoundingRect()` stays exact for editing/selection code). |
| `core/html/canvas/text_metrics.cc` `TextMetrics::TextMetrics(ShapedText&)` (68) | `width_ = ApplyTextWidthNoise(width_)` after `InitFromShapedText()`. `width_` is read only by the `width()` getter (text_metrics.h); clusters/selection use `shaped_text_`. `measureText` (`BaseRenderingContext2D::measureText`, base_rendering_context_2d.cc:2251) therefore noises both window and OffscreenCanvas contexts. The glyph-run constructor is deliberately not noised. |
| `core/geometry/build.gni` | adds `bb_geometry_noise.{cc,h}` to `blink_core_sources_geometry` (an owned directory). |

Not covered (not my files, open question 2): `IntersectionObserverEntry` rects, `ResizeObserverEntry.contentRect`, SVG `getBBox()`, `getBoxQuads/convertRectFromNode` quads, `TextMetrics.getSelectionRects`.
Integer APIs (`offsetLeft`, `scrollWidth`, `clientWidth`) are untouched.

### 2.3 Symbols verified

| Symbol | Found in |
|---|---|
| `DOMRect::{setX,setY,x,y,width,height}` | `core/geometry/dom_rect.h`, `dom_rect_read_only.h` (double members `x_ y_ width_ height_`) |
| `DOMRectList::{length(), item(unsigned)}`, templated/QuadF constructors | `core/geometry/dom_rect_list.h`, `dom_rect_list.cc` |
| `Element::GetBoundingClientRectForBinding`, `getClientRects`; `Range::getClientRects/getBoundingClientRect` (IDL names match C++) | element.idl:147-148, element.h:658,685; range.idl:62-63, range.h:168-169 |
| `TextMetrics::width_` readers | grep of `core/html/canvas/text_metrics.{h,cc}`: header getter only |
| `blink_core_sources_geometry` | `core/geometry/build.gni` |

### 2.4 Threads / identity

All hooks run on the main thread (DOM) except measureText, which also runs in workers (OffscreenCanvas): pure function of the profile, no state. The offsets depend only on `seed`, so the same value appears in the top frame, every iframe and every worker.

### 2.5 Residual risks

* Vanilla layout rects are multiples of 1/64 px; after noise `x*64` is no longer an integer. A detector that checks this quantisation can see the noise (cannot be fixed under the 1e-4 bound). Sizes stay quantised, positions do not.
* Strict boundary checks flip: an element exactly flush with the bottom/right viewport edge reports `bottom > innerHeight` by < 1e-4 px (`<=` checks fail).

## 3. Acceptance tests (local HTML, run the same page WITHOUT `--bb-profile` first as the baseline)

Line numbers below are those of the unpatched tag. Prelude (same for all): `const hb=u8=>{let h=2166136261;for(const v of u8){h^=v;h=Math.imul(h,16777619)>>>0}return h.toString(16)};`

**A1 canvas: repeat, path agreement, projection, bounds vs vanilla** (patched: all true; `g1` differs from the vanilla run iff `canvas.noise===1`; per pixel |patched - vanilla| <= 1, alpha equal)
```js
const A=document.createElement('canvas');A.width=200;A.height=60;const x=A.getContext('2d');
x.fillStyle='#fff';x.fillRect(0,0,200,60);x.fillStyle='#f60';x.fillRect(10,10,80,30);x.font='16px Arial';
x.fillStyle='#069';x.fillText('bbchromium 0123',12,40);x.fillStyle='rgba(102,204,0,.7)';x.beginPath();x.arc(60,25,20,0,7);x.fill();
const g1=x.getImageData(0,0,200,60).data,g2=x.getImageData(0,0,200,60).data;
const d1=A.toDataURL(),d2=A.toDataURL(),blob=await new Promise(r=>A.toBlob(r));
const dec=async s=>{const i=new Image();i.src=s;await i.decode();const c=document.createElement('canvas');c.width=200;c.height=60;
 const y=c.getContext('2d');y.drawImage(i,0,0);return hb(y.getImageData(0,0,200,60).data)};
console.log(hb(g1)===hb(g2), d1===d2, await dec(d1)===hb(g1), await dec(URL.createObjectURL(blob))===hb(g1));
```

**A2 sub-rect, flat, tiny, transparent, round trip** (patched: `bad===0`, `maxd<=1`, `0<chg/(64*64*3)<=1/16`, tiny canvas and transparent canvas exact)
```js
const c=document.createElement('canvas');c.width=120;c.height=80;const q=c.getContext('2d');q.fillStyle='#123456';q.fillRect(0,0,120,80);q.fillStyle='#fff';q.fillText('sub',5,40);
const full=q.getImageData(0,0,120,80).data;let bad=0;
for(const [sx,sy,w,h] of [[37,11,5,5],[0,0,1,1],[119,79,1,1],[60,40,30,20]]){const s=q.getImageData(sx,sy,w,h).data;
 for(let j=0;j<h;j++)for(let i=0;i<w;i++)for(let k=0;k<4;k++)if(s[(j*w+i)*4+k]!==full[((sy+j)*120+sx+i)*4+k])bad++}
const flat=(w,h)=>{const e=document.createElement('canvas');e.width=w;e.height=h;const z=e.getContext('2d');z.fillStyle='rgb(51,102,153)';z.fillRect(0,0,w,h);return z.getImageData(0,0,w,h).data};
const f=flat(64,64);let chg=0,maxd=0;for(let i=0;i<f.length;i+=4)[51,102,153].forEach((v,k)=>{const e=Math.abs(f[i+k]-v);chg+=e>0;maxd=Math.max(maxd,e)});
const t=flat(3,3),tinyExact=[...t].every((v,i)=>v===[51,102,153,255][i%4]);
const tr=document.createElement('canvas');tr.width=tr.height=64;const trExact=tr.getContext('2d').getImageData(0,0,64,64).data.every(v=>v===0);
console.log({bad,maxd,frac:chg/(64*64*3),tinyExact,trExact});
```

**A3 worker/OffscreenCanvas gives the same bytes as the main thread; convertToBlob == toBlob** (patched: `true true`)
```js
const draw=cx=>{cx.fillStyle='#fff';cx.fillRect(0,0,200,60);cx.fillStyle='#069';cx.font='16px Arial';cx.fillText('bb worker 123',12,40)};
const m=document.createElement('canvas');m.width=200;m.height=60;draw(m.getContext('2d'));const mh=hb(m.getContext('2d').getImageData(0,0,200,60).data);
const w=new Worker(URL.createObjectURL(new Blob([`onmessage=async()=>{const o=new OffscreenCanvas(200,60),c=o.getContext('2d');
 c.fillStyle='#fff';c.fillRect(0,0,200,60);c.fillStyle='#069';c.font='16px Arial';c.fillText('bb worker 123',12,40);
 const d=c.getImageData(0,0,200,60).data;let h=2166136261;for(const v of d){h^=v;h=Math.imul(h,16777619)>>>0}
 const b=new Uint8Array(await (await o.convertToBlob()).arrayBuffer());postMessage({h:h.toString(16),n:b.length,b})}`])));
const r=await new Promise(res=>{w.onmessage=e=>res(e.data);w.postMessage(0)});
const tb=new Uint8Array(await (await new Promise(r=>m.toBlob(r))).arrayBuffer());
console.log(r.h===mh, r.b.length===tb.length&&r.b.every((v,i)=>v===tb[i]));
```

**B1 rects: determinism, cross-API, magnitude, zero stays zero** (patched with `rects.noise=1`: all true; vanilla: `dx===0`)
```js
const s=document.createElement('span');s.style.cssText='position:absolute;left:10px;top:20px;font:16px Arial;white-space:nowrap';s.textContent='mmmmmmmmmmlli';document.body.append(s);
const r1=s.getBoundingClientRect(),r2=s.getClientRects()[0],g=document.createRange();g.selectNodeContents(s);const r3=g.getBoundingClientRect(),r4=g.getClientRects()[0];
const n=document.createElement('div');n.style.display='none';document.body.append(n);const z=n.getBoundingClientRect();
const dx=r1.x-10,dy=r1.y-20;
console.log(JSON.stringify(s.getBoundingClientRect())===JSON.stringify(r1), [r2,r3,r4].every(r=>r.x===r1.x&&r.y===r1.y&&r.width===r1.width&&r.height===r1.height),
 dx>0&&dx<=1e-4&&dy>0&&dy<=1e-4, r1.right-r1.left===r1.width, z.x===0&&z.y===0&&z.width===0&&z.height===0, s.offsetLeft===10&&s.offsetTop===20);
```

**B2 measureText** (patched with `rects.noise=1`: `0 < w - vanillaW <= 1e-4`, empty string exactly 0, worker equals main thread, DOM agreement < 0.02)
```js
const cx=document.createElement('canvas').getContext('2d');cx.font='16px Arial';
const w=cx.measureText('mmmmmmmmmmlli').width,e=cx.measureText('').width;
const ww=await new Promise(res=>{const k=new Worker(URL.createObjectURL(new Blob([`const c=new OffscreenCanvas(9,9).getContext('2d');c.font='16px Arial';postMessage(c.measureText('mmmmmmmmmmlli').width)`])));k.onmessage=m=>res(m.data)});
const sp=document.createElement('span');sp.style.cssText='font:16px Arial;white-space:nowrap;position:absolute';sp.textContent='mmmmmmmmmmlli';document.body.append(sp);
console.log({w,e,workerEqual:ww===w,domDiff:Math.abs(sp.getBoundingClientRect().width-w)});
```

Inertness test (all patches): launch the same binary with no switch or with `--bb-profile=garbage`: A1/A2/B1/B2 must give exactly the vanilla values (A2 `bad===0 && maxd===0`, B1 `dx===0`).
Different seeds: two launches with different `seed` must give different `hb(g1)` and different `dx`.

## 4. Open questions

See the structured result (also: core/html/build.gni outside the ownership list; read-back and rect paths owned by others; policy choices flagged above).
