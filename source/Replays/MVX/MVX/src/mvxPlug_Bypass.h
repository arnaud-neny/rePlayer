// mvxPlug_Bypass.h - EXTENSION (not part of the original library).
// Stands in for a machine that has no tick data at all (0 ticks): its settings can never have been defined (the original ran such
// machines with uninitialised heap memory - e.g. a Delay with time 0 crashes the original with a division by zero). It is transparent:
// whatever was mixed into its buffer is passed on unchanged.
#pragma once
#include "mvxMachine.h"
class mvxPlugBypass : public mvxMachine {
public:
    void Tick() override {}
    int  Render(float*, int, float) override { return 1; }
};
