// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: deterministic canvas read-back noise.
//
// Contract: C:\BrowserBest\engine\ENGINE.md (rules 1-8), docs\patch-canvas.md.
// All entry points are inert when blink::bb::GetProfile() is null or the
// profile has canvas.level == 0. Noise is applied ONLY to a private copy of the
// bytes that are returned to script; the canvas bitmap is never modified.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_HTML_CANVAS_BB_CANVAS_NOISE_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_HTML_CANVAS_BB_CANVAS_NOISE_H_

#include <stddef.h>
#include <stdint.h>

#include "base/containers/span.h"
#include "base/memory/scoped_refptr.h"
#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class ImageData;
class StaticBitmapImage;

namespace bb_canvas {

// Canvases (bitmaps) with fewer pixels than this are never perturbed, whatever
// part of them is read. The rule is on the CANVAS size, not on the size of the
// read window, so that a sub-rectangle read always equals the matching region
// of a full read of the same canvas.
inline constexpr int64_t kMinNoisedPixels = 16;

// Core primitive (pure function of `seed` and the ABSOLUTE canvas coordinates).
// It has no size rule of its own: callers apply kMinNoisedPixels to the canvas.
//
// `rgba` holds `height` rows of `row_bytes` bytes; every row starts with
// `width` RGBA8888 pixels with UNPREMULTIPLIED color (byte order R, G, B, A).
// (`origin_x`, `origin_y`) are the canvas coordinates of the pixel at (0, 0)
// of the buffer (getImageData: sx, sy; whole-canvas exports: 0, 0), so that any
// sub-rectangle read equals the matching region of a full read.
//
// For every pixel with alpha != 0, about 1 in 16 of its R/G/B channels is
// selected by a hash of (seed, x, y, channel) and has its least significant bit
// forced to a hash bit (a projection: applying it twice gives the same bytes,
// and no channel changes by more than 1). Alpha is never touched. Single O(n)
// pass, no allocation.
CORE_EXPORT void ApplyCanvasNoise(base::span<uint8_t> rgba,
                                  int width,
                                  int height,
                                  size_t row_bytes,
                                  int origin_x,
                                  int origin_y,
                                  uint32_t seed);

// Perturbs the bytes of a freshly read `image_data` in place (the ImageData is
// a private copy made by getImageData()). (`origin_x`, `origin_y`) is the
// source rectangle origin passed to getImageData(); `canvas_width` x
// `canvas_height` is the size of the canvas that was read (for the
// kMinNoisedPixels rule). Only 8-bit ImageData (Uint8ClampedArray) is touched.
CORE_EXPORT void MaybeNoiseImageData(ImageData* image_data,
                                     int origin_x,
                                     int origin_y,
                                     int canvas_width,
                                     int canvas_height);

// Returns `image` unchanged when canvas noise is off or the image cannot be
// handled (null, HDR, float16, texture read-back failure, ...). Otherwise
// returns a NEW unaccelerated 8-bit unpremultiplied RGBA image that holds a
// noised copy of the pixels; `image` itself is not modified. Used on the
// encode paths (toDataURL, toBlob, OffscreenCanvas.convertToBlob).
CORE_EXPORT scoped_refptr<StaticBitmapImage> MaybeNoiseBitmap(
    scoped_refptr<StaticBitmapImage> image);

}  // namespace bb_canvas

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_HTML_CANVAS_BB_CANVAS_NOISE_H_
