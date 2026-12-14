// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: deterministic canvas read-back noise.
// See bb_canvas_noise.h and docs\patch-canvas.md.

#include "third_party/blink/renderer/core/html/canvas/bb_canvas_noise.h"

#include <utility>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "third_party/blink/public/common/bb/bb_profile.h"
#include "third_party/blink/renderer/core/html/canvas/image_data.h"
#include "third_party/blink/renderer/platform/graphics/paint/paint_image.h"
#include "third_party/blink/renderer/platform/graphics/static_bitmap_image.h"
#include "third_party/blink/renderer/platform/image-encoders/image_encoder_utils.h"
#include "third_party/skia/include/core/SkColorSpace.h"
#include "third_party/skia/include/core/SkData.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "ui/gfx/hdr_metadata.h"

namespace blink::bb_canvas {

namespace {

// Context value mixed into the per-process pixel key (ASCII 'PIXL').
constexpr uint64_t kPixelKeyContext = 0x5049584C;

// Odd multipliers: x -> x * k is a bijection on uint32_t, so for a fixed row
// two different columns never feed the same value into the finalizer.
constexpr uint32_t kRowMultiplier = 0x9E3779B1u;
constexpr uint32_t kColumnMultiplier = 0x85EBCA77u;

// Bits of the per-pixel hash consumed per color channel: 4 selector bits (the
// channel is selected when they are all zero, i.e. 1 in 16) and 1 value bit.
constexpr uint32_t kBitsPerChannel = 5;
constexpr uint32_t kSelectorMask = 0xFu;
constexpr uint32_t kValueShift = 4;

// MurmurHash3 32-bit finalizer. Portable and explicit (no std::hash), so a
// given seed produces the same noise on every toolchain and in every process.
inline uint32_t Fmix32(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85EBCA6Bu;
  h ^= h >> 13;
  h *= 0xC2B2AE35u;
  h ^= h >> 16;
  return h;
}

// The profile when canvas noise is switched on, otherwise nullptr.
const bb::Profile* CanvasNoiseProfile() {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || profile->canvas.level <= 0) {
    return nullptr;
  }
  return profile;
}

}  // namespace

void ApplyCanvasNoise(base::span<uint8_t> rgba,
                      int width,
                      int height,
                      size_t row_bytes,
                      int origin_x,
                      int origin_y,
                      uint32_t seed) {
  if (width <= 0 || height <= 0) {
    return;
  }
  const size_t pixel_bytes = static_cast<size_t>(width) * 4u;
  if (row_bytes < pixel_bytes || rgba.size() < pixel_bytes) {
    return;
  }
  // The last row only needs `pixel_bytes`; written without overflow:
  // (height - 1) * row_bytes + pixel_bytes <= rgba.size().
  if (static_cast<size_t>(height - 1) >
      (rgba.size() - pixel_bytes) / row_bytes) {
    return;
  }

  const uint32_t key = bb::Hash32(seed, bb::kSaltCanvas, kPixelKeyContext);

  for (int y = 0; y < height; ++y) {
    base::span<uint8_t> row =
        rgba.subspan(static_cast<size_t>(y) * row_bytes, pixel_bytes);
    // Unsigned arithmetic: wrap-around is defined, so negative or huge
    // coordinates (out-of-canvas reads) still map to a stable value.
    const uint32_t abs_y =
        static_cast<uint32_t>(origin_y) + static_cast<uint32_t>(y);
    const uint32_t row_key = Fmix32(key + abs_y * kRowMultiplier);

    for (size_t i = 0; i < pixel_bytes; i += 4u) {
      if (row[i + 3u] == 0u) {
        // Fully transparent pixels (including the zero-filled part of an
        // out-of-bounds read) are never touched.
        continue;
      }
      const uint32_t abs_x = static_cast<uint32_t>(origin_x) +
                             static_cast<uint32_t>(i / 4u);
      const uint32_t h = Fmix32(row_key ^ (abs_x * kColumnMultiplier));
      for (uint32_t channel = 0; channel < 3u; ++channel) {
        const uint32_t bits = h >> (kBitsPerChannel * channel);
        if ((bits & kSelectorMask) != 0u) {
          continue;
        }
        const uint32_t value_bit = (bits >> kValueShift) & 1u;
        const size_t index = i + channel;
        row[index] = static_cast<uint8_t>((row[index] & 0xFEu) | value_bit);
      }
    }
  }
}

