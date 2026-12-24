// mvxTypes.h - common types/helpers shared by every module (x64-clean replacement for Ghidra's "undefined4" etc.)
#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <climits>

// float->int conversions with x86 semantics (the original used cvttss2si / _ftol3 / _dtol3).
static inline int32_t mvx_cvtt32(double x)      // cvttsd2si r32: 0x80000000 on overflow/NaN
{
    if (!(x > -2147483649.0 && x < 2147483648.0)) return INT32_MIN;
    return (int32_t)x;
}
static inline int32_t mvx_ftol3(double x)       // low dword of _ftol3/_dtol3 (int64 truncation)
{
    if (!(x > -9223372036854775808.0 && x < 9223372036854775808.0)) return 0;
    return (int32_t)(int64_t)x;
}
// Denormal "killer" the original compiler baked into the DSP code (float 0x179abe15 ~ 1e-24).
static const float MVX_DENORM = 1e-24f;

// The song file stores every machine's parameter rows column-major (all ticks of param 0, then param 1 ...).
// The machine constructors transpose them into row-major; this is that loop, shared.
struct mvxTickData {
    uint8_t* rows;
    int      numTicks;
    int      stride;
    int      cur;
    mvxTickData() : rows(nullptr), numTicks(0), stride(0), cur(0) {}
    ~mvxTickData() { delete[] rows; }
    void Load(int ticks, const uint8_t* src, int rowSize)
    {
        numTicks = ticks; stride = rowSize; cur = 0;
        delete[] rows;
        rows = new uint8_t[(size_t)ticks * (size_t)rowSize + 1]();
        for (int i = 0; i < ticks; i++)
            for (int j = 0; j < rowSize; j++)
                rows[(size_t)i * rowSize + j] = src[i + (size_t)j * ticks];
    }
    const uint8_t* Next() { return (cur < numTicks) ? rows + (size_t)(cur++) * stride : nullptr; }
    mvxTickData(const mvxTickData&) = delete;
    mvxTickData& operator=(const mvxTickData&) = delete;
};
// Copy a row into the live parameter bytes, skipping 0xFF ("no change").
static inline void mvxApplyRow(uint8_t* dst, const uint8_t* row, int n)
{
    for (int j = 0; j < n; j++) if (row[j] != 0xff) dst[j] = row[j];
}
