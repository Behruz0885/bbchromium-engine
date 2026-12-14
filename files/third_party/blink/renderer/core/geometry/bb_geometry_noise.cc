// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: deterministic geometry noise.
// See bb_geometry_noise.h and docs\patch-canvas.md.

#include "third_party/blink/renderer/core/geometry/bb_geometry_noise.h"

#include <stdint.h>

#include "third_party/blink/public/common/bb/bb_profile.h"
#include "third_party/blink/renderer/core/geometry/dom_rect.h"
#include "third_party/blink/renderer/core/geometry/dom_rect_list.h"

namespace blink::bb_geometry {

namespace {

// 2^-20 px: a power of two, so every offset below is exactly representable and
// adding it to a layout value (a float or a multiple of 1/64) is exact in a
// double.
constexpr double kStep = 1.0 / 1048576.0;
// 104 * 2^-20 = 9.918e-5 px, the largest multiple that stays below 1e-4 px.
constexpr uint32_t kMaxSteps = 104;

// Per-use context values mixed into the hash (offsets are uncorrelated).
constexpr uint64_t kContextX = 1;
constexpr uint64_t kContextY = 2;
constexpr uint64_t kContextTextWidth = 3;

// The profile when rect noise is switched on, otherwise nullptr.
const bb::Profile* RectNoiseProfile() {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || profile->rects.level <= 0) {
    return nullptr;
  }
  return profile;
}

// A pure function of (seed, context): in [2^-20, 104 * 2^-20] px. Never 0, so
// that every profile with rect noise enabled really differs from vanilla.
double OffsetFor(const bb::Profile& profile, uint64_t context) {
  const uint32_t h = bb::Hash32(profile.seed, bb::kSaltRects, context);
  return static_cast<double>(h % kMaxSteps + 1u) * kStep;
}

}  // namespace

void ApplyRectNoise(DOMRect* rect) {
  if (!rect) {
    return;
  }
  const bb::Profile* profile = RectNoiseProfile();
  if (!profile) {
    return;
  }
  // The rect of an element without boxes (display:none, detached, ...) is all
  // zeros and must stay all zeros.
  if (rect->x() == 0.0 && rect->y() == 0.0 && rect->width() == 0.0 &&
      rect->height() == 0.0) {
    return;
  }
  rect->setX(rect->x() + OffsetFor(*profile, kContextX));
  rect->setY(rect->y() + OffsetFor(*profile, kContextY));
}

void ApplyRectNoise(DOMRectList* list) {
  if (!list || !RectNoiseProfile()) {
    return;
  }
  for (unsigned i = 0; i < list->length(); ++i) {
    ApplyRectNoise(list->item(i));
  }
}

double ApplyTextWidthNoise(double width) {
  const bb::Profile* profile = RectNoiseProfile();
  if (!profile || !(width > 0.0)) {
    return width;
  }
  return width + OffsetFor(*profile, kContextTextWidth);
}

}  // namespace blink::bb_geometry
