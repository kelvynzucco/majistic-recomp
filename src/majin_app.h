// majin - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/ui/presenter.h>
#include <rex/system/gpu_plugin.h>
#include <rex/ui/keybinds.h>
#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/input/mnk/mnk_input_driver.h>
#include <rex/perf/counter.h>
#include <rex/logging.h>
#include <rex/ui/window.h>
#include <atomic>
#include <stdexcept>
#include <string>
#include <fstream>
#include <vector>
#include "window_layout.h"
#include "vulkan_hooks.h"
#include "scene_resolution.h"
#include "edition_offsets.h"
#include "ui_fonts.h"
#include "in_game_menu.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>
#endif

REXCVAR_DEFINE_BOOL(majin_harvest_demos, false, "Harvest",
    "Automated cutscene demo playback for shader harvesting");

REXCVAR_DEFINE_DOUBLE(majin_harvest_speed, 5.0, "Harvest",
    "Playback speed multiplier during automated cutscene demo harvest");

REXCVAR_DEFINE_INT32(majin_harvest_start, 0, "Harvest",
    "Starting index in cutscene queue (0-based)");

REXCVAR_DEFINE_INT32(majin_harvest_count, 0, "Harvest",
    "Number of cutscenes to run in this session (0 = all)");

namespace majin {
extern rex::ui::WindowedAppContext* g_app_context;
}

class MajinApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;
  ~MajinApp() override {
    majin::g_app_context = nullptr;
#if defined(_WIN32)
    StopTitleTimer();
    timeEndPeriod(1);
#endif
  }

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    majin::g_app_context = &ctx;
#if defined(_WIN32)
    // Process-local policy: omit the working directory and PATH from DLL lookup.
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                                  LOAD_LIBRARY_SEARCH_SYSTEM32)) {
      throw std::runtime_error("Unable to establish a safe DLL search policy.");
    }
#endif
    return std::unique_ptr<MajinApp>(new MajinApp(ctx, "majin",
        PPCImageConfig));
  }

 private:
  bool exit_prompt_open_ = false;

