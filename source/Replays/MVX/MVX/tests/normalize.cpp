// Writes the canonical form of a song (what mvxSystem_LoadMusic actually walks) to a file, so it can also be fed to the ORIGINAL library.
//   normalize in.mvm out.mvm      prints the number of implicit zero bytes that had to be restored
#include "mvxSongFormat.h"
#include <cstdio>
#include <vector>
int main(int argc, char** argv)
{
    if (argc < 3) { fprintf(stderr, "usage: normalize in.mvm out.mvm\n"); return 1; }
    FILE* f = fopen(argv[1], "rb"); if (!f) return 1;
    std::vector<uint8_t> d; uint8_t buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    std::vector<char> out; size_t consumed = 0;
    if (!mvxSongFormat_Normalize(d.data(), d.size(), out, &consumed)) { printf("REJECTED\n"); return 2; }
    out.resize(out.size() - 16);
    out.insert(out.end(), d.begin() + consumed, d.end());      // unrelated trailing payload is ignored by the loader; keep it
    f = fopen(argv[2], "wb"); fwrite(out.data(), 1, out.size(), f); fclose(f);
    printf("ok: %zu bytes in, %zu bytes canonical\n", d.size(), out.size());
    return 0;
}
