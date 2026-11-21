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

void test_parse_list() {
    const auto items = skip_intro::parse_list(" legal_splash.vib, ;sow_logo4k_*.vib ;; x ");
    CHECK(items.size() == 3);
    CHECK(items.size() == 3 && items[0] == "legal_splash.vib");
    CHECK(items.size() == 3 && items[1] == "sow_logo4k_*.vib");
    CHECK(items.size() == 3 && items[2] == "x");
    CHECK(skip_intro::parse_list("").empty());
    CHECK(skip_intro::parse_list(" , ; ").empty());
}

void test_wildcards() {
    using skip_intro::wildcard_match;
    CHECK(wildcard_match("legal_splash.vib", "LEGAL_SPLASH.VIB"));
    CHECK(wildcard_match("sow_logo4k_*.vib", "sow_logo4k_eng.vib"));
    CHECK(wildcard_match("sow_logo4k_*.vib", "sow_logo4k_.vib"));
    CHECK(!wildcard_match("sow_logo4k_*.vib", "sow_logo4k_eng.vib.bak"));
    CHECK(wildcard_match("*", ""));
    CHECK(wildcard_match("*.vib", "intro.vib"));
    CHECK(wildcard_match("a*b*c", "aXXbYYbZZc"));
    CHECK(!wildcard_match("a*b*c", "aXXbYY"));
    CHECK(wildcard_match("intro.v?b", "intro.vib"));
    CHECK(!wildcard_match("intro.v?b", "intro.vb"));
    CHECK(!wildcard_match("", "x"));
}

void test_filter() {
    skip_intro::VideoFilter filter(
        skip_intro::parse_list("legal_splash.vib, middleware_splash.vib, sow_logo4k_*.vib"));
    CHECK(filter.matches("C:\\Game\\game\\interface\\videos\\legal\\legal_splash.vib"));
    CHECK(filter.matches("game/interface/videos/sow_logo4k_de.vib"));
    CHECK(filter.matches("middleware_splash.vib"));
    CHECK(!filter.matches("game/interface/videos/intro.vib"));
    CHECK(!filter.matches("game/interface/videos/legal/"));
    CHECK(!skip_intro::VideoFilter({}).matches("legal_splash.vib"));
    CHECK(skip_intro::base_name("a/b\\c.vib") == "c.vib");
}

} // namespace

int main() {
    test_parse_list();
    test_wildcards();
    test_filter();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
