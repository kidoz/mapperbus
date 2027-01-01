#include <fontconfig/fontconfig.h>

namespace {
// NodalKit initializes Fontconfig lazily when measuring text. Release its
// process-wide cache after GUI tests so LeakSanitizer can check every allocation.
struct FontconfigCleanup {
    ~FontconfigCleanup() {
        FcFini();
    }
};

const FontconfigCleanup cleanup;
} // namespace
