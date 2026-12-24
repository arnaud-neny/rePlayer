#pragma once
#include "mvxTypes.h"
#include "mvxWin.h"

struct mvxContext;

// The two enumeration callbacks of the original. 'dwInstance' carries the owning mvxContext*, so the driver found for GSM 6.10
// is remembered per instance instead of in a process-wide global.
BOOL CALLBACK DriverEnumCallback(HACMDRIVERID hadid, DWORD_PTR dwInstance, DWORD fdwSupport);
BOOL CALLBACK FormatEnumCallback(HACMDRIVERID hadid, LPACMFORMATDETAILSA pafd, DWORD_PTR dwInstance, DWORD fdwSupport);

// The ACM call sequence the Sampler and Grain constructors perform inline in the original library
// (driver search, open, convert, close). Returns the number of PCM bytes produced via *dstUsed.
bool mvxACMDecompress(mvxContext* ctx, const void* srcFormat /* GSM610WAVEFORMAT, 20 bytes */, const void* src, uint32_t srcBytes,
                      void* dst, uint32_t dstBytes, uint32_t* dstUsed);
