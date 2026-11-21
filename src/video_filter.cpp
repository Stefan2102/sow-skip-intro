#include "video_filter.h"

#include <cctype>
#include <utility>

namespace skip_intro {

namespace {

char lower(char c) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

std::string_view trim(std::string_view s) noexcept {
    constexpr std::string_view kSpace = " \t\r\n";
    const auto first = s.find_first_not_of(kSpace);
    if (first == std::string_view::npos) {
        return {};
    }
    return s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

} // namespace

std::vector<std::string> parse_list(std::string_view text) {
    std::vector<std::string> items;
    while (!text.empty()) {
        const auto separator = text.find_first_of(",;");
        const std::string_view item = trim(text.substr(0, separator));
        if (!item.empty()) {
            items.emplace_back(item);
        }
        if (separator == std::string_view::npos) {
            break;
        }
        text.remove_prefix(separator + 1);
    }
    return items;
}

// Iterative matcher with single-star backtracking: linear in practice and
// no recursion depth to worry about.
bool wildcard_match(std::string_view pattern, std::string_view text) noexcept {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::string_view::npos;
    std::size_t star_text = 0;

    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(text[t]))) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            star_text = t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = ++star_text;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

std::string_view base_name(std::string_view path) noexcept {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

VideoFilter::VideoFilter(std::vector<std::string> patterns) : patterns_(std::move(patterns)) {}

bool VideoFilter::matches(std::string_view path) const noexcept {
    const std::string_view name = base_name(path);
    for (const std::string& pattern : patterns_) {
        if (wildcard_match(pattern, name)) {
            return true;
        }
    }
    return false;
}

} // namespace skip_intro
