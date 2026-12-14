// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium (BB): deterministic read-back perturbation for Web
// Audio. See bb_audio_noise.h.

#include "third_party/blink/renderer/modules/webaudio/bb_audio_noise.h"

#include <stdint.h>

#include <cmath>

#include "base/containers/span.h"
#include "third_party/blink/public/common/bb/bb_profile.h"
#include "third_party/blink/renderer/core/typed_arrays/array_buffer_view_helpers.h"
#include "third_party/blink/renderer/core/typed_arrays/dom_typed_array.h"
#include "third_party/blink/renderer/modules/webaudio/audio_buffer.h"

namespace blink::bb_audio {

namespace {

// Bounds of |e|. ENGINE.md rule 5 caps the relative change at 1e-7; the lower
// bound (about 6e-8 = 2^-24) is half a float32 ULP at mantissa 1.0, the largest
// half-ULP relative to the value, so that no non-zero sample can round back to
// itself. Both are deliberately in one place: the owner may widen them.
constexpr double kMinRelativeShift = 6.0e-8;
constexpr double kMaxRelativeShift = 1.0e-7;

// Sub-key of the one per-profile factor, so a future second audio stream can
// use another key without correlating with this one.
constexpr uint64_t kGainKey = 1;

// The multiplicative factor of `profile`, or 0.0 when the perturbation is off.
double ComputeGain(const bb::Profile& profile) {
  if (profile.audio.level <= 0) {
    return 0.0;
  }
  // Uniform in [-1, 1): the sign selects the direction, the magnitude is mapped
  // onto [kMinRelativeShift, kMaxRelativeShift].
  const double n = bb::UnitNoise(profile.seed, bb::kSaltAudio, kGainKey);
  const double shift = kMinRelativeShift +
                       (kMaxRelativeShift - kMinRelativeShift) * std::fabs(n);
  return n < 0.0 ? 1.0 - shift : 1.0 + shift;
}

// The profile's multiplicative factor, or 0.0 when the perturbation is off.
// The profile is immutable and lives as long as the process, so the factor is
// computed once (function-local static: thread-safe initialisation, no lock
// afterwards). It is NOT latched while GetProfile() is still null. This keeps
// the per-element byte loops of the analyser at one load per call.
double ActiveGain() {
  const bb::Profile* profile = bb::GetProfile();
  if (!profile) {
    return 0.0;
  }
  static const double gain = ComputeGain(*profile);
  return gain;
}

float ScaleFloat(float value, double gain) {
  if (value == 0.0f || !std::isfinite(value)) {
    return value;
  }
  const float scaled = static_cast<float>(static_cast<double>(value) * gain);
  return std::isfinite(scaled) ? scaled : value;
}

double ScaleDouble(double value, double gain) {
  if (value == 0.0 || !std::isfinite(value)) {
    return value;
  }
  const double scaled = value * gain;
  return std::isfinite(scaled) ? scaled : value;
}

}  // namespace

bool Enabled() {
  return ActiveGain() != 0.0;
}

float PerturbValue(float value) {
  const double gain = ActiveGain();
  return gain == 0.0 ? value : ScaleFloat(value, gain);
}

double PerturbValue(double value) {
  const double gain = ActiveGain();
  return gain == 0.0 ? value : ScaleDouble(value, gain);
}

void PerturbSamples(base::span<float> samples) {
  const double gain = ActiveGain();
  if (gain == 0.0) {
    return;
  }
  for (float& sample : samples) {
    sample = ScaleFloat(sample, gain);
  }
}

void PerturbRenderedBuffer(AudioBuffer* buffer) {
  if (!buffer) {
    return;
  }
  const double gain = ActiveGain();
  if (gain == 0.0) {
    return;
  }
  for (unsigned channel = 0; channel < buffer->numberOfChannels(); ++channel) {
    if (NotShared<DOMFloat32Array> data = buffer->getChannelData(channel)) {
      for (float& sample : data->AsSpan()) {
        sample = ScaleFloat(sample, gain);
      }
    }
  }
}

}  // namespace blink::bb_audio
