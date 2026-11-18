// sow-modloader plugin that skips the game's startup videos.
//
// The game plays videos with Bink 2 (bink2w64.dll) and resolves the Bink
// functions at runtime, so the plugin hooks the open functions inside
// bink2w64.dll itself. When a video whose file name is on the skip list is
// opened, the plugin either fails the open (the game treats it as having
// no video) or lets it open and jumps to its last frame.

#include <sml/plugin_api.h>

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

#include "video_filter.h"

namespace {

// Only the splash screens before the title screen. sow_logo4k_<lang>.vib is
// not an intro: it is the animated background of the "press to continue"
// title screen, which shows only text without it.
constexpr const char* kDefaultSkip = "legal_splash.vib, middleware_splash.vib";
constexpr unsigned kBinkFileHandle = 0x00800000; // BINKFILEHANDLE: name is a HANDLE

enum class Method { FailOpen, JumpToEnd };

// Start of the Bink 2 handle structure; only Frames is used.
struct BinkHeader {
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t frames;
    std::uint32_t frame_num;
};

using BinkOpenFn = void*(__stdcall*)(const char* name, unsigned flags);
using BinkOpenWithOptionsFn = void*(__stdcall*)(const char* name, const void* options,
                                                 unsigned flags);
using BinkGotoFn = void(__stdcall*)(void* bink, unsigned frame, int flags);

const SmlHost* g_host = nullptr;
skip_intro::VideoFilter* g_filter = nullptr;
Method g_method = Method::FailOpen;

BinkOpenFn g_bink_open = nullptr;
BinkOpenWithOptionsFn g_bink_open_with_options = nullptr;
BinkGotoFn g_bink_goto = nullptr;

// Set while a detour runs, so an open function calling the other one
// internally is judged only once.
thread_local bool t_inside_open = false;

// Marks the current thread as inside a detour for the guard's lifetime.
class OpenGuard {
public:
    OpenGuard() noexcept : active_(!t_inside_open) { t_inside_open = true; }
    ~OpenGuard() {
        if (active_) {
            t_inside_open = false;
        }
    }
    OpenGuard(const OpenGuard&) = delete;
    OpenGuard& operator=(const OpenGuard&) = delete;

    // False when an outer detour on this thread already judged this open.
    bool active() const noexcept { return active_; }

private:
    bool active_;
};

std::string narrow(const wchar_t* text) {
    // The length returned for a null-terminated input includes the terminator.
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(len), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), len, nullptr, nullptr) == 0) {
        return {};
    }
    out.resize(static_cast<std::size_t>(len - 1));
    return out;
}

// The video's path: either the name itself or the file behind a handle.
std::string video_path(const char* name, unsigned flags) {
    if (name == nullptr) {
        return {};
    }
    if ((flags & kBinkFileHandle) == 0) {
        return name;
    }
    HANDLE file = reinterpret_cast<HANDLE>(const_cast<char*>(name));
    wchar_t buffer[MAX_PATH * 2];
    const DWORD len = GetFinalPathNameByHandleW(file, buffer, static_cast<DWORD>(std::size(buffer)),
                                                FILE_NAME_NORMALIZED);
    if (len == 0 || len >= std::size(buffer)) {
        return {};
    }
    return narrow(buffer);
}

// Decides whether to skip a video. Never throws: the detours are called by
// Bink on the game's behalf, so on any internal error the video just plays.
bool should_skip(const char* name, unsigned flags) noexcept {
    try {
        const std::string path = video_path(name, flags);
        if (path.empty()) {
            return false;
        }
        const bool skip = g_filter->matches(path);
        const std::string file(skip_intro::base_name(path));
        g_host->log(g_host, skip ? SML_LOG_INFO : SML_LOG_DEBUG, "%s %s",
                    skip ? "Skipped" : "Playing", file.c_str());
        return skip;
    } catch (...) {
        return false;
    }
}

// The handle's first fields are read as BinkHeader. That layout is not part
// of a documented API, so the values are checked for plausibility before
// they are used; implausible values leave the video playing normally.
bool plausible(const BinkHeader& header) noexcept {
    constexpr std::uint32_t kMaxDimension = 16384;
    constexpr std::uint32_t kMaxFrames = 10'000'000;
    return header.width != 0 && header.width <= kMaxDimension && header.height != 0 &&
           header.height <= kMaxDimension && header.frames != 0 && header.frames <= kMaxFrames &&
           header.frame_num <= header.frames;
}

void* finish_skipped_open(void* bink) noexcept {
    if (bink == nullptr || g_bink_goto == nullptr) {
        return bink;
    }
    const auto* header = static_cast<const BinkHeader*>(bink);
    if (!plausible(*header)) {
        g_host->log(g_host, SML_LOG_WARN,
                    "Unexpected Bink handle layout (%u x %u, %u frames); playing the video",
                    header->width, header->height, header->frames);
        return bink;
    }
    g_bink_goto(bink, header->frames, 0);
    return bink;
}

