#include "mvxPlug_Freeverb.h"
#include "mvxMachineList.h"
#include <xmmintrin.h>

mvxPlugFreeverb::mvxPlugFreeverb(int ticks, char* data)
{
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_FREEVERB, 1));
        for (int k = 0; k < 24; k++) line[k] = new float[0x15888]();
        memset(state, 0, sizeof(state)); memset(idx, 0, sizeof(idx));
}

mvxPlugFreeverb::~mvxPlugFreeverb()
{ for (int k = 0; k < 24; k++) delete[] line[k];
}

void mvxPlugFreeverb::Reset()
{ for (int k = 0; k < 24; k++) memset(line[k], 0, 0x56220); memset(state, 0, sizeof(state));
}

void mvxPlugFreeverb::Tick()
{ if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 5);
}

int mvxPlugFreeverb::Render(float* buf, int n, float gain)
{
        static const int pTapLengths[12] = {0x615, 0x651, 0x5d3, 0x58e, 0x4fd, 0x54c, 0x4a4, 0x45c, 0xe1, 0x22d, 0x1b9, 0x155};
        const float wet = ((float)p[1] / 255.0f) * ((float)p[1] / 255.0f);
        const float dampC = (float)p[3] / 255.0f;       // comb damping
        const float fbC   = (float)p[2] / 255.0f;       // comb feedback
        const float fbA   = (float)p[4] / 255.0f;       // allpass feedback
        const float dry   = (float)p[0] / 255.0f;
        const float e = MVX_DENORM;
#if defined(__SSE__) || defined(_M_X64) || defined(_M_IX86)
        _mm_setcsr(_mm_getcsr() | 0x40);                // the original enabled denormals-are-zero here (and never reset it)
#endif
        for (int i = 0; i < n; i++) {
            const float xL = buf[i * 2] / gain, xR = buf[i * 2 + 1] / gain;
            float accL = 0.0f, accR = 0.0f;
            for (int k = 0; k < 8; k++) {                        // comb stage
                int ix = idx[k];
                float a = line[2 * k][ix], b = line[2 * k + 1][ix];
                accL = accL + a; accR = accR + b;
                float ld = 1.0f - dampC;
                float sL = state[2 * k]     * dampC + ld * a;
                float sR = state[2 * k + 1] * dampC + ld * b;
                state[2 * k] = sL; state[2 * k + 1] = sR;
                line[2 * k][ix]     = (fbC * sL + xL) + e;
                line[2 * k + 1][ix] = (fbC * sR + xR) + e;
                idx[k] = (ix + 1) % pTapLengths[k];
            }
            for (int k = 0; k < 4; k++) {                        // allpass stage (reuses idx[0..3]/lengths[0..3], as the original does)
                int ix = idx[k];
                float a = line[16 + 2 * k][ix], b = line[16 + 2 * k + 1][ix];
                float oL = a - accL, oR = b - accR;
                float nL = fbA * a + accL, nR = fbA * b + accR;
                line[16 + 2 * k][ix]     = nL + e;
                line[16 + 2 * k + 1][ix] = nR + e;
                idx[k] = (ix + 1) % pTapLengths[k];
                accL = oL; accR = oR;
            }
            buf[i * 2]     = (xL * dry + accL * wet) * gain + e;
            buf[i * 2 + 1] = (xR * dry + accR * wet) * gain + e;
        }
        return 1;
}

