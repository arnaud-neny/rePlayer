// mvxWin.h - the Win32/ACM declarations the library needs.
//   * On Windows these are the REAL system headers (link with msacm32.lib).
//   * Elsewhere, mvxWin_portable.h supplies equivalent declarations so the code still compiles (see mvxWin_portable.cpp).
#pragma once
#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <mmsystem.h>
#  include <mmreg.h>
#  include <msacm.h>
#  ifdef _MSC_VER
#    pragma comment(lib, "msacm32.lib")
#  endif
#else
#  include "mvxWin_portable.h"
#endif