#if defined(_WIN32)
  // MessageBoxEx may localize standard buttons using the Windows UI language.
  // This thread-local hook labels our modal dialog before it is activated.
  static LRESULT CALLBACK LabelExitButtons(int code, WPARAM wparam, LPARAM lparam) {
    if (code == HCBT_ACTIVATE) {
      const HWND dialog = reinterpret_cast<HWND>(wparam);
      SetDlgItemTextW(dialog, IDYES, L"Yes");
      SetDlgItemTextW(dialog, IDNO, L"No");
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
  }
#endif

  static void SaveRawImageToBmp(const rex::ui::RawImage& img, const std::string& path) {
    const uint32_t w = img.width;
    const uint32_t h = img.height;
    if (!w || !h || img.data.empty()) return;
    const uint32_t row_stride = (w * 3 + 3) & ~3u;
    const uint32_t data_size = row_stride * h;
    const uint32_t file_size = 54 + data_size;

    std::filesystem::path p(path);
    if (p.has_parent_path()) {
      std::error_code ec;
      std::filesystem::create_directories(p.parent_path(), ec);
    }

    uint8_t header[54] = {
      'B', 'M',
      uint8_t(file_size), uint8_t(file_size >> 8), uint8_t(file_size >> 16), uint8_t(file_size >> 24),
      0, 0, 0, 0,
      54, 0, 0, 0,
      40, 0, 0, 0,
      uint8_t(w), uint8_t(w >> 8), uint8_t(w >> 16), uint8_t(w >> 24),
      uint8_t(h), uint8_t(h >> 8), uint8_t(h >> 16), uint8_t(h >> 24),
      1, 0,
      24, 0,
      0, 0, 0, 0,
      uint8_t(data_size), uint8_t(data_size >> 8), uint8_t(data_size >> 16), uint8_t(data_size >> 24),
      0, 0, 0, 0,
      0, 0, 0, 0,
      0, 0, 0, 0,
      0, 0, 0, 0
    };

    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) return;
    f.write(reinterpret_cast<const char*>(header), 54);
    std::vector<uint8_t> row(row_stride, 0);
    const size_t src_stride = img.stride ? img.stride : size_t(w) * 4;
    for (int y = int(h) - 1; y >= 0; --y) {
      const uint8_t* src_row = img.data.data() + size_t(y) * src_stride;
      for (uint32_t x = 0; x < w; ++x) {
        row[x * 3 + 0] = src_row[x * 4 + 2]; // B
        row[x * 3 + 1] = src_row[x * 4 + 1]; // G
        row[x * 3 + 2] = src_row[x * 4 + 0]; // R
      }
      f.write(reinterpret_cast<const char*>(row.data()), row_stride);
    }
  }

  static std::string ResolveCapturePath(const std::string& filename) {
    if (std::filesystem::is_directory("reports")) {
      return "reports/" + filename;
    }
    if (std::filesystem::is_directory("../../reports")) {
      return "../../reports/" + filename;
    }
    if (std::filesystem::is_directory("../reports")) {
      return "../reports/" + filename;
    }
    if (std::filesystem::exists("../../game-data")) {
      return "../../reports/" + filename;
    }
    return "reports/" + filename;
  }

  void CaptureFrame(const std::string& filename) {
    if (runtime() && runtime()->graphics_system()) {
      auto* p = runtime()->graphics_system()->presenter();
      if (p) {
        rex::ui::RawImage img;
        if (p->CaptureGuestOutput(img)) {
          const std::string save_path = ResolveCapturePath(filename);
          SaveRawImageToBmp(img, save_path);
          REXLOG_INFO("[Majin Capture] Frame captured: {} ({}x{})", save_path, img.width, img.height);
        } else {
          REXLOG_WARN("[Majin Capture] CaptureGuestOutput failed");
        }
      }
    }
  }

  void OnKeyDown(rex::ui::KeyEvent& event) override {
    if (event.virtual_key() == rex::ui::VirtualKey::kF12) {
      const auto backend = rex::cvar::GetFlagByName("gpu_backend");
      CaptureFrame("screenshot_" + backend + ".bmp");
    }
    if (event.virtual_key() == rex::ui::VirtualKey::kF1) {
      event.set_handled(true);
      ToggleInGameMenu();
      return;
    }
    if (event.virtual_key() == rex::ui::VirtualKey::kEscape) {
      event.set_handled(true);
      ToggleInGameMenu();
      return;
    }
    rex::ui::ProcessKeyEvent(event);
  }

  void ApplyGpuPluginDefaults() {
    // Must be called AFTER LoadGpuPlugin so CVars registered inside
    // rexgpu-xenos.dll exist in the global CVar registry.
    const auto backend = rex::cvar::GetFlagByName("gpu_backend");
    if (backend == "vulkan") {
      auto rt_path = rex::cvar::GetFlagByName("render_target_path_vulkan");
      if (rt_path.empty()) {
        rex::cvar::SetFlagByName("render_target_path_vulkan", "fbo");
      }
      // Disable VK_KHR_dynamic_rendering by default so both FBO (host render
      // targets + transfer render passes) and FSI (fragment shader interlock
      // subpass dependencies) use Xenia's native VkRenderPass pipeline path.
      rex::cvar::SetFlagByName("vulkan_dynamic_rendering", "false");
      if (rex::cvar::GetFlagSource("async_shader_compilation") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("async_shader_compilation", "true");
      }
      if (rex::cvar::GetFlagSource("vulkan_async_skip_incomplete_frames") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("vulkan_async_skip_incomplete_frames", "false");
      }
      if (rex::cvar::GetFlagSource("gamma_render_target_as_unorm16") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("gamma_render_target_as_unorm16", "false");
      }
      if (rex::cvar::GetFlagSource("anisotropic_override") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("anisotropic_override", "-1");
      }
      if (rex::cvar::GetFlagSource("readback_memexport") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("readback_memexport", "false");
      }
      if (rex::cvar::GetFlagSource("majin_shadow_scale") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("majin_shadow_scale", "1");
      }
    } else if (backend == "d3d12" || backend.empty()) {
      auto rt_path = rex::cvar::GetFlagByName("render_target_path_d3d12");
      if (rt_path.empty()) {
        rex::cvar::SetFlagByName("render_target_path_d3d12", "rtv");
      }
      rex::cvar::SetFlagByName("d3d12_allow_variable_refresh_rate_and_tearing", "true");
      if (rex::cvar::GetFlagSource("gamma_render_target_as_unorm16") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("gamma_render_target_as_unorm16", "false");
      }
      if (rex::cvar::GetFlagSource("anisotropic_override") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("anisotropic_override", "-1");
      }
      if (rex::cvar::GetFlagSource("readback_memexport") == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName("readback_memexport", "false");
      }
    }
    if (REXCVAR_GET(majin_harvest_demos)) {
      rex::cvar::SetFlagByName("vsync", "false");
      rex::cvar::SetFlagByName("async_shader_compilation", "false");
      REXLOG_INFO("[HARVEST] majin_harvest_demos active: vsync forced to false, async_shader_compilation=false");
    }
    const bool vsync = rex::cvar::Query<bool>("vsync");
    if (vsync) {
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_immediate", "false");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_mailbox", "false");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_fifo_relaxed", "false");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_fifo_latest_ready", "true");
    } else {
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_immediate", "true");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_mailbox", "true");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_fifo_relaxed", "true");
      rex::cvar::SetFlagByName("vulkan_allow_present_mode_fifo_latest_ready", "false");
    }
    rex::cvar::SetFlagByName("vulkan_async_skip_incomplete_frames", "false");
    rex::cvar::SetFlagByName("async_shader_compilation", "false");
    if (rex::cvar::GetFlagByName("present_effect").empty()) {
      rex::cvar::SetFlagByName("present_effect", "fsr");
    }

    // Texture cache memory tuning (ported from ArthurMS15/MajinRecomp):
    // Prevents continuous cache eviction and re-untiling hitching on room transitions.
    if (rex::cvar::GetFlagSource("texture_cache_memory_limit_soft") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("texture_cache_memory_limit_soft", "4096");
    }
    if (rex::cvar::GetFlagSource("texture_cache_memory_limit_hard") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("texture_cache_memory_limit_hard", "8192");
    }
    if (rex::cvar::GetFlagSource("texture_cache_memory_limit_soft_lifetime") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("texture_cache_memory_limit_soft_lifetime", "3600");
    }
    if (rex::cvar::GetFlagSource("texture_cache_memory_limit_render_to_texture") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("texture_cache_memory_limit_render_to_texture", "256");
    }
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
#if defined(_WIN32)
    timeBeginPeriod(1);
