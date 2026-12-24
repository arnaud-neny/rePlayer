// mvxWin_portable.cpp - NON-Windows fallback implementations (not compiled on Windows).
//  * ACM is a Windows codec API: here every acm* call reports failure, so ACM-compressed samples decode to silence.
//    (Define MVX_NO_PORTABLE_ACM to omit these and supply your own, e.g. a test double.)
//  * The file functions are thin stdio wrappers so GrainDLS can read a DLS file placed under MVX_SYSTEM_DIR.
#ifndef _WIN32
#include "mvxWin_portable.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef MVX_NO_PORTABLE_ACM
MMRESULT acmDriverEnum(ACMDRIVERENUMCB, DWORD_PTR, DWORD)                                       { return MMSYSERR_ERROR; }
MMRESULT acmDriverOpen(HACMDRIVER*, HACMDRIVERID, DWORD)                                        { return MMSYSERR_ERROR; }
MMRESULT acmDriverClose(HACMDRIVER, DWORD)                                                      { return MMSYSERR_ERROR; }
MMRESULT acmMetrics(void*, UINT, void*)                                                         { return MMSYSERR_ERROR; }
MMRESULT acmFormatEnumA(HACMDRIVER, LPACMFORMATDETAILSA, ACMFORMATENUMCBA, DWORD_PTR, DWORD)    { return MMSYSERR_ERROR; }
MMRESULT acmStreamOpen(HACMSTREAM*, HACMDRIVER, LPWAVEFORMATEX, LPWAVEFORMATEX, void*, DWORD_PTR, DWORD_PTR, DWORD) { return MMSYSERR_ERROR; }
MMRESULT acmStreamPrepareHeader(HACMSTREAM, LPACMSTREAMHEADER, DWORD)                           { return MMSYSERR_ERROR; }
MMRESULT acmStreamConvert(HACMSTREAM, LPACMSTREAMHEADER, DWORD)                                 { return MMSYSERR_ERROR; }
MMRESULT acmStreamClose(HACMSTREAM, DWORD)                                                      { return MMSYSERR_ERROR; }
#endif

UINT GetSystemDirectoryA(char* buf, UINT size)
{
    const char* d = getenv("MVX_SYSTEM_DIR"); if (!d) d = "/usr/lib";
    size_t n = strlen(d); if (n + 1 > size) return (UINT)(n + 1);
    memcpy(buf, d, n + 1); return (UINT)n;
}
HANDLE CreateFileA(const char* name, DWORD, DWORD, void*, DWORD, DWORD, HANDLE)
{
    FILE* f = fopen(name, "rb"); return f ? (HANDLE)f : INVALID_HANDLE_VALUE;
}
BOOL ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD got, void*)
{
    size_t r = fread(buf, 1, n, (FILE*)h); if (got) *got = (DWORD)r; return r == n;
}
DWORD SetFilePointer(HANDLE h, long pos, long*, DWORD) { return fseek((FILE*)h, pos, SEEK_SET) == 0 ? (DWORD)pos : 0xffffffffu; }
BOOL CloseHandle(HANDLE h) { return fclose((FILE*)h) == 0; }
#endif
