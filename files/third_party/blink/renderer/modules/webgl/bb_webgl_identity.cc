// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium (BB): per-profile WebGL identity and read-back
// perturbation helpers. See bb_webgl_identity.h.

#include "third_party/blink/renderer/modules/webgl/bb_webgl_identity.h"

#include <stddef.h>
#include <stdint.h>

#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "third_party/angle/include/GLES2/gl2.h"
#include "third_party/angle/include/GLES2/gl2ext.h"
#include "third_party/angle/include/GLES3/gl3.h"
#include "third_party/blink/public/common/bb/bb_profile.h"

namespace blink::bb_webgl {

namespace {

struct NamedParam {
  GLenum pname;
  std::string_view name;  // WebGL constant name without "GL_".
};

// Parameters whose original getParameter() path is GetIntParameter().
constexpr NamedParam kIntParams[] = {
    {GL_MAX_TEXTURE_SIZE, "MAX_TEXTURE_SIZE"},
    {GL_MAX_CUBE_MAP_TEXTURE_SIZE, "MAX_CUBE_MAP_TEXTURE_SIZE"},
    {GL_MAX_RENDERBUFFER_SIZE, "MAX_RENDERBUFFER_SIZE"},
    {GL_MAX_VERTEX_ATTRIBS, "MAX_VERTEX_ATTRIBS"},
    {GL_MAX_VERTEX_UNIFORM_VECTORS, "MAX_VERTEX_UNIFORM_VECTORS"},
    {GL_MAX_VARYING_VECTORS, "MAX_VARYING_VECTORS"},
    {GL_MAX_FRAGMENT_UNIFORM_VECTORS, "MAX_FRAGMENT_UNIFORM_VECTORS"},
    {GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, "MAX_COMBINED_TEXTURE_IMAGE_UNITS"},
    {GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, "MAX_VERTEX_TEXTURE_IMAGE_UNITS"},
    {GL_MAX_TEXTURE_IMAGE_UNITS, "MAX_TEXTURE_IMAGE_UNITS"},
    {GL_SUBPIXEL_BITS, "SUBPIXEL_BITS"},
    // WebGL 2 only.
    {GL_MAX_3D_TEXTURE_SIZE, "MAX_3D_TEXTURE_SIZE"},
    {GL_MAX_ARRAY_TEXTURE_LAYERS, "MAX_ARRAY_TEXTURE_LAYERS"},
    {GL_MAX_COLOR_ATTACHMENTS, "MAX_COLOR_ATTACHMENTS"},
    {GL_MAX_DRAW_BUFFERS, "MAX_DRAW_BUFFERS"},
    {GL_MAX_COMBINED_UNIFORM_BLOCKS, "MAX_COMBINED_UNIFORM_BLOCKS"},
    {GL_MAX_ELEMENTS_INDICES, "MAX_ELEMENTS_INDICES"},
    {GL_MAX_ELEMENTS_VERTICES, "MAX_ELEMENTS_VERTICES"},
    {GL_MAX_FRAGMENT_INPUT_COMPONENTS, "MAX_FRAGMENT_INPUT_COMPONENTS"},
    {GL_MAX_FRAGMENT_UNIFORM_BLOCKS, "MAX_FRAGMENT_UNIFORM_BLOCKS"},
    {GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, "MAX_FRAGMENT_UNIFORM_COMPONENTS"},
    {GL_MAX_PROGRAM_TEXEL_OFFSET, "MAX_PROGRAM_TEXEL_OFFSET"},
    {GL_MIN_PROGRAM_TEXEL_OFFSET, "MIN_PROGRAM_TEXEL_OFFSET"},
    {GL_MAX_SAMPLES, "MAX_SAMPLES"},
    {GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS,
     "MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS"},
    {GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS,
     "MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS"},
    {GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS,
     "MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS"},
    {GL_MAX_UNIFORM_BUFFER_BINDINGS, "MAX_UNIFORM_BUFFER_BINDINGS"},
    {GL_MAX_VARYING_COMPONENTS, "MAX_VARYING_COMPONENTS"},
    {GL_MAX_VERTEX_OUTPUT_COMPONENTS, "MAX_VERTEX_OUTPUT_COMPONENTS"},
    {GL_MAX_VERTEX_UNIFORM_BLOCKS, "MAX_VERTEX_UNIFORM_BLOCKS"},
    {GL_MAX_VERTEX_UNIFORM_COMPONENTS, "MAX_VERTEX_UNIFORM_COMPONENTS"},
    {GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, "UNIFORM_BUFFER_OFFSET_ALIGNMENT"},
};

// WebGL 2 parameters whose original path is GetInt64Parameter().
constexpr NamedParam kInt64Params[] = {
    {GL_MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS,
     "MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS"},
    {GL_MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS,
     "MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS"},
    {GL_MAX_ELEMENT_INDEX, "MAX_ELEMENT_INDEX"},
    {GL_MAX_SERVER_WAIT_TIMEOUT, "MAX_SERVER_WAIT_TIMEOUT"},
    {GL_MAX_UNIFORM_BLOCK_SIZE, "MAX_UNIFORM_BLOCK_SIZE"},
};

// Parameters whose original path is GetFloatParameter(). The anisotropy limit
// is only reachable once EXT_texture_filter_anisotropic is enabled, which the
// original code checks before it gets here.
constexpr NamedParam kFloatParams[] = {
    {GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, "MAX_TEXTURE_MAX_ANISOTROPY_EXT"},
    {GL_MAX_TEXTURE_LOD_BIAS, "MAX_TEXTURE_LOD_BIAS"},
};

// Parameters whose original path is GetWebGLIntArrayParameter(); 2 elements.
constexpr NamedParam kIntArrayParams[] = {
    {GL_MAX_VIEWPORT_DIMS, "MAX_VIEWPORT_DIMS"},
};

// Parameters whose original path is GetWebGLFloatArrayParameter(); 2 elements.
constexpr NamedParam kFloatArrayParams[] = {
    {GL_ALIASED_LINE_WIDTH_RANGE, "ALIASED_LINE_WIDTH_RANGE"},
    {GL_ALIASED_POINT_SIZE_RANGE, "ALIASED_POINT_SIZE_RANGE"},
};

// Largest integer a double represents exactly.
constexpr double kMaxExactDouble = 9007199254740992.0;  // 2^53

// Reads below this many pixels are never perturbed (ENGINE.md rule 5).
constexpr int64_t kMinPerturbedPixels = 16;

// Returns the profile entry that pins `pname`, or nullptr. `table` is the set
// of pnames the calling getParameter() helper can produce.
const bb::WebGlParam* FindPinnedParam(base::span<const NamedParam> table,
                                      GLenum pname) {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || !profile->webgl.has_value() ||
      profile->webgl->params.empty()) {
    return nullptr;
  }
  std::string_view name;
  for (const NamedParam& entry : table) {
    if (entry.pname == pname) {
      name = entry.name;
      break;
    }
  }
  if (name.empty()) {
    return nullptr;
  }
  for (const bb::WebGlParam& param : profile->webgl->params) {
    if (param.name == name) {
      return &param;
    }
  }
  return nullptr;
}

bool IsIntegral(double v) {
  return std::isfinite(v) && v == std::trunc(v);
}

bool ToInt32(double v, int32_t* out) {
  if (!IsIntegral(v) ||
      v < static_cast<double>(std::numeric_limits<int32_t>::min()) ||
      v > static_cast<double>(std::numeric_limits<int32_t>::max())) {
    return false;
  }
  *out = static_cast<int32_t>(v);
  return true;
}

bool ToInt64(double v, int64_t* out) {
  if (!IsIntegral(v) || std::fabs(v) > kMaxExactDouble) {
    return false;
  }
  *out = static_cast<int64_t>(v);
  return true;
}

bool ToFloat(double v, float* out) {
  if (!std::isfinite(v) ||
      std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max())) {
    return false;
  }
  *out = static_cast<float>(v);
  return true;
}