void* __stdcall bink_open_detour(const char* name, unsigned flags) {
    const OpenGuard guard;
    if (!guard.active() || !should_skip(name, flags)) {
        return g_bink_open(name, flags);
    }
    if (g_method == Method::FailOpen) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return nullptr;
    }
    return finish_skipped_open(g_bink_open(name, flags));
}

void* __stdcall bink_open_with_options_detour(const char* name, const void* options,
                                              unsigned flags) {
    const OpenGuard guard;
    if (!guard.active() || !should_skip(name, flags)) {
        return g_bink_open_with_options(name, options, flags);
    }
    if (g_method == Method::FailOpen) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return nullptr;
    }
    return finish_skipped_open(g_bink_open_with_options(name, options, flags));
}

// Reads a setting, writing the default the first time so it can be edited.
std::string setting(const char* key, const char* fallback) {
    char buffer[1024];
    size_t length = 0;
    const SmlStatus status =
        g_host->config_get(g_host, "Settings", key, buffer, sizeof(buffer), &length);
    if (status == SML_OK) {
        return std::string(buffer, length);
    }
    if (status == SML_NOT_FOUND) {
        g_host->config_set(g_host, "Settings", key, fallback);
    } else {
        g_host->log(g_host, SML_LOG_WARN, "Setting %s could not be read; using '%s'", key,
                    fallback);
    }
    return fallback;
}

bool equals_ignore_case(const std::string& a, const char* b) {
    return _stricmp(a.c_str(), b) == 0;
}

bool hook(HMODULE bink, const char* function, void* detour, void** original) {
    void* target = reinterpret_cast<void*>(GetProcAddress(bink, function));
    if (target == nullptr) {
        g_host->log(g_host, SML_LOG_DEBUG, "%s is not exported by this Bink version", function);
        return false;
    }
    SmlHookId id = 0;
    SmlStatus status = g_host->hook_create(g_host, target, detour, original, &id);
    if (status == SML_OK) {
        status = g_host->hook_enable(g_host, id);
    }
    if (status != SML_OK) {
        g_host->log(g_host, SML_LOG_WARN, "Could not hook %s (status %d)", function,
                    static_cast<int>(status));
        return false;
    }
    return true;
}

} // namespace

SML_EXPORT const SmlPluginInfo* sml_plugin_info(void) {
    static const SmlPluginInfo info = {
        SML_API_VERSION,
        "Skip intro",
        "1.0.0",
        "sow-skip-intro",
        "Skips the startup videos so the main menu appears sooner",
    };
    return &info;
}

SML_EXPORT bool sml_plugin_load(const SmlHost* host) {
    g_host = host;

    // Settings are read first so their defaults are always written.
    const bool enabled = setting("Enabled", "true") != "false";
    const std::string skip_list = setting("Skip", kDefaultSkip);
    const std::string method = setting("Method", "fail_open");

    if (!enabled) {
        host->log(host, SML_LOG_INFO, "Disabled in settings.ini; startup videos play normally");
        return true;
    }
    if (equals_ignore_case(method, "jump_to_end")) {
        g_method = Method::JumpToEnd;
    } else if (!equals_ignore_case(method, "fail_open")) {
        host->log(host, SML_LOG_WARN, "Unknown Method '%s'; using fail_open", method.c_str());
    }

    static skip_intro::VideoFilter filter(skip_intro::parse_list(skip_list));
    g_filter = &filter;
    if (filter.patterns().empty()) {
        host->log(host, SML_LOG_INFO, "Skip list is empty; nothing to do");
        return true;
    }

    // bink2w64.dll is a static import of the game, so it is loaded already.
    HMODULE bink = GetModuleHandleW(L"bink2w64.dll");
    if (bink == nullptr) {
        host->log(host, SML_LOG_WARN, "bink2w64.dll is not loaded; videos are not skipped");
        return true;
    }
    g_bink_goto = reinterpret_cast<BinkGotoFn>(GetProcAddress(bink, "BinkGoto"));
    if (g_method == Method::JumpToEnd && g_bink_goto == nullptr) {
        host->log(host, SML_LOG_WARN, "BinkGoto not found; using fail_open");
        g_method = Method::FailOpen;
    }

    const bool open = hook(bink, "BinkOpen", reinterpret_cast<void*>(&bink_open_detour),
                           reinterpret_cast<void**>(&g_bink_open));
    const bool open_options =
        hook(bink, "BinkOpenWithOptions", reinterpret_cast<void*>(&bink_open_with_options_detour),
             reinterpret_cast<void**>(&g_bink_open_with_options));
    if (!open && !open_options) {
        host->log(host, SML_LOG_WARN, "No Bink open function could be hooked; videos are not "
                                      "skipped");
        return true;
    }

    host->log(host, SML_LOG_INFO, "Skipping %zu video pattern(s) using %s",
              filter.patterns().size(),
              g_method == Method::FailOpen ? "fail_open" : "jump_to_end");
    return true;
}
