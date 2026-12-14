// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: per-profile browser identity, delivered through ONE command-line switch.
//
// This header is the BINDING C++ contract of the patch set (see C:\BrowserBest\engine\ENGINE.md).
// Every patch reads values only through GetProfile(); nothing else parses the switch.
// bb_profile.cc is written by the "core" patch author; other authors code against this header.

#ifndef THIRD_PARTY_BLINK_PUBLIC_COMMON_BB_BB_PROFILE_H_
#define THIRD_PARTY_BLINK_PUBLIC_COMMON_BB_BB_PROFILE_H_

#include <stdint.h>

#include <optional>
#include <string>
#include <vector>

#include "third_party/blink/public/common/common_export.h"

namespace blink::bb {

// `--bb-profile=<base64url(JSON), no padding>`; see ENGINE.md section 1 for the schema.
inline constexpr char kProfileSwitch[] = "bb-profile";

// Hard cap of the switch value (characters); longer values are ignored as invalid. The largest profile the
// manager generates (full Windows 11 font list, richest GPU table entry) is below 4000 characters; the cap
// is kept well under the 32767 character CreateProcess limit, which Chromium's own child switches also use.
inline constexpr size_t kMaxSwitchLength = 16000;

// Salts: one per surface so that the noise of different surfaces is uncorrelated.
inline constexpr uint32_t kSaltCanvas = 0x43414E56;  // 'CANV'
inline constexpr uint32_t kSaltAudio = 0x41554449;   // 'AUDI'
inline constexpr uint32_t kSaltRects = 0x52454354;   // 'RECT'
inline constexpr uint32_t kSaltWebGl = 0x57474C31;   // 'WGL1'
inline constexpr uint32_t kSaltFonts = 0x464F4E54;   // 'FONT'

struct BrandVersion {
  std::string brand;
  std::string version;
};

struct UaProfile {
  std::optional<std::string> string;  // full User-Agent header / navigator.userAgent
  std::vector<BrandVersion> brands;             // empty = keep Chromium's value
  std::vector<BrandVersion> full_version_list;  // empty = keep Chromium's value
  std::optional<std::string> full_version;
  std::optional<std::string> platform;          // UA-CH "Windows"
  std::optional<std::string> platform_version;  // UA-CH "15.0.0"
  std::optional<std::string> architecture;      // "x86"
  std::optional<std::string> bitness;           // "64"
  std::optional<std::string> model;             // ""
  std::optional<bool> wow64;
  std::optional<bool> mobile;
  std::optional<std::string> nav_platform;  // navigator.platform, "Win32"
};

struct NavigatorProfile {
  std::optional<int> hardware_concurrency;
  std::optional<int> device_memory_gb;  // desktop Chromium reports a power of two in [2, 32]
  std::vector<std::string> languages;   // navigator.languages and Accept-Language, in order
  std::optional<int> max_touch_points;
};

struct ScreenProfile {
  std::optional<int> width;
  std::optional<int> height;
  std::optional<int> avail_width;
  std::optional<int> avail_height;
  std::optional<int> color_depth;
  std::optional<int> pixel_depth;
};

struct WebGlParam {
  std::string name;  // e.g. "MAX_TEXTURE_SIZE" (the WebGL constant name without "GL_")
  std::vector<double> values;  // 1 value, or 2 for MAX_VIEWPORT_DIMS / ALIASED_*_RANGE
};

struct WebGlProfile {
  std::optional<std::string> vendor;    // UNMASKED_VENDOR_WEBGL
  std::optional<std::string> renderer;  // UNMASKED_RENDERER_WEBGL
  std::vector<WebGlParam> params;
};

struct WebGpuProfile {
  std::optional<std::string> vendor;
  std::optional<std::string> architecture;
  std::optional<std::string> device;
  std::optional<std::string> description;
};

// level 0 = off, 1 = the documented small deterministic noise.
struct NoiseProfile {
  int level = 0;
};

enum class FontMode { kOff, kAllowlist };

struct FontsProfile {
  FontMode mode = FontMode::kOff;
  std::vector<std::string> list;  // family names, compared case-insensitively
};

struct MediaProfile {
  std::optional<int> audio_inputs;
  std::optional<int> video_inputs;
  std::optional<int> audio_outputs;
};

struct Profile {
  int version = 1;
  uint32_t seed = 0;
  std::optional<UaProfile> ua;
  std::optional<NavigatorProfile> navigator;
  std::optional<ScreenProfile> screen;
  std::optional<std::string> timezone;  // IANA id, "Europe/Berlin"
  std::optional<WebGlProfile> webgl;
  std::optional<WebGpuProfile> webgpu;
  NoiseProfile canvas;
  NoiseProfile audio;
  NoiseProfile rects;
  FontsProfile fonts;
  std::optional<MediaProfile> media;
};

// The profile of this process, parsed once from the command line (thread-safe, immutable).
// nullptr when the switch is absent or invalid: EVERY hook must then take Chromium's original path.
BLINK_COMMON_EXPORT const Profile* GetProfile();

// Parses base64url(JSON). Exposed for tests and for the browser process. false = invalid.
BLINK_COMMON_EXPORT bool ParseProfileSwitchValue(const std::string& value,
                                                 Profile* out);

// Deterministic mixing (an avalanche hash such as splitmix32/murmur3 finalizer over seed, salt, value).
// No state, no randomness: the same inputs always give the same output, in every process.
BLINK_COMMON_EXPORT uint32_t Hash32(uint32_t seed, uint32_t salt, uint64_t value);

// Uniform in [-1.0, 1.0), derived from Hash32.
BLINK_COMMON_EXPORT double UnitNoise(uint32_t seed, uint32_t salt, uint64_t value);

}  // namespace blink::bb

#endif  // THIRD_PARTY_BLINK_PUBLIC_COMMON_BB_BB_PROFILE_H_
