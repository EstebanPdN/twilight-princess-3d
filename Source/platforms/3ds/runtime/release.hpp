#pragma once
// Name of this release: shown on the bottom screen and written into dumps.
// "v1.1" is written that way everywhere, in capitals or not.
#define DUSKLIGHT_RELEASE "v1.1"
#define DUSKLIGHT_RELEASE_UPPER "v1.1"
#ifdef __cplusplus
namespace dusk::native {
// The name this copy goes by on the bottom screen, in the log, in dumps and in
// the learned GPU state. The definitions are weak:
// a test image can link its own two, so its name changes without another
// build of the game.
const char* releaseName();
const char* releaseNameUpper();
}
// The bottom screen prints its own literal next to a colour code, in capitals or
// as the name is: the two cannot name different releases (Alpha 23's first build
// showed "ALPHA 22" over dumps that said Alpha 23).
namespace dusk::native::release_check {
constexpr bool sameName(const char* name,const char* upper){
    for(;*name&&*upper;++name,++upper){
        const char c=*name>='a'&&*name<='z'?char(*name-'a'+'A'):*name;
        if(c!=*upper&&*name!=*upper)return false;
    }
    return !*name&&!*upper;
}
static_assert(sameName(DUSKLIGHT_RELEASE,DUSKLIGHT_RELEASE_UPPER),"DUSKLIGHT_RELEASE_UPPER must be DUSKLIGHT_RELEASE, in capitals or not");
}
#endif
