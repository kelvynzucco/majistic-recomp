// SPDX-License-Identifier: GPL-3.0-only
// Majistic Recomp - In-Game Configuration & Settings Overlay Menu
// Clean Dear ImGui presentation layer for live in-game adjustments (Issue #10)

#pragma once

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>

#include <functional>
#include <memory>
#include <string>

namespace majin {

std::unique_ptr<rex::ui::ImmediateTexture> CreatePromptsAtlasTexture(
    rex::ui::ImmediateDrawer* immediate_drawer);

class InGameMenuDialog : public rex::ui::ImGuiDialog {
 public:
  InGameMenuDialog(rex::ui::ImGuiDrawer* imgui_drawer,
                   std::function<void()> on_resume,
                   std::function<void()> on_quit,
                   std::function<void()> on_clear_caches = nullptr,
                   rex::ui::ImmediateTexture* prompts_atlas_texture = nullptr);
  ~InGameMenuDialog() override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  enum class NavItem : int {
    kGraphics = 0,
    kShadow,
    kAtmosphere,
    kControls,
    kFixes,
    kPreferences,
    kSaveConfig,
    kResume,
    kQuitGame,
    kCount,
  };

  void SelectNavItem(NavItem item);
  void DrawTopNavBar(bool& resume_requested);
  void DrawGraphicsTab();
  void DrawShadowTab();
  void DrawAtmosphereTab();
  void DrawControlsTab();
  void DrawDeviceLayoutCard(bool mnk_enabled);
  void DrawFixesTab();
  void DrawPreferencesTab();
  void DrawSaveActionTab();
  void DrawResumeActionTab(bool& resume_requested);
  void DrawQuitActionTab(bool& quit_requested);

  ImTextureID PromptsAtlasTextureId() const;
  bool SaveSettingsToLauncherConfig();

  std::function<void()> on_resume_;
  std::function<void()> on_quit_;
  std::function<void()> on_clear_caches_;
  rex::ui::ImmediateTexture* prompts_atlas_texture_ = nullptr;

  NavItem active_nav_ = NavItem::kGraphics;
  NavItem last_settings_nav_ = NavItem::kGraphics;
  bool apply_windowed_rect_ = false;
  bool focus_content_pending_ = true;
  bool nav_busy_prev_frame_ = false;
  bool close_dispatched_ = false;
  bool dragging_window_ = false;
  ImVec2 drag_offset_ = ImVec2(0.0f, 0.0f);
  std::string save_status_msg_;
  bool save_status_ok_ = true;
  float save_status_timer_ = 0.0f;
};

class FpsOverlayDialog : public rex::ui::ImGuiDialog {
 public:
  FpsOverlayDialog(rex::ui::ImGuiDrawer* imgui_drawer,
                   std::function<bool()> is_settings_menu_open);
  ~FpsOverlayDialog() override = default;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  std::function<bool()> is_settings_menu_open_;
};

}  // namespace majin
