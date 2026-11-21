#pragma once

#include <string_view>

namespace skip_intro {

// The part after the last '/' or '\'.
std::string_view base_name(std::string_view path) noexcept;

// True if the base name of `path` is one of the built-in startup splash videos
// (legal_splash.vib, middleware_splash.vib), matched case-insensitively.
// Intentionally excludes sow_logo4k_*.vib (animated title-screen background).
bool is_startup_splash(std::string_view path) noexcept;

} // namespace skip_intro
