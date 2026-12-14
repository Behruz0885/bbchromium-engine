// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium (BB): per-profile WebGL identity and read-back
// perturbation helpers. See C:\BrowserBest\engine\ENGINE.md and
// third_party/blink/public/common/bb/bb_profile.h.
//
// Every function is inert (returns the "no override" answer) when
// blink::bb::GetProfile() is null. Nothing here keeps state: the profile is the
// process-wide immutable object, so the answer is identical on the main thread,
// in iframes and in dedicated/shared/service workers (OffscreenCanvas WebGL
// contexts are the same WebGLRenderingContextBase classes).

#ifndef THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_BB_WEBGL_IDENTITY_H_
#define THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_BB_WEBGL_IDENTITY_H_

#include <stdint.h>

#include <optional>

#include "base/containers/span.h"
#include "third_party/angle/include/GLES2/gl2.h"
#include "third_party/angle/include/GLES3/gl3.h"
#include "third_party/blink/renderer/platform/graphics/gpu/webgl_image_conversion.h"
#include "third_party/blink/renderer/platform/wtf/text/wtf_string.h"

namespace blink::bb_webgl {

// UNMASKED_VENDOR_WEBGL / UNMASKED_RENDERER_WEBGL of the profile, or
// std::nullopt when the profile does not pin the value (the caller then keeps
// the value reported by the GPU process). A pinned empty string is returned as
// an engaged optional holding an empty String.
std::optional<String> UnmaskedVendor();
std::optional<String> UnmaskedRenderer();

// getParameter() numeric overrides. Each function is called with the value the
// real GL query produced and replaces it, in place, when profile->webgl->params
// has a matching entry (matched by WebGL constant name, without "GL_") with a
// well-formed value. The JS type is therefore always exactly the one the
// original code path produces for that pname. They return true when the value
// was replaced. Values that are malformed for the parameter (wrong element
// count, non-integral for an integer parameter, out of range) are ignored: the
// engine never "repairs" a profile.
bool OverrideInt(GLenum pname, GLint* value);
bool OverrideInt64(GLenum pname, GLint64* value);
bool OverrideFloat(GLenum pname, GLfloat* value);
bool OverrideIntArray(GLenum pname, base::span<GLint> values);
bool OverrideFloatArray(GLenum pname, base::span<GLfloat> values);

// Convenience for call sites that return the integer straight away.
GLint PinnedInt(GLenum pname, GLint real_value);

// True when readPixels() results of this process must be perturbed
// (profile->canvas.level > 0).
bool ReadbackNoiseEnabled();

// Deterministic read-back perturbation of the bytes a script obtains through
// readPixels(). `destination` is the whole destination ArrayBufferView region
// starting at the view's byte offset (not at the first pixel); `pack_params`
// are the PACK_* pixel-store parameters that were in effect for the read, and
// (x, y) is the framebuffer origin of the read. Only RGBA/UNSIGNED_BYTE and
// RGB/UNSIGNED_BYTE are touched. Per pixel and colour channel the least
// significant bit is forced to a pseudo-random bit, for a pseudo-random ~1/16
// subset of the channels; the pseudo-randomness is a pure function of
// (profile seed, kSaltWebGl, framebuffer x, framebuffer y, channel). Alpha is
// never modified and fully transparent pixels are never touched. Reads of
// fewer than 16 pixels are left alone. GL does not write pixels that lie
// outside the framebuffer, so those are never touched either: negative
// coordinates always, and coordinates >= (framebuffer_width,
// framebuffer_height) when these are > 0 (0 = size unknown, no upper limit).
void PerturbReadPixels(
    GLint x,
    GLint y,
    GLsizei width,
    GLsizei height,
    GLenum format,
    GLenum type,
    const WebGLImageConversion::PixelStoreParams& pack_params,
    int framebuffer_width,
    int framebuffer_height,
    base::span<uint8_t> destination);

}  // namespace blink::bb_webgl

#endif  // THIRD_PARTY_BLINK_RENDERER_MODULES_WEBGL_BB_WEBGL_IDENTITY_H_
