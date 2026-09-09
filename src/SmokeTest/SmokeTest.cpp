// SmokeTest.cpp — proves the whole toolchain works before you debug anything real.
// If "SmokeTest: toolchain OK" appears in RE_Kenshi_log.txt, then the compiler,
// the libraries, Git LFS, the mod folder layout, the launcher registration and
// RE_Kenshi's plugin loader are ALL working. Any later problem is in our code,
// not in the setup.

#include <Debug.h>

__declspec(dllexport) void startPlugin()
{
    DebugLog("SmokeTest: toolchain OK");
}
