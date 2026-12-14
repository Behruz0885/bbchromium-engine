// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// BrowserBest Chromium (BB): deterministic read-back perturbation for Web
// Audio. See C:\BrowserBest\engine\ENGINE.md (rules 1, 2, 5) and
// third_party/blink/public/common/bb/bb_profile.h.
//
// The perturbation is applied ONLY to copies of audio data that script reads
// back (AnalyserNode output arrays, the AudioBuffer produced by an
// OfflineAudioContext, ScriptProcessorNode input buffers, the compressor's
// `reduction` attribute). The processing graph and everything that is played
// are never touched.
//
// Model: x' = x * (1 + e) with ONE relative error `e` per profile, derived from
// (seed, kSaltAudio) only, |e| in [6e-8, 1e-7]. Consequences:
//  * exact zeros, +-infinity and NaN are preserved (silence stays silence, the
//    silent-analyser -Infinity stays -Infinity, a 0 Hz oscillator still renders
//    exactly one distinct value);
//  * equal inputs map to equal outputs, so the number of distinct values in a
//    buffer can only shrink, never grow (no "all samples unique" tell);
//  * the result does not depend on read offsets or call counts, so
//    getChannelData()/copyFromChannel() and repeated reads always agree;
//  * |e| >= 6e-8 is at least half a float32 ULP for every mantissa, so every
//    non-zero sample really changes (by one ULP, two at most) and different
//    profiles produce different fingerprints.
//
// Every function is inert (returns its input unchanged) when
// blink::bb::GetProfile() is null or profile->audio.level <= 0. The scalar
// functions and PerturbSamples() are safe to call on any thread (no allocation,
// no lock, the only state is the factor of the immutable profile, computed
// once); they are nevertheless only called from the main thread.

#ifndef THIRD_PARTY_BLINK_RENDERER_MODULES_WEBAUDIO_BB_AUDIO_NOISE_H_
#define THIRD_PARTY_BLINK_RENDERER_MODULES_WEBAUDIO_BB_AUDIO_NOISE_H_

#include "base/containers/span.h"

namespace blink {

class AudioBuffer;

namespace bb_audio {

// True when profile->audio.level > 0.
bool Enabled();

// Scales one value that script is about to read.
float PerturbValue(float value);
double PerturbValue(double value);

// Scales every sample of `samples` in place. `samples` must be a read-back
// copy.
void PerturbSamples(base::span<float> samples);

// Scales every channel of an AudioBuffer in place (nullptr is ignored). Must be
// called exactly once per fill of the buffer (an OfflineAudioContext render
// target after rendering finished, or the script-visible copy of a
// ScriptProcessorNode input right after it was refilled), on the main thread,
// when no other thread can touch the buffer memory and before script can reach
// the buffer. It must never be called on the audio thread or while a lock that
// the audio thread try-locks is held.
void PerturbRenderedBuffer(AudioBuffer* buffer);

}  // namespace bb_audio
}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_MODULES_WEBAUDIO_BB_AUDIO_NOISE_H_
