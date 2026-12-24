#include "release.hpp"
namespace dusk::native {
// Weak: a console test defines its own (see release.hpp). Never inlined for that reason.
[[gnu::weak]] const char* releaseName(){return DUSKLIGHT_RELEASE;}
[[gnu::weak]] const char* releaseNameUpper(){return DUSKLIGHT_RELEASE_UPPER;}
}
