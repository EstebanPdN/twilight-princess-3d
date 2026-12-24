// Citro3D's own C3D_Context for gpu_canary_late_test.cpp: its size and the
// members runtime/c3d_context.hpp names, in the same order.
#include "internal.h"
#include <stddef.h>

#define AT(member) offsetof(C3D_Context, member)
const size_t sdkContextLayout[] = {
    sizeof(C3D_Context), AT(gxQueue), AT(cmdBuf), AT(cmdBufSize), AT(cmdBufUsage), AT(flags), AT(program),
    AT(attrInfo), AT(bufInfo), AT(effect), AT(lightEnv), AT(texConfig), AT(texShadow), AT(tex), AT(texEnv),
    AT(texEnvBuf), AT(texEnvBufClr), AT(fogClr), AT(fogLut), AT(fb), AT(viewport), AT(scissor), AT(fixedAttribDirty),
};
const unsigned sdkContextLayoutCount = sizeof(sdkContextLayout) / sizeof(sdkContextLayout[0]);
