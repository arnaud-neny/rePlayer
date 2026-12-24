// mvxMachine.h - abstract machine interface (the original's vtable: slot 0 = Tick, slot 1 = Render)
#pragma once
#include "mvxTypes.h"
class mvxMachine {
public:
    virtual ~mvxMachine() {}
    virtual void Tick(void) = 0;
    virtual int  Render(float* buffer, int numsamples, float gain) = 0;   // nonzero == output produced
};
