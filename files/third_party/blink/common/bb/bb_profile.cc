// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium: per-profile browser identity, delivered through ONE
// command-line switch. See C:\BrowserBest\engine\ENGINE.md and
// third_party/blink/public/common/bb/bb_profile.h (the binding contract).

#include "third_party/blink/public/common/bb/bb_profile.h"

#include <stddef.h>
#include <stdint.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64url.h"
#include "base/command_line.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/values.h"

namespace blink::bb {

// BB-PURE-BEGIN
// Pure mixing code: no Chromium dependency besides <stdint.h>. It is extracted
// by scripts and compiled stand-alone to test determinism and uniformity.
namespace {

constexpr uint32_t kGoldenRatio32 = 0x9E3779B9u;

// MurmurHash3 32-bit finalizer ("fmix32"): a bijective avalanche function.
// Every input bit flips every output bit with probability ~1/2.
constexpr uint32_t Fmix32(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85EBCA6Bu;
  h ^= h >> 13;
  h *= 0xC2B2AE35u;
  h ^= h >> 16;
  return h;
}

}  // namespace

uint32_t Hash32(uint32_t seed, uint32_t salt, uint64_t value) {
  // Each stage is Fmix32 of (previous state combined with the next input), so
  // for fixed earlier inputs the map from the next input is a bijection.
  // kGoldenRatio32 keeps an all-zero input away from the fixed point
  // Fmix32(0) == 0.
  uint32_t h = Fmix32(seed + kGoldenRatio32);
  h = Fmix32(h ^ (salt + kGoldenRatio32));
  h = Fmix32(h ^ static_cast<uint32_t>(value & 0xFFFFFFFFu));
  h = Fmix32((h + kGoldenRatio32) ^ static_cast<uint32_t>(value >> 32));
  return h;
}

double UnitNoise(uint32_t seed, uint32_t salt, uint64_t value) {
  // 2^31 divides 2^32 exactly, so the result is in [-1.0, 1.0 - 2^-31].
  return static_cast<double>(Hash32(seed, salt, value)) / 2147483648.0 - 1.0;
}
// BB-PURE-END

namespace {

// Everything below is defensive parsing. Rules:
//  * a wrong type, an out-of-range number or a malformed string drops THAT
//    field only (the hook then takes Chromium's original path);
//  * list fields are all-or-nothing: one malformed element drops the list;
//  * nothing here can CHECK/crash on attacker- or typo-controlled input;
//  * nothing is logged with a value.

constexpr size_t kMaxJsonDepth = 8;
constexpr size_t kMaxUaStringLength = 512;
constexpr size_t kMaxShortStringLength = 64;
constexpr size_t kMaxGpuStringLength = 256;
constexpr size_t kMaxBrands = 16;
constexpr size_t kMaxLanguages = 16;
constexpr size_t kMaxLanguageLength = 35;
constexpr size_t kMaxFonts = 1024;
constexpr size_t kMaxFontNameLength = 128;
constexpr size_t kMaxWebGlParams = 64;
constexpr size_t kMaxWebGlParamValues = 4;
constexpr double kMaxSeed = 4294967295.0;

bool IsPrintableAscii(std::string_view s) {
  for (char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u > 0x7E) {
      return false;
    }
  }
  return true;
}

// A font family name may contain any UTF-8 (the JSON reader already rejected
// invalid UTF-8) but no control characters.
bool HasNoControlCharacters(std::string_view s) {
  for (char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F) {
      return false;
    }
  }
  return true;
}

