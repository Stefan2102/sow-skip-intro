#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace skip_intro {

// Splits a comma or semicolon separated list, trimming spaces and dropping
// empty entries: "a.vib, b*.vib;" -> {"a.vib", "b*.vib"}.
std::vector<std::string> parse_list(std::string_view text);

// Case-insensitive match where '*' matches any run of characters and '?'
// matches exactly one.
bool wildcard_match(std::string_view pattern, std::string_view text) noexcept;

// The part after the last '/' or '\'.
std::string_view base_name(std::string_view path) noexcept;

// Decides which videos to skip by their file name.
class VideoFilter {
public:
    explicit VideoFilter(std::vector<std::string> patterns);

    // True if the base name of `path` matches any pattern.
    bool matches(std::string_view path) const noexcept;

    const std::vector<std::string>& patterns() const noexcept { return patterns_; }

private:
    std::vector<std::string> patterns_;
};

} // namespace skip_intro