// Packs the per-pixel decision into one 32-bit hash:
//   bits  0..11  three 4-bit selectors, channel c is perturbed when its
//                selector is 0 (probability 1/16);
//   bits 12..14  the bit forced into the LSB of channel 0..2.
uint32_t PixelHash(uint32_t seed, int64_t fb_x, int64_t fb_y) {
  const uint64_t key =
      (static_cast<uint64_t>(static_cast<uint32_t>(fb_x)) << 32) |
      static_cast<uint64_t>(static_cast<uint32_t>(fb_y));
  return bb::Hash32(seed, bb::kSaltWebGl, key);
}

}  // namespace

std::optional<String> UnmaskedVendor() {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || !profile->webgl.has_value() ||
      !profile->webgl->vendor.has_value()) {
    return std::nullopt;
  }
  return String::FromUtf8(std::string_view(*profile->webgl->vendor));
}

std::optional<String> UnmaskedRenderer() {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || !profile->webgl.has_value() ||
      !profile->webgl->renderer.has_value()) {
    return std::nullopt;
  }
  return String::FromUtf8(std::string_view(*profile->webgl->renderer));
}

bool OverrideInt(GLenum pname, GLint* value) {
  const bb::WebGlParam* param = FindPinnedParam(kIntParams, pname);
  int32_t parsed = 0;
  if (!param || param->values.size() != 1 ||
      !ToInt32(param->values[0], &parsed)) {
    return false;
  }
  *value = static_cast<GLint>(parsed);
  return true;
}

