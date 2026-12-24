// mvxSongFormat.h - EXTENSION (not part of the original library): safe, format-tolerant song loading.
//
// .mvm files exist in several container variants. They differ ONLY in block headers; the machine columns are identical:
//     master : [u16 ticks][vol x ticks][tpb x ticks]([bpm x ticks])      2 or 3 sequences
//     machine: [u16 clipStart][u16 clipEnd][u16 ticks][u8 tracks][columns]   (7-byte header)   or   [u16 ticks][columns]  (legacy)
// and some writers stripped TRAILING ZERO BYTES from the file (the original code relied on the memory after the song being zero).
//
// mvxSongFormat_Normalize() checks the song against its real size, picks the variant that explains the file best and returns a
// canonical copy (3 master sequences, 7-byte machine headers, trailing zeros restored) that the loader can walk without any further
// bounds checks. It returns false - and the song must not be loaded - when the data does not fit any variant, contains invalid
// values (ids, indices, track counts, zero BPM/TPB, sample slots...) or would need an implausible amount of implicit zero data.
#pragma once
#include "mvxTypes.h"
#include <vector>

bool mvxSongFormat_Normalize(const uint8_t* data, size_t size, std::vector<char>& out, size_t* consumed = nullptr);
// *consumed = number of input bytes the song occupies; anything after it (unrelated payload some editors append) is ignored.
