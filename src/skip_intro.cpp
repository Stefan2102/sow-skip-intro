// sow-modloader plugin that skips the game's startup videos.
//
// The game plays videos with Bink 2 (bink2w64.dll) and resolves the Bink
// functions at runtime, so the plugin hooks the open functions inside
// bink2w64.dll itself. When a video whose file name is on the skip list is
// opened, the plugin either fails the open (the game treats it as having
// no video) or lets it open and jumps to its last frame.

#include <sml/plugin_api.h>

#include <imgui.h>
#include <windows.h>

#include <atomic>
#include <cinttypes>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>

#include "video_filter.h"

static_assert(SML_IMGUI_VERSION == IMGUI_VERSION_NUM,
              "sow-skip-intro must compile the exact Dear ImGui version vendored by sow-modloader");

namespace {

// Only the splash screens before the title screen. sow_logo4k_<lang>.vib is
// not an intro: it is the animated background of the "press to continue"
// title screen, which shows only text without it.
constexpr const char* kDefaultSkip = "legal_splash.vib, middleware_splash.vib";
constexpr unsigned kBinkFileHandle = 0x00800000; // BINKFILEHANDLE: name is a HANDLE

enum class Method : int { FailOpen = 0, JumpToEnd = 1 };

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
std::mutex g_filter_mutex;
skip_intro::VideoFilter g_filter({});
char g_skip_input[1024] = {};

std::atomic<bool> g_enabled{true};
std::atomic<int> g_method{static_cast<int>(Method::FailOpen)};
std::atomic<bool> g_hooks_installed{false};
std::atomic<bool> g_bink_goto_available{false};
std::atomic<std::uint64_t> g_skipped_count{0};
std::atomic<std::uint64_t> g_played_count{0};

bool g_imgui_ready = false;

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
        if (!g_enabled.load(std::memory_order_acquire)) {
            g_played_count.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const std::string path = video_path(name, flags);
        if (path.empty()) {
            g_played_count.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        bool skip = false;
        {
            std::lock_guard lock(g_filter_mutex);
            skip = g_filter.matches(path);
        }
        const std::string file(skip_intro::base_name(path));
        g_host->log(g_host, skip ? SML_LOG_INFO : SML_LOG_DEBUG, "%s %s",
                    skip ? "Skipped" : "Playing", file.c_str());
        if (skip) {
            g_skipped_count.fetch_add(1, std::memory_order_relaxed);
        } else {
            g_played_count.fetch_add(1, std::memory_order_relaxed);
        }
        return skip;
    } catch (...) {
        return false;
    }
}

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
    if (static_cast<Method>(g_method.load(std::memory_order_acquire)) == Method::FailOpen) {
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
    if (static_cast<Method>(g_method.load(std::memory_order_acquire)) == Method::FailOpen) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return nullptr;
    }
    return finish_skipped_open(g_bink_open_with_options(name, options, flags));
}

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

bool parse_enabled(const std::string& value) {
    return !equals_ignore_case(value, "false") && value != "0" &&
           !equals_ignore_case(value, "no") && !equals_ignore_case(value, "off");
}

void set_skip_list(const std::string& text) {
    {
        std::lock_guard lock(g_filter_mutex);
        g_filter = skip_intro::VideoFilter(skip_intro::parse_list(text));
    }
    const std::size_t n = std::min(text.size(), sizeof(g_skip_input) - 1);
    std::memcpy(g_skip_input, text.data(), n);
    g_skip_input[n] = '\0';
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

bool ensure_imgui(const SmlHost* host) noexcept {
    if (g_imgui_ready) {
        return true;
    }
    void* context = nullptr;
    SmlUiAllocFn alloc = nullptr;
    SmlUiFreeFn free_fn = nullptr;
    void* user = nullptr;
    if (host == nullptr ||
        host->ui_imgui_context(host, &context, &alloc, &free_fn, &user) != SML_OK) {
        return false;
    }
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context));
    ImGui::SetAllocatorFunctions(alloc, free_fn, user);
    g_imgui_ready = true;
    return true;
}