bool OverrideInt64(GLenum pname, GLint64* value) {
  const bb::WebGlParam* param = FindPinnedParam(kInt64Params, pname);
  int64_t parsed = 0;
  if (!param || param->values.size() != 1 ||
      !ToInt64(param->values[0], &parsed)) {
    return false;
  }
  *value = static_cast<GLint64>(parsed);
  return true;
}

bool OverrideFloat(GLenum pname, GLfloat* value) {
  const bb::WebGlParam* param = FindPinnedParam(kFloatParams, pname);
  float parsed = 0.0f;
  if (!param || param->values.size() != 1 ||
      !ToFloat(param->values[0], &parsed)) {
    return false;
  }
  *value = static_cast<GLfloat>(parsed);
  return true;
}

bool OverrideIntArray(GLenum pname, base::span<GLint> values) {
  const bb::WebGlParam* param = FindPinnedParam(kIntArrayParams, pname);
  if (!param || param->values.size() != 2 || values.size() != 2) {
    return false;
  }
  int32_t first = 0;
  int32_t second = 0;
  if (!ToInt32(param->values[0], &first) ||
      !ToInt32(param->values[1], &second)) {
    return false;
  }
  values[0] = static_cast<GLint>(first);
  values[1] = static_cast<GLint>(second);
  return true;
}

bool OverrideFloatArray(GLenum pname, base::span<GLfloat> values) {
  const bb::WebGlParam* param = FindPinnedParam(kFloatArrayParams, pname);
  if (!param || param->values.size() != 2 || values.size() != 2) {
    return false;
  }
  float first = 0.0f;
  float second = 0.0f;
  if (!ToFloat(param->values[0], &first) ||
      !ToFloat(param->values[1], &second)) {
    return false;
  }
  values[0] = static_cast<GLfloat>(first);
  values[1] = static_cast<GLfloat>(second);
  return true;
}

GLint PinnedInt(GLenum pname, GLint real_value) {
  GLint value = real_value;
  OverrideInt(pname, &value);
  return value;
}

