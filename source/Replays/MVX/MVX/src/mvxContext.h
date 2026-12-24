// mvxContext.h - the services a machine needs from its song instance (random generator, lookup tables, ACM driver cache).
// Everything that used to be a process-wide static lives here, one context per mvxInstance.
#pragma once
#include "mvxTypes.h"
#include "mvxLibC.h"
#include "mvxCommon_OscTab.h"
#include "mvxEnvelope.h"

struct mvxContext {
    mvxRand     rnd;
    mvxOscTab   osc;
    mvxRandTab  randtab;
    mvxEnvelope env;
    void*       acmDriverId;           // ACM driver found for GSM 6.10 (the original's global hFoundDID)

    mvxContext() : acmDriverId(nullptr) {}
    // Same order as the original's LoadMusic: oscillator tables (they consume random numbers), envelopes, random table.
    // The generator is re-seeded so every load behaves like the original's first load.
    void InitTables() { rnd.Seed(1); osc.Init(rnd); env.Init(); randtab.Init(rnd); acmDriverId = nullptr; }
    void FreeTables() { osc.DeInit(); env.DeInit(); randtab.DeInit(); }
    mvxContext(const mvxContext&) = delete;
    mvxContext& operator=(const mvxContext&) = delete;
};
