// Output sanitizing for Player::render (internal; header-only so tests can use it).
//
// The synth core is faithful to the original engines, including the ones whose
// 64-bit-precision render mode (RENDERFPU_PC64_CHOP, Quite "ino") produces NaN
// in the global compressor on near-silent input. Player::render never hands a
// non-finite sample to the caller: every NaN/Inf output sample is replaced by
// 0.0f before anything else looks at the buffer (so SongEnd::AfterTail's quiet
// detection sees silence there).
#pragma once
#include <stdint.h>
#include <string.h>

namespace v2redux { namespace detail {

// Replace non-finite samples in buf[0..n) with 0.0f; returns how many were
// replaced. Bit test on the exponent field, so it is immune to -ffast-math.
inline uint32_t sanitizeSamples(float *buf, uint32_t n)
{
  uint32_t bad = 0;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t u;
    memcpy(&u, &buf[i], 4);
    if ((u & 0x7f800000u) == 0x7f800000u) {
      const float z = 0.0f;
      buf[i] = z;
      bad++;
    }
  }
  return bad;
}

}} // namespace v2redux::detail
