#include <CoreVideo/CVDisplayLink.h>

// Compiled as C11 without Blocks. Function-callback clients must not need the
// separate block-handler type to include the public display-link header.
CVReturn MXDisplayLinkCHeaderContract(CVDisplayLinkRef link,
                                    CVDisplayLinkOutputCallback callback,
                                    void* context)
{
    return CVDisplayLinkSetOutputCallback(link, callback, context);
}