bool IsLanguageTag(std::string_view s) {
  if (s.empty() || s.size() > kMaxLanguageLength) {
    return false;
  }
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool IsTimeZoneId(std::string_view s) {
  if (s.empty() || s.size() > kMaxShortStringLength) {
    return false;
  }
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '/' || c == '_' ||
                    c == '-' || c == '+';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool IsWebGlParamName(std::string_view s) {
  if (s.empty() || s.size() > kMaxShortStringLength) {
    return false;
  }
  for (char c : s) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '_';
    if (!ok) {
      return false;
    }
  }
  return true;
}

// A string of printable ASCII, 0..max_length bytes. Empty is allowed (for
// example UA-CH "model" is legitimately "").
std::optional<std::string> ReadAsciiString(const base::DictValue& dict,
                                           std::string_view key,
                                           size_t max_length) {
  const std::string* value = dict.FindString(key);
  if (!value || value->size() > max_length || !IsPrintableAscii(*value)) {
    return std::nullopt;
  }
  return *value;
}

// Same, but the value must not be empty.
std::optional<std::string> ReadNonEmptyAsciiString(const base::DictValue& dict,
                                                   std::string_view key,
                                                   size_t max_length) {
  std::optional<std::string> value = ReadAsciiString(dict, key, max_length);
  if (value && value->empty()) {
    return std::nullopt;
  }
  return value;
}

std::optional<int> ReadIntInRange(const base::DictValue& dict,
                                  std::string_view key,
                                  int min,
                                  int max) {
  const std::optional<int> value = dict.FindInt(key);
  if (!value || *value < min || *value > max) {
    return std::nullopt;
  }
  return value;
}

// Parses [["brand", "version"], ...]. Returns {} on any malformed element.
std::vector<BrandVersion> ReadBrandList(const base::DictValue& dict,
                                        std::string_view key) {
  const base::ListValue* list = dict.FindList(key);
  if (!list || list->empty() || list->size() > kMaxBrands) {
    return {};
  }
  std::vector<BrandVersion> result;
  result.reserve(list->size());
  for (const base::Value& entry : *list) {
    if (!entry.is_list()) {
      return {};
    }
    const base::ListValue& pair = entry.GetList();
    if (pair.size() != 2 || !pair[0].is_string() || !pair[1].is_string()) {
      return {};
    }
    const std::string& brand = pair[0].GetString();
    const std::string& version = pair[1].GetString();
    // Brands and versions end up inside quoted structured-header strings:
    // forbid the two characters that would need escaping.
    const auto is_header_safe = [](const std::string& s, size_t max_length) {
      return !s.empty() && s.size() <= max_length && IsPrintableAscii(s) &&
             s.find_first_of("\"\\") == std::string::npos;
    };
    if (!is_header_safe(brand, kMaxShortStringLength) ||
        !is_header_safe(version, kMaxShortStringLength)) {
      return {};
    }
    result.push_back(BrandVersion{brand, version});
  }
  return result;
}

std::vector<std::string> ReadLanguageList(const base::DictValue& dict,
                                          std::string_view key) {
  const base::ListValue* list = dict.FindList(key);
  if (!list || list->empty() || list->size() > kMaxLanguages) {
    return {};
  }
  std::vector<std::string> result;
  result.reserve(list->size());
  for (const base::Value& entry : *list) {
    if (!entry.is_string() || !IsLanguageTag(entry.GetString())) {
      return {};
    }
    result.push_back(entry.GetString());
  }
  return result;
}

std::optional<UaProfile> ParseUa(const base::DictValue& dict) {
  UaProfile ua;
  ua.string = ReadNonEmptyAsciiString(dict, "string", kMaxUaStringLength);
  ua.brands = ReadBrandList(dict, "brands");
  ua.full_version_list = ReadBrandList(dict, "full_version_list");
  ua.full_version = ReadNonEmptyAsciiString(dict, "full_version",
                                            kMaxShortStringLength);
  ua.platform = ReadNonEmptyAsciiString(dict, "platform", kMaxShortStringLength);
  ua.platform_version =
      ReadAsciiString(dict, "platform_version", kMaxShortStringLength);
  ua.architecture = ReadAsciiString(dict, "architecture", kMaxShortStringLength);
  ua.bitness = ReadAsciiString(dict, "bitness", kMaxShortStringLength);
  ua.model = ReadAsciiString(dict, "model", kMaxShortStringLength);
  ua.wow64 = dict.FindBool("wow64");
  ua.mobile = dict.FindBool("mobile");
  ua.nav_platform =
      ReadNonEmptyAsciiString(dict, "nav_platform", kMaxShortStringLength);
  return ua;
}

std::optional<NavigatorProfile> ParseNavigator(const base::DictValue& dict) {
  NavigatorProfile navigator;
  navigator.hardware_concurrency = ReadIntInRange(dict, "hardware_concurrency",
                                                  /*min=*/1, /*max=*/256);
  // navigator.deviceMemory on desktop is the nearest power of two clamped to
  // [2, 32] GB (blink/common/device_memory/approximated_device_memory.cc), so
  // nothing else can be produced by genuine Chromium.
  const std::optional<int> device_memory =
      ReadIntInRange(dict, "device_memory_gb", /*min=*/2, /*max=*/32);
  if (device_memory && (*device_memory & (*device_memory - 1)) == 0) {
    navigator.device_memory_gb = device_memory;
  }
  navigator.languages = ReadLanguageList(dict, "languages");
  navigator.max_touch_points =
      ReadIntInRange(dict, "max_touch_points", /*min=*/0, /*max=*/64);
  return navigator;
}

std::optional<ScreenProfile> ParseScreen(const base::DictValue& dict) {
  ScreenProfile screen;
  screen.width = ReadIntInRange(dict, "width", 1, 65535);
  screen.height = ReadIntInRange(dict, "height", 1, 65535);
  screen.avail_width = ReadIntInRange(dict, "avail_width", 1, 65535);
  screen.avail_height = ReadIntInRange(dict, "avail_height", 1, 65535);
  screen.color_depth = ReadIntInRange(dict, "color_depth", 1, 48);
  screen.pixel_depth = ReadIntInRange(dict, "pixel_depth", 1, 48);
  return screen;
}

std::optional<WebGlProfile> ParseWebGl(const base::DictValue& dict) {
  WebGlProfile webgl;
  webgl.vendor = ReadNonEmptyAsciiString(dict, "vendor", kMaxGpuStringLength);
  webgl.renderer =
      ReadNonEmptyAsciiString(dict, "renderer", kMaxGpuStringLength);
  const base::DictValue* params = dict.FindDict("params");
  if (params && params->size() <= kMaxWebGlParams) {
    for (const auto [name, value] : *params) {
      if (!IsWebGlParamName(name)) {
        continue;
      }
      WebGlParam param;
      param.name = name;
      if (const std::optional<double> number = value.GetIfDouble()) {
        param.values.push_back(*number);
      } else if (value.is_list()) {
        const base::ListValue& list = value.GetList();
        if (list.empty() || list.size() > kMaxWebGlParamValues) {
          continue;
        }
        bool all_numbers = true;
        for (const base::Value& element : list) {
          const std::optional<double> element_number = element.GetIfDouble();
          if (!element_number) {
            all_numbers = false;
            break;
          }
          param.values.push_back(*element_number);
        }
        if (!all_numbers) {
          continue;
        }
      } else {
        continue;
      }
      // A non-finite number cannot come out of the JSON reader, but be safe.
      bool finite = true;
      for (double v : param.values) {
        finite = finite && std::isfinite(v);
      }
      if (finite) {
        webgl.params.push_back(std::move(param));
      }
    }
  }
  return webgl;
}

std::optional<WebGpuProfile> ParseWebGpu(const base::DictValue& dict) {
  WebGpuProfile webgpu;
  webgpu.vendor = ReadAsciiString(dict, "vendor", kMaxGpuStringLength);
  webgpu.architecture =
      ReadAsciiString(dict, "architecture", kMaxGpuStringLength);
  webgpu.device = ReadAsciiString(dict, "device", kMaxGpuStringLength);
  webgpu.description =
      ReadAsciiString(dict, "description", kMaxGpuStringLength);
  return webgpu;
}

// {"noise": 0|1}. Anything else leaves the surface off.
NoiseProfile ParseNoise(const base::DictValue* dict) {
  NoiseProfile noise;
  if (dict) {
    noise.level = ReadIntInRange(*dict, "noise", /*min=*/0, /*max=*/1)
                      .value_or(0);
  }
  return noise;
}

FontsProfile ParseFonts(const base::DictValue* dict) {
  FontsProfile fonts;
  if (!dict) {
    return fonts;
  }
  const std::string* mode = dict->FindString("mode");
  const base::ListValue* list = dict->FindList("list");
  if (!mode || *mode != "allowlist" || !list || list->empty() ||
      list->size() > kMaxFonts) {
    // Unknown mode, or an allowlist with nothing in it (which would hide every
    // font): stay off rather than break text rendering.
    return fonts;
  }
  std::vector<std::string> names;
  names.reserve(list->size());
  for (const base::Value& entry : *list) {
    if (!entry.is_string()) {
      return fonts;
    }
    const std::string& name = entry.GetString();
    if (name.empty() || name.size() > kMaxFontNameLength ||
        !HasNoControlCharacters(name)) {
      return fonts;
    }
    names.push_back(name);
  }
  fonts.mode = FontMode::kAllowlist;
  fonts.list = std::move(names);
  return fonts;
}

std::optional<MediaProfile> ParseMedia(const base::DictValue& dict) {
  MediaProfile media;
  media.audio_inputs = ReadIntInRange(dict, "audio_inputs", 0, 16);
  media.video_inputs = ReadIntInRange(dict, "video_inputs", 0, 16);
  media.audio_outputs = ReadIntInRange(dict, "audio_outputs", 0, 16);
  return media;
}

bool ParseProfileDict(const base::DictValue& root, Profile* out) {
  // Version gate: only schema v1 is understood.
  const std::optional<int> version = root.FindInt("v");
  if (!version || *version != 1) {
    return false;
  }
  // The seed is required. Values above INT_MAX are parsed as doubles by the
  // JSON reader, hence FindDouble.
  const std::optional<double> seed = root.FindDouble("seed");
  if (!seed || !std::isfinite(*seed) || *seed < 0.0 || *seed > kMaxSeed ||
      *seed != std::floor(*seed)) {
    return false;
  }

  Profile profile;
  profile.version = 1;
  profile.seed = static_cast<uint32_t>(*seed);

  if (const base::DictValue* ua = root.FindDict("ua")) {
    profile.ua = ParseUa(*ua);
  }
  if (const base::DictValue* navigator = root.FindDict("navigator")) {
    profile.navigator = ParseNavigator(*navigator);
  }
  if (const base::DictValue* screen = root.FindDict("screen")) {
    profile.screen = ParseScreen(*screen);
  }
  if (const std::string* timezone = root.FindString("timezone")) {
    if (IsTimeZoneId(*timezone)) {
      profile.timezone = *timezone;
    }
  }
  if (const base::DictValue* webgl = root.FindDict("webgl")) {
    profile.webgl = ParseWebGl(*webgl);
  }
  if (const base::DictValue* webgpu = root.FindDict("webgpu")) {
    profile.webgpu = ParseWebGpu(*webgpu);
  }
  profile.canvas = ParseNoise(root.FindDict("canvas"));
  profile.audio = ParseNoise(root.FindDict("audio"));
  profile.rects = ParseNoise(root.FindDict("rects"));
  profile.fonts = ParseFonts(root.FindDict("fonts"));
  if (const base::DictValue* media = root.FindDict("media")) {
    profile.media = ParseMedia(*media);
  }

  *out = std::move(profile);
  return true;
}

// Reads the switch of THIS process. nullptr when absent or invalid.
std::unique_ptr<const Profile> LoadProfileFromCommandLine() {
  const base::CommandLine* command_line = base::CommandLine::ForCurrentProcess();
  if (!command_line->HasSwitch(kProfileSwitch)) {
    return nullptr;
  }
  auto profile = std::make_unique<Profile>();
  if (ParseProfileSwitchValue(command_line->GetSwitchValueASCII(kProfileSwitch),
                              profile.get())) {
    return profile;
  }
  // Warn once, from the browser process only (child processes have --type=),
  // and never print the value.
  if (!command_line->HasSwitch("type")) {
    LOG(WARNING) << "--" << kProfileSwitch
                 << " is present but invalid; it is ignored.";
  }
  return nullptr;
}

}  // namespace

bool ParseProfileSwitchValue(const std::string& value, Profile* out) {
  if (!out || value.empty() || value.size() > kMaxSwitchLength) {
    return false;
  }
  // RFC 4648 section 5. The contract says "no padding"; IGNORE_PADDING accepts
  // that and also tolerates a manager that adds '=' (a strict superset).
  std::string json;
  if (!base::Base64UrlDecode(value, base::Base64UrlDecodePolicy::IGNORE_PADDING,
                             &json)) {
    return false;
  }
  const std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC, kMaxJsonDepth);
  if (!root) {
    return false;
  }
  return ParseProfileDict(*root, out);
}

const Profile* GetProfile() {
  // Do not latch a "no profile" answer if someone asks before the command line
  // exists (unit tests, very early start-up). Real processes initialize it
  // before any Blink or content code runs.
  if (!base::CommandLine::InitializedForCurrentProcess()) {
    return nullptr;
  }
  // Function-local static: initialization is thread-safe (C++11), the object
  // is immutable afterwards and intentionally never destroyed.
  static const base::NoDestructor<std::unique_ptr<const Profile>> profile(
      LoadProfileFromCommandLine());
  return profile->get();
}

}  // namespace blink::bb
