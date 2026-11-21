#include "video_filter.h"

#include <array>
#include <cctype>

namespace skip_intro {

namespace {

// Only the splash screens before the title screen. sow_logo4k_<lang>.vib is
// not an intro: it is the animated background of the "press to continue"
// title screen, which shows only text without it.
constexpr std::array<std::string_view, 2> kStartupSplashes = {
    "legal_splash.vib",
    "middleware_splash.vib",
};

bool equals_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string_view base_name(std::string_view path) noexcept {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

bool is_startup_splash(std::string_view path) noexcept {
    const std::string_view name = base_name(path);
    for (const std::string_view target : kStartupSplashes) {
        if (equals_ci(name, target)) {
            return true;
        }
    }
    return false;
}

} // namespace skip_intro
