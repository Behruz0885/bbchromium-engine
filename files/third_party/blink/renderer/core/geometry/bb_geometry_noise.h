// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: deterministic geometry noise for values that are
// RETURNED TO SCRIPT (DOMRect / DOMRectList from getBoundingClientRect() and
// getClientRects(), CanvasRenderingContext2D.measureText().width).
//
// Contract: C:\BrowserBest\engine\ENGINE.md (rules 1-8), docs\patch-canvas.md.
// All entry points are inert when blink::bb::GetProfile() is null or the
// profile has rects.level == 0. Layout is never affected: the functions are
// called on the already built script-visible objects, after layout.
//
// Design: ONE constant offset per profile (derived from the profile seed), in
// the range (0, 1e-4] px and on a 2^-20 px grid, so that
//  * repeated calls, iframes, every API (Element, Range, measureText) agree,
//  * only the position (x, y) moves: width/height are untouched, so
//    width === 0 checks and equal sizes stay exact, and both offsets are
//    multiples of 2^-20, so for ordinary layout values (multiples of 1/64 px)
//    the sums in a double are exact: adjacency (a.right === b.left) and
//    right - left === width keep holding bit for bit,
//  * a rect that is entirely zero (display:none, detached) stays zero.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_GEOMETRY_BB_GEOMETRY_NOISE_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_GEOMETRY_BB_GEOMETRY_NOISE_H_

#include "third_party/blink/renderer/core/core_export.h"

namespace blink {

class DOMRect;
class DOMRectList;

namespace bb_geometry {

// Translates `rect` by the profile offset (see above). No-op for null.
CORE_EXPORT void ApplyRectNoise(DOMRect* rect);

// Same for every item of `list`. No-op for null.
CORE_EXPORT void ApplyRectNoise(DOMRectList* list);

// Returns `width` plus a tiny profile-constant offset (<= 1e-4). Zero, negative
// and NaN widths are returned unchanged (an empty string stays exactly 0).
CORE_EXPORT double ApplyTextWidthNoise(double width);

}  // namespace bb_geometry

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_GEOMETRY_BB_GEOMETRY_NOISE_H_