void draw_panel(const SmlHost* host, void* /*user*/) {
    if (!ensure_imgui(host)) {
        return;
    }

    ImGui::TextColored(ImVec4(0.86f, 0.69f, 0.28f, 1.00f), "Skip Intro v1.0.0");
    ImGui::TextWrapped(
        "Skips startup legal and middleware splash videos played via Bink 2 so the title screen "
        "appears sooner. Changes apply immediately and save to skip-intro.ini.");

    ImGui::Spacing();
    if (g_hooks_installed.load(std::memory_order_acquire)) {
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.50f, 1.00f),
                           "Status: Active (Bink 2 hooks installed)");
    } else {
        ImGui::TextColored(ImVec4(0.95f, 0.40f, 0.35f, 1.00f),
                           "Status: Inactive (Bink 2 hooks unavailable — check mods/loader.log)");
    }

    ImGui::Separator();
    ImGui::Spacing();

    bool enabled = g_enabled.load(std::memory_order_acquire);
    if (ImGui::Checkbox("Enable video skipping", &enabled)) {
        g_enabled.store(enabled, std::memory_order_release);
        host->config_set(host, "Settings", "Enabled", enabled ? "true" : "false");
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Skip method:");
    int method = g_method.load(std::memory_order_acquire);
    const bool goto_ok = g_bink_goto_available.load(std::memory_order_acquire);
    bool method_changed = false;
    if (ImGui::RadioButton("fail_open (report video missing — fastest)", &method,
                           static_cast<int>(Method::FailOpen))) {
        method_changed = true;
    }
    ImGui::BeginDisabled(!goto_ok);
    if (ImGui::RadioButton("jump_to_end (open video and seek to last frame)", &method,
                           static_cast<int>(Method::JumpToEnd))) {
        method_changed = true;
    }
    ImGui::EndDisabled();
    if (method_changed) {
        g_method.store(method, std::memory_order_release);
        host->config_set(host, "Settings", "Method",
                         method == static_cast<int>(Method::JumpToEnd) ? "jump_to_end"
                                                                       : "fail_open");
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Skip patterns (comma-separated, * and ? wildcards):");
    ImGui::SetNextItemWidth(-1.0f);
    const bool submitted =
        ImGui::InputText("##skip_patterns", g_skip_input, sizeof(g_skip_input),
                         ImGuiInputTextFlags_EnterReturnsTrue);
    if (submitted || ImGui::Button("Apply Skip List")) {
        set_skip_list(g_skip_input);
        host->config_set(host, "Settings", "Skip", g_skip_input);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset to Defaults")) {
        g_enabled.store(true, std::memory_order_release);
        g_method.store(static_cast<int>(Method::FailOpen), std::memory_order_release);
        set_skip_list(kDefaultSkip);
        host->config_set(host, "Settings", "Enabled", "true");
        host->config_set(host, "Settings", "Method", "fail_open");
        host->config_set(host, "Settings", "Skip", kDefaultSkip);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("Videos skipped this session: %" PRIu64,
                g_skipped_count.load(std::memory_order_relaxed));
    ImGui::Text("Videos played this session:  %" PRIu64,
                g_played_count.load(std::memory_order_relaxed));
    ImGui::TextDisabled("Tip: do not add sow_logo4k_*.vib (it is the title screen background).");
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
    const bool enabled = parse_enabled(setting("Enabled", "true"));
    const std::string skip_list = setting("Skip", kDefaultSkip);
    const std::string method = setting("Method", "fail_open");

    g_enabled.store(enabled, std::memory_order_release);
    set_skip_list(skip_list);

    if (equals_ignore_case(method, "jump_to_end")) {
        g_method.store(static_cast<int>(Method::JumpToEnd), std::memory_order_release);
    } else if (!equals_ignore_case(method, "fail_open")) {
        host->log(host, SML_LOG_WARN, "Unknown Method '%s'; using fail_open", method.c_str());
    }

    if (SML_HOST_HAS(host, ui_register_panel)) {
        const SmlStatus ui_status =
            host->ui_register_panel(host, "Skip Intro", SML_IMGUI_VERSION, &draw_panel, nullptr);
        if (ui_status != SML_OK) {
            host->log(host, SML_LOG_WARN, "Could not register Skip Intro overlay tab (status %d)",
                      static_cast<int>(ui_status));
        }
    }

    // bink2w64.dll is a static import of the game, so it is loaded already.
    HMODULE bink = GetModuleHandleW(L"bink2w64.dll");
    if (bink == nullptr) {
        host->log(host, SML_LOG_WARN, "bink2w64.dll is not loaded; videos are not skipped");
        return true;
    }
    g_bink_goto = reinterpret_cast<BinkGotoFn>(GetProcAddress(bink, "BinkGoto"));
    g_bink_goto_available.store(g_bink_goto != nullptr, std::memory_order_release);
    if (static_cast<Method>(g_method.load(std::memory_order_acquire)) == Method::JumpToEnd &&
        g_bink_goto == nullptr) {
        host->log(host, SML_LOG_WARN, "BinkGoto not found; using fail_open");
        g_method.store(static_cast<int>(Method::FailOpen), std::memory_order_release);
    }

    const bool open = hook(bink, "BinkOpen", reinterpret_cast<void*>(&bink_open_detour),
                           reinterpret_cast<void**>(&g_bink_open));
    const bool open_options =
        hook(bink, "BinkOpenWithOptions", reinterpret_cast<void*>(&bink_open_with_options_detour),
             reinterpret_cast<void**>(&g_bink_open_with_options));
    if (!open && !open_options) {
        host->log(host, SML_LOG_WARN,
                  "No Bink open function could be hooked; videos are not skipped");
        return true;
    }
    g_hooks_installed.store(true, std::memory_order_release);

    if (!enabled) {
        host->log(host, SML_LOG_INFO, "Disabled in skip-intro.ini; startup videos play normally");
    } else {
        std::size_t pattern_count = 0;
        {
            std::lock_guard lock(g_filter_mutex);
            pattern_count = g_filter.patterns().size();
        }
        host->log(host, SML_LOG_INFO, "Skipping %zu video pattern(s) using %s", pattern_count,
                  static_cast<Method>(g_method.load(std::memory_order_acquire)) == Method::FailOpen
                      ? "fail_open"
                      : "jump_to_end");
    }
    return true;
}