#endif
    if (!config.graphics && config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
    if (!config.graphics && !config.gpu_plugin.empty()) {
      const auto backend = rex::cvar::GetFlagByName("gpu_backend");
      config.graphics = rex::system::LoadGpuPlugin(
          config.gpu_plugin, backend.empty() ? "any" : backend);
      // Apply GPU plugin CVars now that rexgpu-xenos.dll is loaded and its
      // CVars are registered, before SetupPresentation and ConstructRuntime.
      ApplyGpuPluginDefaults();
    }
    majin::InitSceneResolution();
    REXLOG_INFO("[Majin] Active target edition: {}", MAJIN_EDITION_NAME);
  }

  void OnPostSetup() override {
    if (runtime()) {
      majin::InstallVulkanHooks(runtime()->graphics_system());
      if (auto* input_sys =
              static_cast<rex::input::InputSystem*>(runtime()->input_system())) {
        input_sys->SetActiveCallback([this]() {
          if (window() && !window()->HasFocus() && !rex::input::PadsWithoutFocus()) {
            return false;
          }
          if (ingame_menu_open_.load(std::memory_order_acquire)) {
            return false;
          }
          auto* drawer = imgui_drawer();
          if (!drawer || !drawer->HasDialogs()) {
            return true;
          }
          return !drawer->GetIO().WantCaptureMouse;
        });
      }
    }
  }

  void OnPostInitLogging() override {
    // Apply host/UI flags registered in rexruntime.dll; GPU plugin flags are
    // applied in OnPreSetup() immediately after LoadGpuPlugin().
    ApplyGpuPluginDefaults();

    // The SDK already timestamps guest GPU swap packets and supports buffered CSV.
    // Connect its writer before the GPU thread starts; no telemetry or UI overlay.
    if (!rex::cvar::Query<bool>("majin_record_performance")) {
      rex::cvar::SetFlagByName("perf_log_csv", "");
      return;
    }
    const auto path = rex::cvar::GetFlagByName("perf_log_csv");
    if (!path.empty()) {
      rex::perf::SetCsvLogPath(path);
      REXLOG_INFO("[Majin performance] Local per-frame CSV enabled; source=guest_gpu_swap_interval; not GPU execution or monitor display timing.");
    }
  }

