#include "video_filter.h"

#include <cstdio>

namespace {

int g_failures = 0;

void check(bool ok, const char* expr, int line) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "video_filter_test.cpp(%d): check failed: %s\n", line, expr);
    }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void test_base_name() {
    CHECK(skip_intro::base_name("a/b\\c.vib") == "c.vib");
    CHECK(skip_intro::base_name("legal_splash.vib") == "legal_splash.vib");
    CHECK(skip_intro::base_name("game/interface/videos/legal/").empty());
    CHECK(skip_intro::base_name("").empty());
}

void test_startup_splash() {
    using skip_intro::is_startup_splash;
    CHECK(is_startup_splash("C:\\Game\\game\\interface\\videos\\legal\\legal_splash.vib"));
    CHECK(is_startup_splash("game/interface/videos/LEGAL_SPLASH.VIB"));
    CHECK(is_startup_splash("middleware_splash.vib"));
    CHECK(is_startup_splash("Middleware_Splash.VIB"));

    // Must never skip title-screen background or other videos.
    CHECK(!is_startup_splash("game/interface/videos/sow_logo4k_eng.vib"));
    CHECK(!is_startup_splash("game/interface/videos/sow_logo4k_de.vib"));
    CHECK(!is_startup_splash("game/interface/videos/intro.vib"));
    CHECK(!is_startup_splash("legal_splash.vib.bak"));
    CHECK(!is_startup_splash("game/interface/videos/legal/"));
    CHECK(!is_startup_splash(""));
}

} // namespace

int main() {
    test_base_name();
    test_startup_splash();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
