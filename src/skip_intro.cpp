// sow-modloader plugin that skips the game's startup splash videos.
//
// The game plays videos with Bink 2 (bink2w64.dll) and resolves the Bink
// functions at runtime, so the plugin hooks the open functions inside
// bink2w64.dll itself. When a startup splash video is opened while enabled,
// the plugin fails the open with ERROR_FILE_NOT_FOUND so the game skips
// straight past it.

#include <sml/plugin_api.h>

#include <imgui.h>
#include <windows.h>

#include <atomic>
#include <iterator>
#include <string>

#include "video_filter.h"

static_assert(SML_IMGUI_VERSION == IMGUI_VERSION_NUM,
              "sow-skip-intro must compile the exact Dear ImGui version vendored by sow-modloader");

namespace {

constexpr unsigned kBinkFileHandle = 0x00800000; // BINKFILEHANDLE: name is a HANDLE

using BinkOpenFn = void*(__stdcall*)(const char* name, unsigned flags);
using BinkOpenWithOptionsFn = void*(__stdcall*)(const char* name, const void* options,
                                                unsigned flags);

const SmlHost* g_host = nullptr;

std::atomic<bool> g_enabled{true};
std::atomic<bool> g_hooks_installed{false};
bool g_imgui_ready = false;

BinkOpenFn g_bink_open = nullptr;
BinkOpenWithOptionsFn g_bink_open_with_options = nullptr;

// Set while a detour runs, so an open function calling the other one
// internally is judged only once.
thread_local bool t_inside_open = false;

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
            return false;
        }
        const std::string path = video_path(name, flags);
        if (path.empty()) {
            return false;
        }
        const bool skip = skip_intro::is_startup_splash(path);
        const std::string file(skip_intro::base_name(path));
        g_host->log(g_host, skip ? SML_LOG_INFO : SML_LOG_DEBUG, "%s %s",
                    skip ? "Skipped" : "Playing", file.c_str());
        return skip;
    } catch (...) {
        return false;
    }
}

void* __stdcall bink_open_detour(const char* name, unsigned flags) {
    const OpenGuard guard;
    if (!guard.active() || !should_skip(name, flags)) {
        return g_bink_open(name, flags);
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return nullptr;
}

void* __stdcall bink_open_with_options_detour(const char* name, const void* options,
                                              unsigned flags) {
    const OpenGuard guard;
    if (!guard.active() || !should_skip(name, flags)) {
        return g_bink_open_with_options(name, options, flags);
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return nullptr;
}

std::string setting(const char* key, const char* fallback) {
    char buffer[256];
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
    if (host == nullptr || !SML_HOST_HAS(host, ui_imgui_context)) {
        return false;
    }
    void* context = nullptr;
    SmlUiAllocFn alloc = nullptr;
    SmlUiFreeFn free_fn = nullptr;
    void* user = nullptr;
    if (host->ui_imgui_context(host, &context, &alloc, &free_fn, &user) != SML_OK) {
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
        "appears sooner. Changes save to skip-intro.ini.");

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
    if (ImGui::Checkbox("Enable startup video skipping", &enabled)) {
        g_enabled.store(enabled, std::memory_order_release);
        host->config_set(host, "Settings", "Enabled", enabled ? "true" : "false");
    }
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
    if (host == nullptr) {
        return false;
    }
    g_host = host;

    const bool enabled = parse_enabled(setting("Enabled", "true"));
    g_enabled.store(enabled, std::memory_order_release);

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
        host->log(host, SML_LOG_INFO, "Active: skipping startup splash videos");
    }
    return true;
}
