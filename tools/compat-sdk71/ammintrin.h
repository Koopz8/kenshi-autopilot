/* ammintrin.h - empty stand-in, used only when the real one is missing.
 *
 * The Windows SDK 7.1 compilers plus the VC++ 2010 SP1 compiler update
 * (KB2519277) leave VC\include\intrin.h including <ammintrin.h> without
 * installing it. This directory sits LAST on the include path (see
 * KA_COMPAT_INCLUDE in the .vcxproj files), so a full VS2010 install still
 * uses its own copy. Nothing here uses the AMD SSE4a/XOP intrinsics it would
 * declare.
 */
#pragma once
