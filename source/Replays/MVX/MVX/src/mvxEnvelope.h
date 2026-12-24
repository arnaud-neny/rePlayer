#pragma once
#include "mvxTypes.h"
class mvxEnvelope {                    // decay curves in 16-bit fixed point (immutable after Init)
public:
    mvxEnvelope() : sqrtT(nullptr), sqrT(nullptr) {}
    ~mvxEnvelope() { DeInit(); }
    void  Init(void);
    void  DeInit(void);
    float GetEnvPoint(float t, uint16_t blend) const;
    mvxEnvelope(const mvxEnvelope&) = delete;
    mvxEnvelope& operator=(const mvxEnvelope&) = delete;
private:
    uint16_t* sqrtT;
    uint16_t* sqrT;
};
