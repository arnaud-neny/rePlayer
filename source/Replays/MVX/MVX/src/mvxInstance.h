// mvxInstance.h - library-internal part of an mvxInstance
#pragma once
#include "mvx.h"
#include "mvxMachine.h"
#include "mvxContext.h"
#include <vector>

struct MVX_CONNECTION { uint8_t src, dst, vol; };      // 3 bytes, as stored in the song file

struct mvxInstanceInternal {
    mvxContext                ctx;                      // random generator, lookup tables, ACM driver cache
    std::vector<char>         song;                     // normalised, zero-padded copy of the song (the public pointers point in here)
    std::vector<mvxMachine*>  machines;
    MVX_CONNECTION*           connections;
    std::vector<int>          clipStart, clipEnd;
    std::vector<float*>       bufferpool;               // mixer: one 4-second stereo buffer per machine
    std::vector<int>          touched;
    bool                      loaded;

    mvxInstanceInternal() : connections(nullptr), loaded(false) {}
};
