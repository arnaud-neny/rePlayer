#pragma once

#include <stdint.h>

// The original synth is written in assembly with 32 bits integers, everything wraps
namespace dream
{
    inline int32_t MulHigh(int32_t a, int32_t b) { return int32_t((int64_t(a) * b) >> 32); }
    inline uint32_t MulHighUnsigned(uint32_t a, uint32_t b) { return uint32_t((uint64_t(a) * b) >> 32); }
    inline int32_t MulShift31(int32_t a, int32_t b) { return int32_t((int64_t(a) * b) >> 31); }
    inline int32_t MulShift30(int32_t a, int32_t b) { return int32_t((int64_t(a) * b) >> 30); }
    inline int32_t MulLow(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

    inline int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
    template <typename... Args>
    inline int32_t Add(int32_t a, int32_t b, Args... args) { return Add(Add(a, b), args...); }
    inline int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
    inline int32_t Shl(int32_t a, uint32_t shift) { return int32_t(uint32_t(a) << shift); }
    inline bool AddOverflows(int32_t a, int32_t b) { return int64_t(a) + b != Add(a, b); }

    // move the value toward its target
    inline void Smooth(int32_t& value, int32_t target, int32_t speed) { value = Add(value, MulHigh(Sub(target, value), speed)); }
}
// namespace dream
