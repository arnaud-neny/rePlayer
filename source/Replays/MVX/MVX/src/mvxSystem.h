// mvxSystem.h - song state shared by mvxSystem.cpp and mvxMixer.cpp (not part of the public API)
#pragma once
#include "mvx.h"
#include "mvxMachine.h"

struct MVX_CONNECTION { uint8_t src, dst, vol; };      // 3 bytes, as stored in the song file

extern MVX_CONNECTION* mvxSystem_Connections;
extern mvxMachine**    mvxSystem_Machines;
