#include "mvxPlug_Glitch.h"
#include "mvxMachineList.h"

mvxPlugGlitch::mvxPlugGlitch(int ticks, char* data)
{
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_GLITCH, 1));
        rec = new Frame[0x20ccc]();
        mode = 0; p[1] = 1; p[2] = 1; p[3] = 0;     // 0x10100 written as one dword in the original
}

mvxPlugGlitch::~mvxPlugGlitch()
{ delete[] rec;
}

void mvxPlugGlitch::Tick()
{
        const uint8_t* r = td.Next();
        if (!r) return;
        if (r[0] != 0xff) pending = r[0];
        for (int j = 1; j < 8; j++) if (r[j] != 0xff) p[j] = r[j];
}

int mvxPlugGlitch::Render(float* buf, int n, float gain)
{
        if (pending != 0xff) {
            mode = (uint8_t)pending; counter = 0; pending = 0xff;
            C = 0.0f; D = 0; A = 0.0f; B = 0.0f;
        }
        switch (mode) {
        case 1: {
            const uint32_t u = p[1];
            for (int i = 0; i < n; i++, buf += 2) {
                uint32_t c = counter % (u * 0xb0);
                counter++;
                if (u * 0x58 <= c) {
                    int g;
                    if ((int)(c - u * 0x58) < 100) g = (int)(u * 0x58 + 100 - c);
                    else {
                        if (99 < u * 0xb0 - c) { buf[0] = 0.0f; buf[1] = 0.0f; continue; }
                        g = (int)(c - u * 0xb0 + 100);
                    }
                    buf[0] = ((float)g / 100.0f) * buf[0];
                    buf[1] = ((float)g / 100.0f) * buf[1];
                }
            }
            break; }
        case 2: {
            const uint32_t u = (uint32_t)p[2] * 0x58;
            for (int i = 0; i < n; i++) {
                uint32_t c = counter;
                if (c < 0xac44) { rec[c].l = buf[0]; rec[c].r = buf[1]; }
                if (p[3] == 0)      { uint32_t k = c % u; buf[0] = rec[k].l; buf[1] = rec[k].r; buf += 2; }
                else if (p[3] == 1) {
                    uint32_t k = u - c % u;
                    if (c % ((uint32_t)p[2] * 0xb0) < u) k = c % u;
                    buf[0] = rec[k].l; buf[1] = rec[k].r; buf += 2;
                }                                                // other values: original does not advance the buffer
                counter++;
            }
            break; }
        case 3: {
            const int step = 1 << (p[4] & 0x1f);
            const uint32_t every = p[5];
            for (int i = 0; i < n; i++) {
                if (counter % every == 0) {
                    int a = mvx_cvtt32((buf[0] / gain) * 65536.0f);
                    int b = mvx_cvtt32((buf[1] / gain) * 65536.0f);
                    holdL = (float)(a - a % step) * 1.5258789e-05f * gain;
                    holdR = (float)(b - b % step) * 1.5258789e-05f * gain;
                }
                buf[0] = holdL; buf[1] = holdR; buf += 2;
                counter++;
            }
            break; }
        case 4: {
            float a = A, b = B, c = C;
            for (int i = 0; i < n; i++) {
                if (counter < 0x15888) { rec[counter].l = buf[0]; rec[counter].r = buf[1]; a = A; c = C; b = B; }
                float cur = a, prev = b;
                const uint32_t m = (uint32_t)p[7] << 3;
                if (counter % m == 0) { B = a; cur = c; A = c; D = 0; prev = a; }
                else prev = B;
                float outL, outR;
                if (88200.0f <= cur) { outL = 0.0f; outR = 0.0f; }
                else {
                    int d = D < 0x40 ? D : 0x40;
                    D = D + 1;
                    float w = (float)d * 0.015625f;
                    outL = w * rec[mvx_cvtt32(cur)].l + (1.0f - w) * rec[mvx_cvtt32(prev)].l;
                    // original quirk: right channel mixes R[A] with L[B]
                    outR = w * rec[mvx_cvtt32(A)].r + (1.0f - w) * rec[mvx_cvtt32(B)].l;
                }
                buf[0] = outL; buf[1] = outR; buf += 2;
                a = A + 1.0f; counter++; b = B + 1.0f;
                A = a; B = b;
                c = (float)p[6] / 254.0f + C;
                C = c;
            }
            break; }
        default: break;
        }
        return 1;
}