bool ReadbackNoiseEnabled() {
  const bb::Profile* profile = bb::GetProfile();
  return profile && profile->canvas.level > 0;
}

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
    base::span<uint8_t> destination) {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile || profile->canvas.level <= 0) {
    return;
  }
  if (type != GL_UNSIGNED_BYTE) {
    return;
  }
  size_t bytes_per_pixel = 0;
  if (format == GL_RGBA) {
    bytes_per_pixel = 4;
  } else if (format == GL_RGB) {
    bytes_per_pixel = 3;
  } else {
    return;
  }
  if (width <= 0 || height <= 0 ||
      static_cast<int64_t>(width) * static_cast<int64_t>(height) <
          kMinPerturbedPixels) {
    return;
  }

  // Locate the pixel rows exactly the way the GL implementation laid them out:
  // rows start `skip_bytes` into the view and are `stride` bytes apart.
  unsigned image_size_in_bytes = 0;
  unsigned padding_in_bytes = 0;
  unsigned skip_in_bytes = 0;
  if (WebGLImageConversion::ComputeImageSizeInBytes(
          format, type, width, height, 1, pack_params, &image_size_in_bytes,
          &padding_in_bytes, &skip_in_bytes) != GL_NO_ERROR) {
    return;
  }
  if (skip_in_bytes > destination.size() ||
      image_size_in_bytes > destination.size() - skip_in_bytes) {
    return;
  }
  base::span<uint8_t> image =
      destination.subspan(static_cast<size_t>(skip_in_bytes),
                          static_cast<size_t>(image_size_in_bytes));
  const size_t row_length = pack_params.row_length > 0
                                ? static_cast<size_t>(pack_params.row_length)
                                : static_cast<size_t>(width);
  const size_t stride = row_length * bytes_per_pixel + padding_in_bytes;
  const size_t row_bytes = static_cast<size_t>(width) * bytes_per_pixel;
  const bool has_alpha = bytes_per_pixel == 4;
  const uint32_t seed = profile->seed;

  for (GLsizei row = 0; row < height; ++row) {
    const int64_t fb_y = static_cast<int64_t>(y) + row;
    if (fb_y < 0 || (framebuffer_height > 0 && fb_y >= framebuffer_height)) {
      continue;  // GL did not write this row.
    }
    base::span<uint8_t> row_pixels =
        image.subspan(static_cast<size_t>(row) * stride, row_bytes);
    for (GLsizei column = 0; column < width; ++column) {
      const int64_t fb_x = static_cast<int64_t>(x) + column;
      if (fb_x < 0 || (framebuffer_width > 0 && fb_x >= framebuffer_width)) {
        continue;  // GL did not write this pixel.
      }
      const uint32_t h = PixelHash(seed, fb_x, fb_y);
      // 82% of the pixels select no channel at all.
      if ((h & 0xF) != 0 && ((h >> 4) & 0xF) != 0 && ((h >> 8) & 0xF) != 0) {
        continue;
      }
      base::span<uint8_t> pixel = row_pixels.subspan(
          static_cast<size_t>(column) * bytes_per_pixel, bytes_per_pixel);
      const uint8_t alpha = has_alpha ? pixel[3] : 255;
      if (alpha == 0) {
        continue;  // Fully transparent pixels are never touched.
      }
      for (unsigned channel = 0; channel < 3; ++channel) {
        if (((h >> (4 * channel)) & 0xF) != 0) {
          continue;
        }
        const uint8_t original = pixel[channel];
        const uint8_t forced_bit =
            static_cast<uint8_t>((h >> (12 + channel)) & 1);
        uint8_t perturbed =
            static_cast<uint8_t>((original & 0xFE) | forced_bit);
        if (perturbed > alpha) {
          // Keep premultiplied pixels valid (colour <= alpha).
          perturbed = original;
        }
        pixel[channel] = perturbed;
      }
    }
  }
}

}  // namespace blink::bb_webgl
