#include "mvxPlug_GrainDLS.h"
#include "mvxMachineList.h"
#include "mvxWin.h"

// gm.dls locations, relative to the Windows system directory
static const char* paths[2] = { "\\drivers\\gm.dls", "\\drivers\\etc\\gm.dls" };

mvxPlugGrainDLS::mvxPlugGrainDLS(mvxContext* ctx_, int ticks, char** data, int tracks_)
    : ctx(ctx_), tracks(tracks_), pcm(nullptr), sampleCount(0), loopMode(0), dirFlag(0), rootKey(0), fileOffset(0), loopStart(0), loopEnd(0)
{
    memset(params, 0, sizeof(params)); memset(notes, 0, sizeof(notes)); memset(toggle, 0, sizeof(toggle));
    memset(noteFreq, 0, sizeof(noteFreq));
    for (int i = 0; i < 0xff; i++) {
        float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
        noteFreq[i] = (float)(pow(2.0, (double)e) * 16.3516);
    }
    // Stream: 0x0e-byte header [flags][rootKey][u32 fileOffset][u32 loopStart][u32 loopEnd] then the tick rows
    // (17 global bytes + 1 note byte per track). The sample itself is read from the DLS file.
    const uint8_t* p = (const uint8_t*)*data;
    loopMode = p[0] & 3;
    dirFlag  = (p[0] & 4) != 0;
    rootKey  = (int8_t)p[1];
    memcpy(&fileOffset, p + 2, 4);
    memcpy(&loopStart,  p + 6, 4);
    memcpy(&loopEnd,    p + 10, 4);
    ReadDLSSample();
    const int stride = mvxRowStride(MVX_GRAINDLS, tracks);
    td.Load(ticks, p + 0xe, stride);
    for (int i = 0; i < tracks * 2; i++) voices.push_back(new mvxPlugGrainDLS_Track(this));
    *data = (char*)(p + 0xe + (size_t)stride * ticks);
}

mvxPlugGrainDLS::~mvxPlugGrainDLS()
{
    for (auto* v : voices) delete v;
    delete[] pcm;
}

// Read the sample from the system's gm.dls: [u32 byteCount] followed by 16-bit PCM, at 'fileOffset'.
bool mvxPlugGrainDLS::ReadDLSSample()
{
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 2; i++) {
        char path[MAX_PATH + 32];
        GetSystemDirectoryA(path, MAX_PATH);
        strcat(path, paths[i]);
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) break;
    }
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD got = 0;
    SetFilePointer(h, (long)fileOffset, nullptr, FILE_BEGIN);
    uint32_t bytes = 0;
    ReadFile(h, &bytes, 4, &got, nullptr);
    sampleCount = bytes >> 1;
    pcm = new int16_t[(size_t)sampleCount + 16]();
    ReadFile(h, pcm, sampleCount * 2, &got, nullptr);
    CloseHandle(h);
    return true;
}

void mvxPlugGrainDLS::CheckNewNotes()
{
    for (int t = 0; t < tracks; t++) {
        uint8_t note = notes[t];
        mvxPlugGrainDLS_Track* A = voices[2 * t];
        mvxPlugGrainDLS_Track* B = voices[2 * t + 1];
        if (note == 0xff) {
            if (A->inactive == 0) A->Reset(0xff);
            if (B->inactive == 0) B->Reset(note);
        } else if (note != 0) {
            int tg = toggle[t];
            voices[2 * t + tg]->Reset(0xff);
            voices[2 * t + 1 - tg]->Reset(note);
            notes[t] = 0;
            toggle[t] = (uint8_t)(1 - tg);
        }
    }
}

void mvxPlugGrainDLS::Tick()
{
    const uint8_t* r = td.Next();
    if (!r) return;
    for (int k = 0; k < 17; k++) if (r[k] != 0xff) params[k] = r[k];
    for (int t = 0; t < tracks; t++) {
        if (r[0x11 + t] != 0) notes[t] = r[0x11 + t];
        voices[2 * t]->Tick();
        voices[2 * t + 1]->Tick();
    }
    CheckNewNotes();
}

int mvxPlugGrainDLS::Render(float* buf, int n, float gain)
{
    memset(buf, 0, (size_t)n * 8);
    if (pcm == nullptr) return 0;
    for (int i = 0; i < tracks * 2; i++) voices[i]->Render(buf, n, gain);
    return 1;
}
