// TEST DOUBLE for the ACM codec, used only by the Linux verification build (compile the library with
// -DMVX_NO_PORTABLE_ACM and link this file). "Decoding" is a byte copy, so test songs store PCM as their "compressed" data.
// On Windows the real msacm32 is used and this file is not part of the build.
#include "../src/mvxWin_portable.h"
#include <cstring>
MMRESULT acmDriverEnum(ACMDRIVERENUMCB, DWORD_PTR, DWORD)        { return 0; }
MMRESULT acmDriverOpen(HACMDRIVER* h, HACMDRIVERID, DWORD)       { *h = (HACMDRIVER)1; return 0; }
MMRESULT acmDriverClose(HACMDRIVER, DWORD)                       { return 0; }
MMRESULT acmMetrics(void*, UINT, void* out)                      { *(DWORD*)out = 0x30; return 0; }
MMRESULT acmFormatEnumA(HACMDRIVER, LPACMFORMATDETAILSA, ACMFORMATENUMCBA, DWORD_PTR, DWORD) { return 0; }
MMRESULT acmStreamOpen(HACMSTREAM* h, HACMDRIVER, LPWAVEFORMATEX, LPWAVEFORMATEX, void*, DWORD_PTR, DWORD_PTR, DWORD) { *h = (HACMSTREAM)1; return 0; }
MMRESULT acmStreamPrepareHeader(HACMSTREAM, LPACMSTREAMHEADER, DWORD) { return 0; }
MMRESULT acmStreamClose(HACMSTREAM, DWORD)                       { return 0; }
MMRESULT acmStreamConvert(HACMSTREAM, LPACMSTREAMHEADER h, DWORD)
{
    DWORD n = h->cbSrcLength < h->cbDstLength ? h->cbSrcLength : h->cbDstLength;
    memcpy(h->pbDst, h->pbSrc, n); h->cbSrcLengthUsed = n; h->cbDstLengthUsed = n; return 0;
}
