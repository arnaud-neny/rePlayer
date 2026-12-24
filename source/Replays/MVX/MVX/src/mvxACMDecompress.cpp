#include "mvxACMDecompress.h"
#include "mvxContext.h"
#include <cstdlib>

BOOL CALLBACK DriverEnumCallback(HACMDRIVERID hadid, DWORD_PTR dwInstance, DWORD)
{
    mvxContext* ctx = (mvxContext*)dwInstance;
    if (ctx->acmDriverId == nullptr) {
        HACMDRIVER had = nullptr;
        acmDriverOpen(&had, hadid, 0);
        DWORD maxSize = 0;
        acmMetrics(nullptr, ACM_METRIC_MAX_SIZE_FORMAT, &maxSize);
        void* fmt = malloc(maxSize);
        memset(fmt, 0, maxSize);
        ACMFORMATDETAILSA afd;
        memset(&afd, 0, sizeof(afd));
        afd.cbStruct = sizeof(afd);                 // 0x98 on x86; larger on x64 (it holds a pointer)
        afd.dwFormatIndex = 0;
        afd.pwfx = (LPWAVEFORMATEX)fmt;
        afd.cbwfx = maxSize;
        acmFormatEnumA(had, &afd, FormatEnumCallback, dwInstance, 0);
        free(fmt);
        acmDriverClose(had, 0);
    }
    return TRUE;
}

BOOL CALLBACK FormatEnumCallback(HACMDRIVERID hadid, LPACMFORMATDETAILSA pafd, DWORD_PTR dwInstance, DWORD)
{
    mvxContext* ctx = (mvxContext*)dwInstance;
    const WAVEFORMATEX* w = pafd->pwfx;
    if (w->wFormatTag == WAVE_FORMAT_GSM610 && w->nChannels == 1 && w->nSamplesPerSec == 44100)
        ctx->acmDriverId = (void*)hadid;
    return TRUE;
}

bool mvxACMDecompress(mvxContext* ctx, const void* srcFormat, const void* src, uint32_t srcBytes, void* dst, uint32_t dstBytes, uint32_t* dstUsed)
{
    const WAVEFORMATEX* sf = (const WAVEFORMATEX*)srcFormat;
    WAVEFORMATEX dwfx = { WAVE_FORMAT_PCM, 1, 44100, 88200, 2, 16, 0 };      // PCM destination: mono, 16 bit...
    dwfx.nSamplesPerSec  = sf->nSamplesPerSec;                               // ...at the sample's own rate
    dwfx.nAvgBytesPerSec = sf->nSamplesPerSec * 2;

    acmDriverEnum(DriverEnumCallback, (DWORD_PTR)ctx, 0);
    HACMDRIVER had = nullptr;
    acmDriverOpen(&had, (HACMDRIVERID)ctx->acmDriverId, 0);
    HACMSTREAM hs = nullptr;
    acmStreamOpen(&hs, had, (LPWAVEFORMATEX)sf, &dwfx, nullptr, 0, 0, ACM_STREAMOPENF_NONREALTIME);

    ACMSTREAMHEADER ash;
    memset(&ash, 0, sizeof(ash));
    ash.cbStruct     = sizeof(ash);                      // 0x54 on x86; larger on x64
    ash.pbSrc        = (LPBYTE)src;
    ash.cbSrcLength  = srcBytes;
    ash.pbDst        = (LPBYTE)dst;
    ash.cbDstLength  = dstBytes;
    acmStreamPrepareHeader(hs, &ash, 0);
    acmStreamConvert(hs, &ash, 0);
    acmStreamClose(hs, 0);
    acmDriverClose(had, 0);
    if (dstUsed) *dstUsed = ash.cbDstLengthUsed;
    return true;
}