#if defined(_WIN32)
  HWND title_window_ = nullptr;
  UINT_PTR title_timer_ = 0;
  static constexpr wchar_t kTitleOwner[] = L"MajinFK.CaptionOwner";

  void StopTitleTimer() {
    if (title_window_ && IsWindow(title_window_) && GetPropW(title_window_, kTitleOwner) == this) {
      if (title_timer_) KillTimer(title_window_, title_timer_);
      if (GetPropW(title_window_, kTitleOwner) == this)
        RemovePropW(title_window_, kTitleOwner);
    }
    title_timer_ = 0;
    title_window_ = nullptr;
  }

  static void CALLBACK TitleTimer(HWND hwnd, UINT, UINT_PTR timer, DWORD) {
    auto* self = static_cast<MajinApp*>(GetPropW(hwnd, kTitleOwner));
    if (self && self->title_timer_ == timer) self->RefreshTitle();
  }

  void RefreshTitle() {
    if (!window()) return;
    if (rex::cvar::Query<bool>("majin_auto_capture")) {
      static int capture_ticks = 0;
      capture_ticks++;
      // Developer benchmark capture at 7s (tick 14), 11s (tick 22), 15s (tick 30)
      if (capture_ticks == 14 || capture_ticks == 22 || capture_ticks == 30) {
        const auto backend = rex::cvar::GetFlagByName("gpu_backend");
        CaptureFrame("capture_" + backend + "_" + std::to_string(capture_ticks / 2) + "s.bmp");
      }
    }
    if (window()->IsFullscreen()) {
      window()->SetTitle("Majistic Recomp");
      return;
    }
    const int64_t fps = rex::perf::GetSnapshotCounter(rex::perf::CounterId::kFps);
    const int64_t sample = rex::perf::GetSnapshotCounter(rex::perf::CounterId::kFrameTimeUs);
    const auto text = sample > 0 ? std::to_string(IsIconic(title_window_) ? 0 : fps) : "...";
    window()->SetTitle("Majistic Recomp | " + text + " FPS");
  }

  void FitDecoratedWindow(HWND hwnd) {
    const LONG_PTR before = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR decorated = (before & ~LONG_PTR(WS_POPUP)) | WS_OVERLAPPEDWINDOW;
    if (before != decorated) {
      SetWindowLongPtrW(hwnd, GWL_STYLE, decorated);
      SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
          SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    MONITORINFO monitor{sizeof(monitor)};
    RECT outer{}, client{};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !GetWindowRect(hwnd, &outer) || !GetClientRect(hwnd, &client)) return;
    const int frame_w = (outer.right - outer.left) - (client.right - client.left);
    const int frame_h = (outer.bottom - outer.top) - (client.bottom - client.top);
    const auto fit = majin::FitWindowClient(client.right, client.bottom,
        monitor.rcWork.right - monitor.rcWork.left,
        monitor.rcWork.bottom - monitor.rcWork.top, frame_w, frame_h);
    const int width = fit.width + frame_w, height = fit.height + frame_h;
    const int x = monitor.rcWork.left + ((monitor.rcWork.right - monitor.rcWork.left) - width) / 2;
    const int y = monitor.rcWork.top + ((monitor.rcWork.bottom - monitor.rcWork.top) - height) / 2;
    SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    REXLOG_INFO("[Majin window] mode=windowed client={}x{} decorated=true; native minimize/maximize/close enabled", fit.width, fit.height);
  }