void MaybeNoiseImageData(ImageData* image_data,
                         int origin_x,
                         int origin_y,
                         int canvas_width,
                         int canvas_height) {
  const bb::Profile* profile = CanvasNoiseProfile();
  if (!profile || !image_data) {
    return;
  }
  if (canvas_width <= 0 || canvas_height <= 0 ||
      static_cast<int64_t>(canvas_width) *
              static_cast<int64_t>(canvas_height) <
          kMinNoisedPixels) {
    return;
  }
  // Float16 ImageData is not perturbed; getImageData() output is always
  // unpremultiplied (ImageData::GetSkPixmap()), which is what the primitive
  // expects.
  if (image_data->GetSkColorType() != kRGBA_8888_SkColorType ||
      image_data->IsBufferBaseDetached()) {
    return;
  }
  const int width = image_data->width();
  const int height = image_data->height();
  if (width <= 0 || height <= 0) {
    return;
  }
  ApplyCanvasNoise(image_data->RawByteSpan(), width, height,
                   static_cast<size_t>(width) * 4u, origin_x, origin_y,
                   profile->seed);
}

scoped_refptr<StaticBitmapImage> MaybeNoiseBitmap(
    scoped_refptr<StaticBitmapImage> image) {
  const bb::Profile* profile = CanvasNoiseProfile();
  if (!profile || !image) {
    return image;
  }

  PaintImage paint_image = image->PaintImageForCurrentFrame();
  if (!paint_image || paint_image.IsPaintWorklet()) {
    return image;
  }
  const SkImageInfo src_info = paint_image.GetSkImageInfo();
  if (src_info.isEmpty() ||
      (src_info.colorType() != kRGBA_8888_SkColorType &&
       src_info.colorType() != kBGRA_8888_SkColorType &&
       src_info.colorType() != kRGB_888x_SkColorType)) {
    // Float16 / HDR / exotic formats are left alone. kRGB_888x is the opaque
    // 8-bit format of GPU-backed canvases without alpha (for example a WebGL
    // canvas created with {alpha: false}); it is read back as RGBA with
    // alpha 255.
    return image;
  }
  const gfx::HDRMetadata& hdr_metadata = image->GetHdrMetadata();
  if (!hdr_metadata.IsEmpty()) {
    return image;
  }
  if (static_cast<int64_t>(src_info.width()) *
          static_cast<int64_t>(src_info.height()) <
      kMinNoisedPixels) {
    return image;
  }

  // Same color space the vanilla encode path would use; the copy is always
  // RGBA_8888 + unpremultiplied (what the encoders want), whatever the byte
  // order of the canvas backing store is.
  const SkColorInfo encoder_color_info =
      ImageEncoderUtils::GetColorInfoForEncoder(src_info.colorInfo(),
                                                hdr_metadata);
  const SkImageInfo dst_info = SkImageInfo::Make(
      src_info.width(), src_info.height(), kRGBA_8888_SkColorType,
      kUnpremul_SkAlphaType, encoder_color_info.refColorSpace());
  const size_t row_bytes = dst_info.minRowBytes();
  const size_t size = dst_info.computeByteSize(row_bytes);
  if (SkImageInfo::ByteSizeOverflowed(size)) {
    return image;
  }

  // Zero-initialized: a GPU read-back can fail without writing anything.
  sk_sp<SkData> data = SkData::MakeZeroInitialized(size);
  if (!data || !paint_image.readPixels(dst_info, data->writable_data(),
                                       row_bytes, 0, 0)) {
    return image;
  }

  // SAFETY: `data` owns exactly `size` writable bytes (see above).
  base::span<uint8_t> bytes = UNSAFE_BUFFERS(
      base::span(static_cast<uint8_t*>(data->writable_data()), size));
  ApplyCanvasNoise(bytes, dst_info.width(), dst_info.height(), row_bytes,
                   /*origin_x=*/0, /*origin_y=*/0, profile->seed);

  scoped_refptr<StaticBitmapImage> noised = StaticBitmapImage::Create(
      std::move(data), dst_info, hdr_metadata, image->Orientation());
  if (!noised) {
    // SkImages::RasterFromData() can fail (it returns null, and Create() passes
    // that through). Never turn a readable canvas into "no image": encode the
    // original instead, exactly like the inert path.
    return image;
  }
  return noised;
}

}  // namespace blink::bb_canvas
