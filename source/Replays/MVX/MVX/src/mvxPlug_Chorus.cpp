#include "mvxPlug_Chorus.h"
#include "mvxMachineList.h"

mvxPlugChorus::mvxPlugChorus(int ticks, char* data)
{
        EnsureLines(MINV);
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_CHORUS, 1));
}

mvxPlugChorus::~mvxPlugChorus()
{ for (auto& l : ln) delete[] l.buf;
}

void mvxPlugChorus::EnsureLines(int voices)
{
    while ((int)ln.size() < 2 * voices) { Line l; l.buf = new float[0x15888](); l.idx = 0; l.phase = 0.0; ln.push_back(l); }
}

void mvxPlugChorus::Tick()
{ if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 8);
}

int mvxPlugChorus::Render(float* buf, int n, float)
{
        const float fDry  = (float)p[0] / 255.0f;
        const float fWet  = (float)p[1] / 255.0f;
        const float fBase = (float)p[2] / 255.0f;
        const float fFb   = (float)p[4] / 255.0f;
        const float fDep  = (float)p[3] / 255.0f;
        const float fRate = (((float)p[5] / 255.0f) / 44100.0f) * 10.0f;
        const float fSter = ((float)(int)(p[6] - 1) / 255.0f) * 3.14f * 0.5f;
        const int   voices = (int)p[7];
        EnsureLines(voices);
        for (int i = 0; i < n * 2; i++) {
            const int ch = i & 1;
            const float in = buf[i];
            float acc = 0.0f;
            const float inDry = in * fDry;
            for (int v = 0; v < voices; v++) {
                Line& L = ln[ch + 2 * v];
                float base  = (fBase - (float)v / 100.0f) * 14112.0f;
                float depth = base * fDep;
                L.phase = (double)fRate + L.phase;
                double ph = (double)(ch ? fSter : 0.0f) + L.phase;
                float dl = (float)(sin(ph) * (double)depth + 1.0 + (double)base);
                int   fl = mvx_ftol3(floor((double)dl));
                uint32_t d0 = (uint32_t)(L.idx - fl) + 0x15888u;
                float a = L.buf[d0 % 0x15888u];
                float b = L.buf[(uint32_t)(L.idx - fl + 0x15889) % 0x15888u];
                float flf = (float)((double)fl + (fl < 0 ? 4294967296.0 : 0.0));   // unsigned int -> float, as the original
                float wet = ((b - a) * (dl - flf) + a) * fWet + inDry;
                L.buf[L.idx] = wet * fFb + in;
                L.idx = (L.idx + 1) % 0x15888;
                acc = wet + acc;
            }
            buf[i] = acc;
        }
        return 1;
}

