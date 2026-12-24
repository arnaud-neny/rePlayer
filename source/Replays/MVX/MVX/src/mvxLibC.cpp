#include "mvxLibC.h"
int mvxRand::mrand()
{
    holdrand = holdrand * 0x343fdu + 0x269ec3u;
    return (int)((holdrand >> 16) & 0x7fff);
}
