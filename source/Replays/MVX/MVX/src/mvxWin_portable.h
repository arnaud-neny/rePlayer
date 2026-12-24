// mvxWin_portable.h - declarations of the Win32/ACM subset used by the library, for NON-Windows builds only.
// Layouts match the Windows definitions (WAVEFORMATEX is 1-byte packed; ACMSTREAMHEADER/ACMFORMATDETAILS contain
// pointers, so their size differs between x86 and x64 exactly as on Windows).
#pragma once
#include <cstdint>
#include <cstddef>
typedef int            BOOL;
typedef uint16_t       WORD;
typedef uint32_t       DWORD;
typedef uint32_t       UINT;
typedef uintptr_t      DWORD_PTR;
typedef uint8_t*       LPBYTE;
typedef void*          HANDLE;
typedef void*          LPVOID;
typedef const void*    LPCVOID;
typedef DWORD*         LPDWORD;
typedef UINT           MMRESULT;
typedef struct HACMDRIVERID__* HACMDRIVERID;
typedef struct HACMDRIVER__*   HACMDRIVER;
typedef struct HACMSTREAM__*   HACMSTREAM;
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define MMSYSERR_NOERROR 0
#define MMSYSERR_ERROR 1
#define WAVE_FORMAT_PCM 1
#define WAVE_FORMAT_GSM610 0x0031
#define ACM_STREAMOPENF_NONREALTIME 0x00000004
#define ACM_METRIC_MAX_SIZE_FORMAT 50
#define ACMFORMATDETAILS_FORMAT_CHARS 128
#define GENERIC_READ 0x80000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 3
#define FILE_BEGIN 0
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#pragma pack(push, 1)
typedef struct tWAVEFORMATEX { WORD wFormatTag; WORD nChannels; DWORD nSamplesPerSec; DWORD nAvgBytesPerSec;
                               WORD nBlockAlign; WORD wBitsPerSample; WORD cbSize; } WAVEFORMATEX, *LPWAVEFORMATEX;
#pragma pack(pop)
typedef struct tACMFORMATDETAILSA { DWORD cbStruct; DWORD dwFormatIndex; DWORD dwFormatTag; DWORD fdwSupport;
                                    LPWAVEFORMATEX pwfx; DWORD cbwfx; char szFormat[ACMFORMATDETAILS_FORMAT_CHARS]; }
        ACMFORMATDETAILSA, *LPACMFORMATDETAILSA;
typedef struct tACMSTREAMHEADER { DWORD cbStruct; DWORD fdwStatus; DWORD_PTR dwUser; LPBYTE pbSrc; DWORD cbSrcLength;
                                  DWORD cbSrcLengthUsed; DWORD_PTR dwSrcUser; LPBYTE pbDst; DWORD cbDstLength;
                                  DWORD cbDstLengthUsed; DWORD_PTR dwDstUser; DWORD dwReservedDriver[sizeof(void*) == 8 ? 15 : 10]; }
        ACMSTREAMHEADER, *LPACMSTREAMHEADER;
typedef BOOL (*ACMDRIVERENUMCB)(HACMDRIVERID, DWORD_PTR, DWORD);
typedef BOOL (*ACMFORMATENUMCBA)(HACMDRIVERID, LPACMFORMATDETAILSA, DWORD_PTR, DWORD);
extern "C++" {
MMRESULT acmDriverEnum(ACMDRIVERENUMCB, DWORD_PTR, DWORD);
MMRESULT acmDriverOpen(HACMDRIVER*, HACMDRIVERID, DWORD);
MMRESULT acmDriverClose(HACMDRIVER, DWORD);
MMRESULT acmMetrics(void*, UINT, void*);
MMRESULT acmFormatEnumA(HACMDRIVER, LPACMFORMATDETAILSA, ACMFORMATENUMCBA, DWORD_PTR, DWORD);
MMRESULT acmStreamOpen(HACMSTREAM*, HACMDRIVER, LPWAVEFORMATEX, LPWAVEFORMATEX, void*, DWORD_PTR, DWORD_PTR, DWORD);
MMRESULT acmStreamPrepareHeader(HACMSTREAM, LPACMSTREAMHEADER, DWORD);
MMRESULT acmStreamConvert(HACMSTREAM, LPACMSTREAMHEADER, DWORD);
MMRESULT acmStreamClose(HACMSTREAM, DWORD);
UINT   GetSystemDirectoryA(char*, UINT);
HANDLE CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
BOOL   ReadFile(HANDLE, LPVOID, DWORD, LPDWORD, void*);
DWORD  SetFilePointer(HANDLE, long, long*, DWORD);
BOOL   CloseHandle(HANDLE);
}
