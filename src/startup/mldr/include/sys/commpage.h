/* Host compilers without Clang's feature query still consume the SDK header. */
#if defined(__has_feature)
#include "../../../../../Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/usr/include/sys/commpage.h"
#else
/* Limit the fallback to this inherited header; do not mask a real builtin. */
#define __has_feature(feature) 0
#include "../../../../../Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/usr/include/sys/commpage.h"
#undef __has_feature
#endif
