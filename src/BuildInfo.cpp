#include "BuildInfo.h"
#include "AlienVersion.h"

namespace alien::build {
const char* version() noexcept { return ALIEN_VERSION_STRING; }
const char* commit() noexcept { return ALIEN_VERSION_COMMIT; }
}