#endif

  bool SetupPresentation() override {
    if (!rex::ReXApp::SetupPresentation()) return false;
    window()->SetTitle("Majistic Recomp");
    REXLOG_INFO("[Majin window] requested fullscreen={} title_fps={}",
        rex::cvar::GetFlagByName("fullscreen"), rex::cvar::GetFlagByName("majin_window_fps"));
#if defined(_WIN32)
    title_window_ = static_cast<HWND>(window()->GetNativeWindowHandle());
    if (title_window_) {
      const auto prebuild_flag = rex::cvar::GetFlagByName("shader_prebuild_only");
      if (prebuild_flag == "true" || prebuild_flag == "1") {
        ShowWindow(title_window_, SW_HIDE);
        return true;
      }
      if (!window()->IsFullscreen()) FitDecoratedWindow(title_window_);
      if (SetPropW(title_window_, kTitleOwner, this)) {
        // With an HWND, use our explicit ID for callback matching and KillTimer.
        // A zero request ID does not provide a reliable matching return value.
        constexpr UINT_PTR kCaptionTimerId = 0x4D464B;
        if (SetTimer(title_window_, kCaptionTimerId, 500, TitleTimer))
          title_timer_ = kCaptionTimerId;
        if (!title_timer_) RemovePropW(title_window_, kTitleOwner);
      }
      RefreshTitle();
    }
#endif
    return true;
  }

  bool OnWindowCloseRequested() override {
#if defined(_WIN32)
    StopTitleTimer();
#endif
    return true;
  }

  rex::ui::ImGuiDrawer* imgui_drawer_ = nullptr;
  std::unique_ptr<majin::InGameMenuDialog> ingame_menu_;
  std::atomic<bool> ingame_menu_open_{false};
  bool input_blocker_held_ = false;

  void ToggleInGameMenu() {
    if (ingame_menu_) {
      CloseInGameMenu();
    } else {
      OpenInGameMenu();
    }
  }

  void OpenInGameMenu() {
    if (!imgui_drawer_ || ingame_menu_) return;
    ingame_menu_open_.store(true, std::memory_order_release);
    rex::input::mnk::SetMouseLookActive(false);
    if (runtime() && runtime()->input_system() && !input_blocker_held_) {
      auto* input_sys =
          static_cast<rex::input::InputSystem*>(runtime()->input_system());
      // Run one poll before adding the UI input blocker so MnkInputDriver sees
      // is_active() == false and queues relative mouse/cursor release.
      input_sys->GetStateForUI(0, nullptr);
      input_sys->AddUIInputBlocker();
      input_blocker_held_ = true;
    }
    ingame_menu_ = std::make_unique<majin::InGameMenuDialog>(
        imgui_drawer_,
        [this] { CloseInGameMenu(); },
        [this] {
          CloseInGameMenu();
#if defined(_WIN32)
          StopTitleTimer();
#endif
          if (window()) window()->RequestClose();
        },
        [this] {
          if (runtime() && runtime()->graphics_system()) {
            runtime()->graphics_system()->ClearCaches();
          }
        },
        immediate_drawer());
  }

  void CloseInGameMenu() {
    if (!ingame_menu_) return;
    ingame_menu_.reset();
    ingame_menu_open_.store(false, std::memory_order_release);
    rex::input::mnk::SetMouseLookActive(true);
    if (input_blocker_held_ && runtime() && runtime()->input_system()) {
      auto* input_sys =
          static_cast<rex::input::InputSystem*>(runtime()->input_system());
      input_sys->RemoveUIInputBlocker();
      input_blocker_held_ = false;
    }
  }

  void OnShutdown() override {
    CloseInGameMenu();
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    imgui_drawer_ = drawer;
    rex::ui::RegisterBind("bind_in_game_menu", "F1", "Toggle Majistic In-Game Settings", [this] {
      ToggleInGameMenu();
    });
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    majin::RegisterLauncherFonts(atlas);
  }

  void OnConfigureStyle(ImGuiStyle& style, rex::ui::Style& ui_style) override {
    (void)ui_style;
    style.WindowRounding = 12.0f;
    style.ChildRounding = 10.0f;
    style.FrameRounding = 7.0f;
    style.PopupRounding = 10.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 8.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.ScrollbarSize = 10.0f;
    style.GrabMinSize = 14.0f;
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 5.0f);
    style.WindowPadding = ImVec2(14.0f, 14.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);

    // Launcher palette (tailwind.config.js):
    // darkBg #0f1117 | darkCard #181b24 | darkControl #232734 | darkBorder #32384a
    // accent #38bdf8 | majin #6da712 / #7cb818 / #b5de63
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.945f, 0.961f, 0.976f, 1.00f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.580f, 0.639f, 0.722f, 1.00f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.059f, 0.067f, 0.090f, 0.97f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.094f, 0.106f, 0.141f, 0.92f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.094f, 0.106f, 0.141f, 0.99f);
    colors[ImGuiCol_Border] = ImVec4(0.196f, 0.220f, 0.290f, 0.85f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.137f, 0.153f, 0.204f, 1.00f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.180f, 0.204f, 0.270f, 1.00f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.220f, 0.251f, 0.330f, 1.00f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.094f, 0.106f, 0.141f, 0.85f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.094f, 0.106f, 0.141f, 0.65f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.196f, 0.220f, 0.290f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.278f, 0.333f, 0.412f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.220f, 0.741f, 0.973f, 0.85f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.220f, 0.741f, 0.973f, 1.00f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.220f, 0.741f, 0.973f, 0.95f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.490f, 0.827f, 0.988f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.137f, 0.153f, 0.204f, 1.00f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.196f, 0.220f, 0.290f, 1.00f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.220f, 0.741f, 0.973f, 0.35f);
    colors[ImGuiCol_Header] = ImVec4(0.427f, 0.655f, 0.071f, 0.24f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.220f, 0.741f, 0.973f, 0.22f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.220f, 0.741f, 0.973f, 0.35f);
    colors[ImGuiCol_Separator] = ImVec4(0.196f, 0.220f, 0.290f, 0.75f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.220f, 0.741f, 0.973f, 0.65f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.220f, 0.741f, 0.973f, 1.00f);
    colors[ImGuiCol_Tab] = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.137f, 0.153f, 0.204f, 1.00f);
    colors[ImGuiCol_TabActive] = ImVec4(0.427f, 0.655f, 0.071f, 0.24f);
    colors[ImGuiCol_TabUnfocused] = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);
    colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.137f, 0.153f, 0.204f, 1.00f);
    colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.04f, 0.05f, 0.07f, 0.68f);
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}
  // void OnPostSetup() override {}
  // void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {}
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  // void OnShutdown() override {}
  // void OnConfigurePaths(rex::PathConfig& paths) override {}
};
