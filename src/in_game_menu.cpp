// SPDX-License-Identifier: GPL-3.0-only
// Majistic Recomp - In-Game Configuration & Settings Overlay Menu
// Standardized with the Majistic Launcher design system (Rubik + Solar Icons)

#include "in_game_menu.h"

#include "input_prompts_atlas.h"
#include "ui_fonts.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/input/mnk/mnk_input_driver.h>
#include <rex/perf/counter.h>
#include <rex/ui/image_decode.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

REXCVAR_DEFINE_BOOL(majin_dev_mode, false, "Majin/UI",
                    "Enable Developer Mode options in the in-game settings overlay")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace majin {

namespace {

// Launcher color palette (matching launcher/tailwind.config.js)
constexpr ImVec4 kColDarkBg       = ImVec4(0.059f, 0.067f, 0.090f, 1.00f);  // #0f1117
constexpr ImVec4 kColDarkCard     = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);  // #181b24
constexpr ImVec4 kColDarkControl  = ImVec4(0.137f, 0.153f, 0.204f, 1.00f);  // #232734
constexpr ImVec4 kColDarkBorder   = ImVec4(0.196f, 0.220f, 0.290f, 0.85f);  // #32384a
constexpr ImVec4 kColTextPrimary  = ImVec4(0.945f, 0.961f, 0.976f, 1.00f);  // slate-100
constexpr ImVec4 kColTextMuted    = ImVec4(0.580f, 0.639f, 0.722f, 1.00f);  // slate-400
constexpr ImVec4 kColSkyAccent    = ImVec4(0.220f, 0.741f, 0.973f, 1.00f);  // #38bdf8
constexpr ImVec4 kColSkyBadgeBg   = ImVec4(0.031f, 0.184f, 0.286f, 0.78f);  // sky-950/70
constexpr ImVec4 kColSkyBadgeBdr  = ImVec4(0.027f, 0.349f, 0.522f, 0.80f);  // sky-800/80
constexpr ImVec4 kColMajinGreen   = ImVec4(0.427f, 0.655f, 0.071f, 1.00f);  // #6da712
constexpr ImVec4 kColMajinHover   = ImVec4(0.486f, 0.722f, 0.094f, 1.00f);  // #7cb818
constexpr ImVec4 kColMajinActive  = ImVec4(0.333f, 0.510f, 0.055f, 1.00f);  // #55820e
constexpr ImVec4 kColMajinLight   = ImVec4(0.710f, 0.871f, 0.388f, 1.00f);  // #b5de63
constexpr ImVec4 kColMajinTintBg  = ImVec4(0.427f, 0.655f, 0.071f, 0.20f);  // #6da712/20
constexpr ImVec4 kColMajinTintBdr = ImVec4(0.427f, 0.655f, 0.071f, 0.45f);
constexpr ImVec4 kColAmberBg      = ImVec4(0.271f, 0.102f, 0.012f, 0.80f);  // amber-950/80
constexpr ImVec4 kColAmberBdr     = ImVec4(0.573f, 0.251f, 0.055f, 0.75f);  // amber-800/75
constexpr ImVec4 kColAmberText    = ImVec4(0.988f, 0.827f, 0.302f, 1.00f);  // amber-300
constexpr ImVec4 kColRoseBg       = ImVec4(0.298f, 0.020f, 0.098f, 0.75f);  // rose-950/75
constexpr ImVec4 kColRoseBdr      = ImVec4(0.624f, 0.071f, 0.224f, 0.75f);  // rose-800/75
constexpr ImVec4 kColRoseText     = ImVec4(0.992f, 0.643f, 0.686f, 1.00f);  // rose-300
constexpr ImVec4 kColRoseBtn      = ImVec4(0.624f, 0.071f, 0.224f, 0.90f);  // rose-800
constexpr ImVec4 kColRoseBtnHov   = ImVec4(0.745f, 0.071f, 0.235f, 1.00f);  // rose-700

void PushFontSafe(ImFont* font) {
  if (font) {
    ImGui::PushFont(font);
  }
}

void PopFontSafe(ImFont* font) {
  if (font) {
    ImGui::PopFont();
  }
}

std::filesystem::path FindLauncherConfigPath() {
  const std::vector<std::filesystem::path> candidates = {
      "private/launcher-usa.json",
      "../private/launcher-usa.json",
      "../../private/launcher-usa.json",
  };
  for (const auto& path : candidates) {
    if (std::filesystem::exists(path)) {
      return std::filesystem::absolute(path);
    }
  }
  return {};
}

void ReplaceJsonField(std::string& json, const std::string& key, const std::string& new_val) {
  const std::string pattern = "\"" + key + "\":";
  size_t pos = json.find(pattern);
  if (pos == std::string::npos) {
    // Insert missing keys before the closing brace so older launcher configs upgrade cleanly.
    size_t close_brace = json.rfind('}');
    if (close_brace == std::string::npos) return;
    size_t last_non_ws = json.find_last_not_of(" \t\r\n", close_brace - 1);
    const bool needs_comma = (last_non_ws != std::string::npos && json[last_non_ws] != '{' && json[last_non_ws] != ',');
    const std::string entry = (needs_comma ? ",\n  " : "\n  ") + pattern + " " + new_val + "\n";
    json.insert(last_non_ws != std::string::npos ? last_non_ws + 1 : close_brace, entry);
    return;
  }
  size_t val_start = json.find_first_not_of(" \t", pos + pattern.size());
  if (val_start == std::string::npos) return;
  size_t val_end = json.find_first_of(",\r\n}", val_start);
  if (val_end == std::string::npos) val_end = json.size();
  json.replace(val_start, val_end - val_start, new_val);
}

void DrawPillBadge(const char* label, const ImVec4& bg, const ImVec4& border, const ImVec4& text_col) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.caption);
  const ImVec2 text_sz = ImGui::CalcTextSize(label);
  const ImVec2 pad(8.0f, 2.5f);
  const ImVec2 box_sz(text_sz.x + pad.x * 2.0f, text_sz.y + pad.y * 2.0f);
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  ImGui::Dummy(box_sz);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p_max(pos.x + box_sz.x, pos.y + box_sz.y);
  dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(bg), 6.0f);
  dl->AddRect(pos, p_max, ImGui::GetColorU32(border), 6.0f, 0, 1.0f);
  dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), ImGui::GetColorU32(text_col), label);
  PopFontSafe(fonts.caption);
}

void DrawExperimentalBadge() {
  ImGui::SameLine(0.0f, 8.0f);
  DrawPillBadge("Experimental", kColRoseBg, kColRoseBdr, kColRoseText);
}

void DrawVulkanOnlyBadge() {
  ImGui::SameLine(0.0f, 8.0f);
  DrawPillBadge("Vulkan Only", kColAmberBg, kColAmberBdr, kColAmberText);
}

void DrawHintText(const char* text) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.caption);
  ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
  ImGui::TextWrapped("%s", text);
  ImGui::PopStyleColor();
  PopFontSafe(fonts.caption);
}

void DrawControlLabel(const char* label) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.semibold);
  ImGui::PushStyleColor(ImGuiCol_Text, kColTextPrimary);
  ImGui::TextUnformatted(label);
  ImGui::PopStyleColor();
  PopFontSafe(fonts.semibold);
}

bool DrawDefaultResetButton(const char* id, bool is_default, const char* tooltip = nullptr) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.caption);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 3.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
  if (is_default) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.118f, 0.133f, 0.180f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.150f, 0.170f, 0.225f, 0.70f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.180f, 0.205f, 0.270f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.50f, 0.60f, 0.85f));
  } else {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.149f, 0.173f, 0.235f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.220f, 0.300f, 0.420f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.260f, 0.360f, 0.500f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, kColSkyAccent);
  }
  ImGui::PushID(id);
  const bool clicked = ImGui::Button("Default");
  ImGui::PopID();
  if (tooltip && tooltip[0] != '\0' && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", tooltip);
  }
  ImGui::PopStyleColor(4);
  ImGui::PopStyleVar(2);
  PopFontSafe(fonts.caption);
  return clicked;
}

void DrawTabPageHeader(const char* icon, const char* title, const char* subtitle) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.title);
  ImGui::PushStyleColor(ImGuiCol_Text, kColMajinLight);
  ImGui::TextUnformatted(icon);
  ImGui::PopStyleColor();
  ImGui::SameLine(0.0f, 10.0f);
  ImGui::PushStyleColor(ImGuiCol_Text, kColTextPrimary);
  ImGui::TextUnformatted(title);
  ImGui::PopStyleColor();
  PopFontSafe(fonts.title);

  if (subtitle && subtitle[0] != '\0') {
    DrawHintText(subtitle);
  }
  ImGui::Dummy(ImVec2(0.0f, 6.0f));
}

struct CardFrame {
  ImDrawList* dl = nullptr;
  ImDrawListSplitter splitter;
  ImVec2 min_pos = ImVec2(0.0f, 0.0f);
  float width = 0.0f;
  float pad_x = 16.0f;
  float pad_y = 14.0f;
};

constexpr int kMaxCardDepth = 4;
CardFrame g_card_stack[kMaxCardDepth];
int g_card_depth = 0;

// Flat card container using ImDrawListSplitter instead of BeginChild so gamepad
// D-Pad navigation moves seamlessly across all controls in all cards without
// ever forcing the player to press A to "enter" a card box.
bool BeginCard(const char* id, const char* title, const char* icon = nullptr,
               const char* right_caption = nullptr) {
  constexpr float kPadX = 16.0f;
  constexpr float kPadY = 14.0f;
  const ImVec2 card_min = ImGui::GetCursorScreenPos();
  const float card_w = std::max(64.0f, ImGui::GetContentRegionAvail().x);
  const float inner_w = std::max(32.0f, card_w - kPadX * 2.0f);

  CardFrame& cf = g_card_stack[g_card_depth < kMaxCardDepth ? g_card_depth : kMaxCardDepth - 1];
  ++g_card_depth;
  cf.dl = ImGui::GetWindowDrawList();
  cf.min_pos = card_min;
  cf.width = card_w;
  cf.pad_x = kPadX;
  cf.pad_y = kPadY;
  cf.splitter.Split(cf.dl, 2);
  cf.splitter.SetCurrentChannel(cf.dl, 1);

  ImGui::PushID(id);
  ImGui::SetCursorScreenPos(ImVec2(card_min.x, card_min.y + kPadY));
  ImGui::Indent(kPadX);
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner_w);
  ImGui::BeginGroup();

  if (title && title[0] != '\0') {
    const auto& fonts = GetUiFonts();
    const float header_start_y = ImGui::GetCursorScreenPos().y;
    const float header_right_x = card_min.x + card_w - kPadX;
    PushFontSafe(fonts.semibold);
    const float title_line_h = ImGui::GetTextLineHeight();
    ImGui::PushStyleColor(ImGuiCol_Text, kColSkyAccent);
    if (icon && icon[0] != '\0') {
      ImGui::Text("%s  %s", icon, title);
    } else {
      ImGui::TextUnformatted(title);
    }
    ImGui::PopStyleColor();
    PopFontSafe(fonts.semibold);

    if (right_caption && right_caption[0] != '\0') {
      PushFontSafe(fonts.caption);
      const ImVec2 cap_sz = ImGui::CalcTextSize(right_caption);
      const float cap_x = header_right_x - cap_sz.x;
      if (cap_x > ImGui::GetItemRectMax().x + 8.0f) {
        cf.dl->AddText(ImVec2(cap_x, header_start_y + (title_line_h - cap_sz.y) * 0.5f),
                       ImGui::GetColorU32(kColTextMuted), right_caption);
      }
      PopFontSafe(fonts.caption);
    }

    ImGui::Dummy(ImVec2(inner_w, 4.0f));
    const float sep_y = ImGui::GetCursorScreenPos().y;
    cf.dl->AddLine(ImVec2(card_min.x + kPadX, sep_y),
                   ImVec2(card_min.x + card_w - kPadX, sep_y),
                   ImGui::GetColorU32(ImVec4(0.196f, 0.220f, 0.290f, 0.65f)), 1.0f);
    ImGui::Dummy(ImVec2(inner_w, 6.0f));
  }
  return true;
}

void EndCard() {
  if (g_card_depth <= 0) return;
  --g_card_depth;
  CardFrame& cf = g_card_stack[g_card_depth < kMaxCardDepth ? g_card_depth : kMaxCardDepth - 1];

  ImGui::EndGroup();
  const float content_max_y = ImGui::GetItemRectMax().y;
  ImGui::PopTextWrapPos();
  ImGui::Unindent(cf.pad_x);
  ImGui::PopID();

  const ImVec2 card_max(cf.min_pos.x + cf.width, content_max_y + cf.pad_y);
  cf.splitter.SetCurrentChannel(cf.dl, 0);
  cf.dl->AddRectFilled(cf.min_pos, card_max, ImGui::GetColorU32(kColDarkCard), 10.0f);
  cf.dl->AddRect(cf.min_pos, card_max, ImGui::GetColorU32(kColDarkBorder), 10.0f, 0, 1.0f);
  cf.splitter.Merge(cf.dl);

  ImGui::SetCursorScreenPos(ImVec2(cf.min_pos.x, card_max.y));
  ImGui::Dummy(ImVec2(cf.width, 8.0f));
}

float ControlWidth(float max_width = 400.0f) {
  const float avail = std::max(64.0f, ImGui::GetContentRegionAvail().x - 16.0f);
  return std::min(avail, max_width);
}

enum class TopNavAccent {
  kTab,
  kSave,
  kResume,
  kQuit,
};

bool DrawTopNavPill(const char* id, const char* icon, const char* label,
                    bool active, TopNavAccent accent, bool show_icon) {
  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.semibold);

  const float pad_x = show_icon ? 11.0f : 9.0f;
  const float height = 32.0f;
  const ImVec2 icon_sz = (show_icon && icon && icon[0] != '\0') ? ImGui::CalcTextSize(icon) : ImVec2(0.0f, 0.0f);
  const ImVec2 label_sz = ImGui::CalcTextSize(label);
  const float icon_gap = (icon_sz.x > 0.0f) ? 6.0f : 0.0f;
  const float width = pad_x * 2.0f + icon_sz.x + icon_gap + label_sz.x;

  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height));
  const bool hovered = ImGui::IsItemHovered();

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p_max(pos.x + width, pos.y + height);

  ImVec4 bg_col = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
  ImVec4 bdr_col = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
  ImVec4 txt_col = kColTextMuted;
  bool draw_bg = false;
  bool draw_bdr = false;

  switch (accent) {
    case TopNavAccent::kTab:
      if (active) {
        bg_col = kColMajinTintBg;
        bdr_col = kColMajinTintBdr;
        txt_col = kColMajinLight;
        draw_bg = draw_bdr = true;
      } else if (hovered) {
        bg_col = ImVec4(0.137f, 0.153f, 0.204f, 0.85f);
        txt_col = kColTextPrimary;
        draw_bg = true;
      }
      break;
    case TopNavAccent::kSave:
      if (active) {
        bg_col = kColSkyBadgeBg;
        bdr_col = kColSkyAccent;
        txt_col = kColSkyAccent;
        draw_bg = draw_bdr = true;
      } else if (hovered) {
        bg_col = ImVec4(0.080f, 0.220f, 0.340f, 0.85f);
        bdr_col = kColSkyBadgeBdr;
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      } else {
        bg_col = ImVec4(0.137f, 0.153f, 0.204f, 0.65f);
        bdr_col = ImVec4(0.196f, 0.220f, 0.290f, 0.65f);
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      }
      break;
    case TopNavAccent::kResume:
      if (active) {
        bg_col = kColMajinHover;
        bdr_col = kColMajinLight;
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      } else if (hovered) {
        bg_col = kColMajinHover;
        bdr_col = ImVec4(0.50f, 0.76f, 0.10f, 0.85f);
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      } else {
        bg_col = ImVec4(0.427f, 0.655f, 0.071f, 0.78f);
        bdr_col = ImVec4(0.50f, 0.76f, 0.10f, 0.65f);
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      }
      break;
    case TopNavAccent::kQuit:
      if (active) {
        bg_col = kColRoseBtnHov;
        bdr_col = kColRoseText;
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      } else if (hovered) {
        bg_col = kColRoseBtnHov;
        bdr_col = kColRoseBdr;
        txt_col = kColTextPrimary;
        draw_bg = draw_bdr = true;
      } else {
        bg_col = ImVec4(0.450f, 0.055f, 0.165f, 0.78f);
        bdr_col = kColRoseBdr;
        txt_col = kColRoseText;
        draw_bg = draw_bdr = true;
      }
      break;
  }

  if (draw_bg) {
    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(bg_col), 8.0f);
  }
  if (draw_bdr) {
    dl->AddRect(pos, p_max, ImGui::GetColorU32(bdr_col), 8.0f, 0, active ? 1.5f : 1.0f);
  }

  const ImU32 col_u32 = ImGui::GetColorU32(txt_col);
  float cur_x = pos.x + pad_x;
  if (icon_sz.x > 0.0f) {
    dl->AddText(ImVec2(cur_x, pos.y + (height - icon_sz.y) * 0.5f), col_u32, icon);
    cur_x += icon_sz.x + icon_gap;
  }
  dl->AddText(ImVec2(cur_x, pos.y + (height - label_sz.y) * 0.5f), col_u32, label);

  PopFontSafe(fonts.semibold);
  return pressed;
}

std::string UpperAscii(std::string s) {
  for (char& ch : s) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }
  return s;
}

int32_t GetEffectiveFpsLimit() {
  if (!rex::cvar::GetFlagByName("majin_fps_limit").empty()) {
    const int32_t limit = rex::cvar::Query<int32_t>("majin_fps_limit");
    if (limit >= 0) return limit;
  }
  return rex::cvar::Query<bool>("majin_60fps") ? 60 : 30;
}

void ApplyLiveFpsLimit(int32_t fps_limit) {
  rex::cvar::SetFlagByName("majin_fps_limit", std::to_string(fps_limit));
  rex::cvar::SetFlagByName("majin_60fps", (fps_limit == 0 || fps_limit > 30) ? "true" : "false");
}

struct GraphicsPresetSpec {
  const char* id;
  const char* label;
  const char* description;
  int32_t render_scale;
  int32_t fps_limit;
  const char* upscaler;
  const char* post_effect;
  const char* foliage_alpha_mode;
  double draw_distance_scale;
  double dof_intensity;
  const char* dof_mode;
  double bloom_intensity;
  double fog_intensity;
  int32_t shadow_scale;
  const char* shadow_pcf_mode;
  bool shadow_receiver_bias;
  bool shadow_texel_snap;
  const char* shadow_sssm_mode;
};

constexpr GraphicsPresetSpec kGraphicsPresets[] = {
    {
        "low",
        "Native",
        "Xbox 360 Native - 1x (720p), 30 FPS, AA Off, 1x Shadows (1-Tap), Native DoF, 1.0x Draw Distance.",
        1, 30, "bilinear", "none", "original", 1.00, 0.40, "native", 0.80, 1.00, 1, "original", false, false, "auto",
    },
    {
        "medium",
        "Medium",
        "Balanced 720p - 1x (720p) + FSR 1.0, 60 FPS, FXAA Default, 1x Shadows (2x2 PCF), Lush Foliage (0.25), Native DoF, 1.0x Draw Distance.",
        1, 60, "fsr", "fxaa", "lush", 1.00, 0.40, "native", 0.80, 1.00, 1, "bilinear", false, false, "auto",
    },
    {
        "high",
        "High",
        "High 1440p - 2x (1440p), 60 FPS, FXAA Quality, 2x Shadows (4x4 PCF), Optical Bokeh, 3.0x Draw Distance.",
        2, 60, "bilinear", "fxaa_extreme", "solid", 3.00, 0.40, "bokeh", 0.80, 0.80, 2, "soft", true, true, "auto",
    },
    {
        "ultra",
        "Ultra",
        "Maximum 4K - 3x (4K), 60 FPS, FXAA Quality, 4x Shadows (6x6 PCF), Optical Bokeh, Smooth Foliage, 3.0x Draw Distance.",
        3, 60, "bilinear", "fxaa_extreme", "smooth", 3.00, 0.40, "bokeh", 0.80, 0.80, 4, "ultra", true, true, "auto",
    },
};

int DetectActiveGraphicsPreset() {
  int32_t cur_scale = 1;
  if (!rex::cvar::GetFlagByName("resolution_scale").empty()) {
    cur_scale = std::clamp(rex::cvar::Query<int32_t>("resolution_scale"), 1, 3);
  }
  const int32_t cur_fps = GetEffectiveFpsLimit();
  std::string cur_upscaler = rex::cvar::GetFlagByName("present_effect");
  if (cur_upscaler.empty()) cur_upscaler = "bilinear";
  const std::string cur_post = rex::cvar::GetFlagByName("swap_post_effect");
  std::string cur_foliage = rex::cvar::GetFlagByName("majin_foliage_alpha_mode");
  if (cur_foliage.empty()) cur_foliage = "solid";
  const double cur_draw_dist = rex::cvar::Query<double>("majin_draw_distance_scale");
  const double cur_dof = rex::cvar::Query<double>("majin_dof");
  std::string cur_dof_mode = "bokeh";
  if (!rex::cvar::GetFlagByName("majin_dof_mode").empty()) {
    cur_dof_mode = rex::cvar::Query<std::string>("majin_dof_mode");
  }
  const double cur_bloom = rex::cvar::Query<double>("majin_bloom");
  const double cur_fog = rex::cvar::Query<double>("majin_fog");
  const int32_t raw_shadow = rex::cvar::Query<int32_t>("majin_shadow_scale");
  const int32_t cur_shadow = raw_shadow <= 1 ? 1 : (raw_shadow >= 4 ? 4 : 2);
  std::string cur_pcf = rex::cvar::GetFlagByName("majin_shadow_pcf_mode");
  if (cur_pcf.empty()) cur_pcf = "soft";
  bool cur_rpb = true;
  if (!rex::cvar::GetFlagByName("majin_shadow_receiver_bias").empty()) {
    cur_rpb = rex::cvar::Query<bool>("majin_shadow_receiver_bias");
  }
  bool cur_snap = true;
  if (!rex::cvar::GetFlagByName("majin_shadow_texel_snap").empty()) {
    cur_snap = rex::cvar::Query<bool>("majin_shadow_texel_snap");
  }
  std::string cur_sssm = rex::cvar::GetFlagByName("majin_shadow_sssm_mode");
  if (cur_sssm.empty()) cur_sssm = "auto";

  auto approx_eq = [](double a, double b) { return std::fabs(a - b) < 0.015; };
  for (int i = 0; i < static_cast<int>(IM_ARRAYSIZE(kGraphicsPresets)); ++i) {
    const auto& p = kGraphicsPresets[i];
    if (cur_scale == p.render_scale &&
        cur_fps == p.fps_limit &&
        cur_upscaler == p.upscaler &&
        cur_post == p.post_effect &&
        cur_foliage == p.foliage_alpha_mode &&
        approx_eq(cur_draw_dist, p.draw_distance_scale) &&
        approx_eq(cur_dof, p.dof_intensity) &&
        cur_dof_mode == p.dof_mode &&
        approx_eq(cur_bloom, p.bloom_intensity) &&
        approx_eq(cur_fog, p.fog_intensity) &&
        cur_shadow == p.shadow_scale &&
        cur_pcf == p.shadow_pcf_mode &&
        cur_rpb == p.shadow_receiver_bias &&
        cur_snap == p.shadow_texel_snap &&
        cur_sssm == p.shadow_sssm_mode) {
      return i;
    }
  }
  return -1;
}

void ApplyGraphicsPreset(const GraphicsPresetSpec& p, bool is_vulkan,
                         const std::function<void()>& on_clear_caches) {
  if (is_vulkan && !rex::cvar::GetFlagByName("resolution_scale").empty()) {
    const int32_t cur_scale = std::clamp(rex::cvar::Query<int32_t>("resolution_scale"), 1, 3);
    if (cur_scale != p.render_scale) {
      rex::cvar::SetFlagByName("resolution_scale", std::to_string(p.render_scale));
    }
  }

  ApplyLiveFpsLimit(p.fps_limit);
  if (!rex::cvar::GetFlagByName("present_effect").empty()) {
    rex::cvar::SetFlagByName("present_effect", p.upscaler);
  }
  rex::cvar::SetFlagByName("swap_post_effect", p.post_effect);
  rex::cvar::SetFlagByName("majin_foliage_alpha_mode", p.foliage_alpha_mode);

  char num_buf[32];
  snprintf(num_buf, sizeof(num_buf), "%.2f", p.draw_distance_scale);
  rex::cvar::SetFlagByName("majin_draw_distance_scale", num_buf);
  snprintf(num_buf, sizeof(num_buf), "%.2f", p.dof_intensity);
  rex::cvar::SetFlagByName("majin_dof", num_buf);
  if (!rex::cvar::GetFlagByName("majin_dof_mode").empty()) {
    rex::cvar::SetFlagByName("majin_dof_mode", p.dof_mode);
  }
  snprintf(num_buf, sizeof(num_buf), "%.2f", p.bloom_intensity);
  rex::cvar::SetFlagByName("majin_bloom", num_buf);
  snprintf(num_buf, sizeof(num_buf), "%.2f", p.fog_intensity);
  rex::cvar::SetFlagByName("majin_fog", num_buf);

  const int32_t raw_shadow = rex::cvar::Query<int32_t>("majin_shadow_scale");
  const int32_t prev_shadow = raw_shadow <= 1 ? 1 : (raw_shadow >= 4 ? 4 : 2);
  rex::cvar::SetFlagByName("majin_shadow_scale", std::to_string(p.shadow_scale));
  if (is_vulkan) {
    rex::cvar::SetFlagByName("majin_shadow_pcf_mode", p.shadow_pcf_mode);
    rex::cvar::SetFlagByName("majin_shadow_receiver_bias", p.shadow_receiver_bias ? "true" : "false");
  }
  rex::cvar::SetFlagByName("majin_shadow_texel_snap", p.shadow_texel_snap ? "true" : "false");
  rex::cvar::SetFlagByName("majin_shadow_sssm_mode", p.shadow_sssm_mode);

  if (prev_shadow != p.shadow_scale && on_clear_caches) {
    on_clear_caches();
  }

  REXLOG_INFO("[InGameMenu] Applied graphics quality preset: {}", p.label);
}

void ApplyMajinInputMode(bool keyboard_mouse) {
  if (keyboard_mouse) {
    static constexpr std::pair<const char*, const char*> kDefaultBindings[] = {
        {"keybind_a", "Space,Shift+Space"},
        {"keybind_b", "E,Shift+E,Shift+Shift"},
        {"keybind_x", "LMB,Shift+LMB"},
        {"keybind_y", "R,Shift+R"},
        {"keybind_left_trigger", "Q,Shift+Q"},
        {"keybind_right_trigger", "RMB,Shift+RMB"},
        {"keybind_left_shoulder", "F,Shift+F"},
        {"keybind_right_shoulder", "C,Shift+C"},
        {"keybind_lstick_up", "W,Shift+W"},
        {"keybind_lstick_down", "S,Shift+S"},
        {"keybind_lstick_left", "A,Shift+A"},
        {"keybind_lstick_right", "D,Shift+D"},
        {"keybind_lstick_press", "V,Shift+V"},
        {"keybind_rstick_up", "I,Shift+I"},
        {"keybind_rstick_down", "K,Shift+K"},
        {"keybind_rstick_left", "J,Shift+J"},
        {"keybind_rstick_right", "L,Shift+L"},
        {"keybind_rstick_press", "MMB,Shift+MMB"},
        {"keybind_dpad_up", "Up,Shift+Up"},
        {"keybind_dpad_down", "Down,Shift+Down"},
        {"keybind_dpad_left", "Left,Shift+Left"},
        {"keybind_dpad_right", "Right,Shift+Right"},
        {"keybind_start", "Return,Shift+Return"},
        {"keybind_back", "Tab,Shift+Tab"},
        {"keybind_guide", "None"},
    };
    for (const auto& [flag, value] : kDefaultBindings) {
      if (rex::cvar::GetFlagSource(flag) == rex::cvar::Source::kDefault) {
        rex::cvar::SetFlagByName(flag, value);
      }
    }
    rex::cvar::SetFlagByName("mnk_mode", "true");
    rex::cvar::SetFlagByName("mnk_mouse", "true");
    REXLOG_INFO("[InGameMenu] Switched input mode to Keyboard & Mouse.");
  } else {
    rex::cvar::SetFlagByName("mnk_mode", "false");
    rex::cvar::SetFlagByName("mnk_mouse", "false");
    REXLOG_INFO("[InGameMenu] Switched input mode to Controller (Gamepad).");
  }
}

// Persisted across menu open/close during a play session.
// Opens fullscreen by default; switching to windowed mode remembers position & size.
struct OverlayWindowState {
  bool is_fullscreen = true;
  bool has_windowed_rect = false;
  ImVec2 windowed_pos = ImVec2(0.0f, 0.0f);
  ImVec2 windowed_size = ImVec2(880.0f, 640.0f);
  bool layout_style_initialized = false;
  bool use_playstation_layout = false;
};

OverlayWindowState g_overlay_state;

bool DetectPlayStationControllerConnected() {
#if defined(_WIN32)
  UINT count = 0;
  if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) {
    return false;
  }
  std::vector<RAWINPUTDEVICELIST> devices(count);
  if (GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1)) {
    return false;
  }
  for (UINT i = 0; i < count; ++i) {
    if (devices[i].dwType != RIM_TYPEHID) continue;
    RID_DEVICE_INFO info{};
    info.cbSize = sizeof(info);
    UINT info_size = sizeof(info);
    if (GetRawInputDeviceInfoA(devices[i].hDevice, RIDI_DEVICEINFO, &info, &info_size) ==
        static_cast<UINT>(-1)) {
      continue;
    }
    if (info.hid.dwVendorId == 0x054C && info.hid.usUsagePage == 0x01 &&
        (info.hid.usUsage == 0x04 || info.hid.usUsage == 0x05)) {
      return true;
    }
  }
#endif
  return false;
}

void InitLayoutStyleOnce() {
  if (g_overlay_state.layout_style_initialized) return;
  const std::string active_pack = rex::cvar::GetFlagByName("texture_packs");
  if (active_pack == "playstation_hd") {
    g_overlay_state.use_playstation_layout = true;
  } else if (active_pack == "xbox_hd") {
    g_overlay_state.use_playstation_layout = false;
  } else {
    g_overlay_state.use_playstation_layout = DetectPlayStationControllerConnected();
  }
  g_overlay_state.layout_style_initialized = true;
}

bool IsHdButtonPromptsEnabled() {
  return rex::cvar::GetFlagByName("texture_replace") == "true";
}

void SyncActiveTexturePackFromControls(bool hd_prompts_enabled, bool mnk_enabled, bool use_ps) {
  const char* pack_name =
      mnk_enabled ? "pc_kbm" : (use_ps ? "playstation_hd" : "xbox_hd");
  rex::cvar::SetFlagByName("texture_packs", pack_name);
  rex::cvar::SetFlagByName("texture_replace", hd_prompts_enabled ? "true" : "false");
}

void ClampWindowedRect(const ImVec2& vp_pos, const ImVec2& vp_size) {
  const float min_w = std::min(720.0f, std::max(320.0f, vp_size.x - 24.0f));
  const float min_h = std::min(480.0f, std::max(280.0f, vp_size.y - 24.0f));
  const float max_w = std::max(min_w, vp_size.x - 16.0f);
  const float max_h = std::max(min_h, vp_size.y - 16.0f);

  g_overlay_state.windowed_size.x = std::clamp(g_overlay_state.windowed_size.x, min_w, max_w);
  g_overlay_state.windowed_size.y = std::clamp(g_overlay_state.windowed_size.y, min_h, max_h);

  const float min_x = vp_pos.x - g_overlay_state.windowed_size.x + 120.0f;
  const float max_x = vp_pos.x + vp_size.x - 120.0f;
  const float min_y = vp_pos.y;
  const float max_y = vp_pos.y + vp_size.y - 56.0f;

  g_overlay_state.windowed_pos.x = std::clamp(g_overlay_state.windowed_pos.x, min_x, std::max(min_x, max_x));
  g_overlay_state.windowed_pos.y = std::clamp(g_overlay_state.windowed_pos.y, min_y, std::max(min_y, max_y));
}

void InitDefaultWindowedRect(const ImVec2& vp_pos, const ImVec2& vp_size) {
  const float def_w = std::clamp(vp_size.x * 0.72f, 720.0f, 960.0f);
  const float def_h = std::clamp(vp_size.y * 0.78f, 480.0f, 680.0f);
  g_overlay_state.windowed_size = ImVec2(def_w, def_h);
  g_overlay_state.windowed_pos = ImVec2(
      vp_pos.x + (vp_size.x - def_w) * 0.5f,
      vp_pos.y + (vp_size.y - def_h) * 0.5f);
  ClampWindowedRect(vp_pos, vp_size);
  g_overlay_state.has_windowed_rect = true;
}

bool DrawWindowModeButton(const char* id, float size, bool is_fullscreen, bool* out_hovered) {
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  if (out_hovered) *out_hovered = hovered;

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p_max(pos.x + size, pos.y + size);

  if (active) {
    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(ImVec4(0.240f, 0.270f, 0.350f, 1.00f)), 7.0f);
  } else if (hovered) {
    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(ImVec4(0.196f, 0.220f, 0.290f, 0.90f)), 7.0f);
  }

  const ImU32 icon_col = ImGui::GetColorU32(
      hovered ? kColTextPrimary : ImVec4(0.760f, 0.800f, 0.860f, 1.00f));
  const float cx = pos.x + size * 0.5f;
  const float cy = pos.y + size * 0.5f;

  if (is_fullscreen) {
    // Restore Down (Windowed Mode) icon: overlapping front + back squares
    const ImVec2 front_min(cx - 5.0f, cy - 2.0f);
    const ImVec2 front_max(cx + 3.0f, cy + 6.0f);
    dl->AddRect(front_min, front_max, icon_col, 1.5f, 0, 1.5f);

    // Back square top & right edges peeking behind the front square
    dl->PathClear();
    dl->PathLineTo(ImVec2(cx - 2.0f, cy - 2.5f));
    dl->PathLineTo(ImVec2(cx - 2.0f, cy - 5.0f));
    dl->PathLineTo(ImVec2(cx + 5.5f, cy - 5.0f));
    dl->PathLineTo(ImVec2(cx + 5.5f, cy + 2.5f));
    dl->PathLineTo(ImVec2(cx + 3.0f, cy + 2.5f));
    dl->PathStroke(icon_col, 0, 1.5f);
  } else {
    // Maximize (Fullscreen Mode) icon: crisp rounded square
    dl->AddRect(ImVec2(cx - 5.0f, cy - 5.0f), ImVec2(cx + 5.0f, cy + 5.0f),
                icon_col, 1.5f, 0, 1.5f);
  }

  if (hovered) {
    ImGui::SetTooltip("%s", is_fullscreen
                                ? "Windowed Mode (drag to inspect live changes)"
                                : "Fullscreen Mode");
  }
  return pressed;
}

bool DrawCloseButton(const char* id, float size, bool* out_hovered) {
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  if (out_hovered) *out_hovered = hovered;

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p_max(pos.x + size, pos.y + size);

  if (active) {
    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(kColRoseBtn), 7.0f);
  } else if (hovered) {
    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(kColRoseBtnHov), 7.0f);
  }

  const ImU32 icon_col = ImGui::GetColorU32(
      hovered ? kColTextPrimary : ImVec4(0.760f, 0.800f, 0.860f, 1.00f));
  const float cx = pos.x + size * 0.5f;
  const float cy = pos.y + size * 0.5f;
  constexpr float kHalf = 4.5f;
  dl->AddLine(ImVec2(cx - kHalf, cy - kHalf), ImVec2(cx + kHalf, cy + kHalf), icon_col, 1.75f);
  dl->AddLine(ImVec2(cx + kHalf, cy - kHalf), ImVec2(cx - kHalf, cy + kHalf), icon_col, 1.75f);

  if (hovered) {
    ImGui::SetTooltip("Close Menu (F1 / ESC)");
  }
  return pressed;
}

}  // namespace

std::unique_ptr<rex::ui::ImmediateTexture> CreatePromptsAtlasTexture(
    rex::ui::ImmediateDrawer* immediate_drawer) {
  if (!immediate_drawer) {
    return nullptr;
  }
  int width = 0;
  int height = 0;
  std::vector<uint8_t> rgba = rex::ui::DecodeImageRGBA(
      GetInputPromptsAtlasPngData(), GetInputPromptsAtlasPngSize(), width, height);
  if (rgba.empty() || width <= 0 || height <= 0) {
    REXLOG_WARN("[InGameMenu] Failed to decode embedded Kenney input prompts atlas.");
    return nullptr;
  }
  auto texture = immediate_drawer->CreateTexture(
      static_cast<uint32_t>(width), static_cast<uint32_t>(height),
      rex::ui::ImmediateTextureFilter::kLinear, false, rgba.data());
  if (!texture) {
    REXLOG_WARN("[InGameMenu] Failed to create GPU texture for Kenney input prompts atlas.");
  }
  return texture;
}

InGameMenuDialog::InGameMenuDialog(rex::ui::ImGuiDrawer* imgui_drawer,
                                   std::function<void()> on_resume,
                                   std::function<void()> on_quit,
                                   std::function<void()> on_clear_caches,
                                   rex::ui::ImmediateTexture* prompts_atlas_texture)
    : rex::ui::ImGuiDialog(imgui_drawer),
      on_resume_(std::move(on_resume)),
      on_quit_(std::move(on_quit)),
      on_clear_caches_(std::move(on_clear_caches)),
      prompts_atlas_texture_(prompts_atlas_texture),
      apply_windowed_rect_(!g_overlay_state.is_fullscreen) {
  rex::input::mnk::SetMouseLookActive(false);
  REXLOG_INFO("[InGameMenu] Opened in-game settings overlay.");
}

InGameMenuDialog::~InGameMenuDialog() {
  rex::input::mnk::SetMouseLookActive(true);
  REXLOG_INFO("[InGameMenu] Closed in-game settings overlay.");
}

ImTextureID InGameMenuDialog::PromptsAtlasTextureId() const {
  return prompts_atlas_texture_
             ? reinterpret_cast<ImTextureID>(prompts_atlas_texture_)
             : ImTextureID{};
}

bool InGameMenuDialog::SaveSettingsToLauncherConfig() {
  const auto config_path = FindLauncherConfigPath();
  if (config_path.empty()) {
    REXLOG_WARN("[InGameMenu] launcher-usa.json not found to save settings.");
    return false;
  }

  std::ifstream infile(config_path);
  if (!infile.is_open()) return false;
  std::stringstream buffer;
  buffer << infile.rdbuf();
  infile.close();

  std::string json = buffer.str();

  // Read current live cvar states
  const std::string post_effect = rex::cvar::Query<std::string>("swap_post_effect");
  const double dedither_strength = rex::cvar::Query<double>("swap_dedither_strength");
  std::string foliage_alpha_mode = "solid";
  if (!rex::cvar::GetFlagByName("majin_foliage_alpha_mode").empty()) {
    foliage_alpha_mode = rex::cvar::Query<std::string>("majin_foliage_alpha_mode");
  }
  const std::string upscaler = rex::cvar::Query<std::string>("present_effect");
  const bool mnk_enabled = rex::cvar::Query<bool>("mnk_mode");
  const double mouse_sens = rex::cvar::Query<double>("mnk_sensitivity");
  const double fov_scale = rex::cvar::Query<double>("majin_fov_scale");
  const double draw_distance_scale = rex::cvar::Query<double>("majin_draw_distance_scale");
  const double dof = rex::cvar::Query<double>("majin_dof");
  std::string dof_mode = "bokeh";
  if (!rex::cvar::GetFlagByName("majin_dof_mode").empty()) {
    dof_mode = rex::cvar::Query<std::string>("majin_dof_mode");
  }
  const double bloom = rex::cvar::Query<double>("majin_bloom");
  const double fog = rex::cvar::Query<double>("majin_fog");
  bool tepeu_ambient_vfx = true;
  if (!rex::cvar::GetFlagByName("majin_tepeu_ambient_vfx").empty()) {
    tepeu_ambient_vfx = rex::cvar::Query<bool>("majin_tepeu_ambient_vfx");
  }
  bool tyndall_enabled = true;
  if (!rex::cvar::GetFlagByName("majin_tyndall").empty()) {
    tyndall_enabled = rex::cvar::Query<bool>("majin_tyndall");
  }
  const bool pause_distortion = rex::cvar::Query<bool>("majin_pause_distortion");
  const bool dither = rex::cvar::Query<bool>("present_dither");
  const bool vsync = rex::cvar::Query<bool>("vsync");
  const bool step_fix = rex::cvar::Query<bool>("majin_step_fix");
  const bool anim_fix = rex::cvar::Query<bool>("majin_submotion_fix");
  const bool dt_smoothing = rex::cvar::Query<bool>("majin_dt_smooth");
  const bool skip_cutscenes = rex::cvar::Query<bool>("majin_skip_cutscenes");
  const int32_t cutscene_speed = rex::cvar::Query<int32_t>("majin_cutscene_speed");
  const double cas_sharp = rex::cvar::Query<double>("present_cas_additional_sharpness");
  const double fsr_reduction = rex::cvar::Query<double>("present_fsr_sharpness_reduction");
  const bool window_fps = rex::cvar::Query<bool>("majin_window_fps");
  const bool dev_mode = rex::cvar::Query<bool>("majin_dev_mode");
  const int32_t shadow_scale = rex::cvar::Query<int32_t>("majin_shadow_scale");
  std::string shadow_pcf_mode = "soft";
  if (!rex::cvar::GetFlagByName("majin_shadow_pcf_mode").empty()) {
    shadow_pcf_mode = rex::cvar::Query<std::string>("majin_shadow_pcf_mode");
  }
  bool shadow_receiver_bias = true;
  if (!rex::cvar::GetFlagByName("majin_shadow_receiver_bias").empty()) {
    shadow_receiver_bias = rex::cvar::Query<bool>("majin_shadow_receiver_bias");
  }
  bool shadow_two_sided = false;
  if (!rex::cvar::GetFlagByName("majin_shadow_two_sided").empty()) {
    shadow_two_sided = rex::cvar::Query<bool>("majin_shadow_two_sided");
  }
  bool shadow_texel_snap = true;
  if (!rex::cvar::GetFlagByName("majin_shadow_texel_snap").empty()) {
    shadow_texel_snap = rex::cvar::Query<bool>("majin_shadow_texel_snap");
  }
  std::string shadow_sssm_mode = "auto";
  if (!rex::cvar::GetFlagByName("majin_shadow_sssm_mode").empty()) {
    shadow_sssm_mode = rex::cvar::Query<std::string>("majin_shadow_sssm_mode");
  }
  double shadow_slope_bias = 0.00;
  if (!rex::cvar::GetFlagByName("majin_shadow_slope_bias").empty()) {
    shadow_slope_bias = rex::cvar::Query<double>("majin_shadow_slope_bias");
  }
  double shadow_const_bias = 0.000;
  if (!rex::cvar::GetFlagByName("majin_shadow_constant_bias").empty()) {
    shadow_const_bias = rex::cvar::Query<double>("majin_shadow_constant_bias");
  }
  double shadow_bias_clamp = 0.000;
  if (!rex::cvar::GetFlagByName("majin_shadow_bias_clamp").empty()) {
    shadow_bias_clamp = rex::cvar::Query<double>("majin_shadow_bias_clamp");
  }

  char sens_buf[32];
  snprintf(sens_buf, sizeof(sens_buf), "%.1f", mouse_sens);
  char fov_buf[32];
  snprintf(fov_buf, sizeof(fov_buf), "%.2f", fov_scale);
  char draw_dist_buf[32];
  snprintf(draw_dist_buf, sizeof(draw_dist_buf), "%.2f", draw_distance_scale);
  char strength_buf[32];
  snprintf(strength_buf, sizeof(strength_buf), "%.2f", dedither_strength);
  char dof_buf[32];
  snprintf(dof_buf, sizeof(dof_buf), "%.2f", dof);
  char bloom_buf[32];
  snprintf(bloom_buf, sizeof(bloom_buf), "%.2f", bloom);
  char fog_buf[32];
  snprintf(fog_buf, sizeof(fog_buf), "%.2f", fog);
  char cas_buf[32];
  snprintf(cas_buf, sizeof(cas_buf), "%.2f", cas_sharp);
  char fsr_buf[32];
  snprintf(fsr_buf, sizeof(fsr_buf), "%.2f", fsr_reduction);
  char slope_bias_buf[32];
  snprintf(slope_bias_buf, sizeof(slope_bias_buf), "%.2f", shadow_slope_bias);
  char const_bias_buf[32];
  snprintf(const_bias_buf, sizeof(const_bias_buf), "%.3f", shadow_const_bias);
  char bias_clamp_buf[32];
  snprintf(bias_clamp_buf, sizeof(bias_clamp_buf), "%.3f", shadow_bias_clamp);

  const int32_t active_fps_limit = GetEffectiveFpsLimit();
  const std::string frame_rate_mode =
      (active_fps_limit == 0) ? "Uncapped" : (active_fps_limit > 30 ? "60" : "30");
  int32_t active_render_scale = 1;
  if (!rex::cvar::GetFlagByName("resolution_scale").empty()) {
    active_render_scale = std::clamp(rex::cvar::Query<int32_t>("resolution_scale"), 1, 3);
  }

  ReplaceJsonField(json, "RenderScale", std::to_string(active_render_scale));
  ReplaceJsonField(json, "FrameRateMode", "\"" + frame_rate_mode + "\"");
  ReplaceJsonField(json, "PostEffect", "\"" + post_effect + "\"");
  ReplaceJsonField(json, "DeDitherStrength", strength_buf);
  ReplaceJsonField(json, "FoliageAlphaMode", "\"" + foliage_alpha_mode + "\"");
  ReplaceJsonField(json, "Upscaler", "\"" + upscaler + "\"");
  ReplaceJsonField(json, "CasSharpness", cas_buf);
  ReplaceJsonField(json, "FsrReduction", fsr_buf);
  ReplaceJsonField(json, "InputMode", mnk_enabled ? "\"KeyboardMouse\"" : "\"Controller\"");
  ReplaceJsonField(json, "HdButtonPrompts", IsHdButtonPromptsEnabled() ? "true" : "false");
  InitLayoutStyleOnce();
  ReplaceJsonField(json, "GamepadPromptStyle",
                   g_overlay_state.use_playstation_layout ? "\"playstation\"" : "\"xbox\"");
  ReplaceJsonField(json, "MouseSensitivity", sens_buf);
  ReplaceJsonField(json, "FovScale", fov_buf);
  ReplaceJsonField(json, "DrawDistanceScale", draw_dist_buf);
  ReplaceJsonField(json, "DepthOfField", dof > 0.001 ? "true" : "false");
  ReplaceJsonField(json, "DepthOfFieldIntensity", dof_buf);
  ReplaceJsonField(json, "DepthOfFieldMode", "\"" + dof_mode + "\"");
  ReplaceJsonField(json, "Bloom", bloom > 0.0 ? "true" : "false");
  ReplaceJsonField(json, "BloomIntensity", bloom_buf);
  ReplaceJsonField(json, "FogIntensity", fog_buf);
  ReplaceJsonField(json, "TepeuAmbientVfx", tepeu_ambient_vfx ? "true" : "false");
  ReplaceJsonField(json, "Tyndall", tyndall_enabled ? "true" : "false");
  ReplaceJsonField(json, "PauseDistortion", pause_distortion ? "true" : "false");
  ReplaceJsonField(json, "PresentDither", dither ? "true" : "false");
  ReplaceJsonField(json, "WindowFps", window_fps ? "true" : "false");
  ReplaceJsonField(json, "VSync", vsync ? "true" : "false");
  ReplaceJsonField(json, "StepFix", step_fix ? "true" : "false");
  ReplaceJsonField(json, "AnimSpeedFix", anim_fix ? "true" : "false");
  ReplaceJsonField(json, "DtSmoothing", dt_smoothing ? "true" : "false");
  ReplaceJsonField(json, "SkipCutscenes", skip_cutscenes ? "true" : "false");
  ReplaceJsonField(json, "CutsceneSpeed", std::to_string(cutscene_speed));
  ReplaceJsonField(json, "ShadowScale", std::to_string(shadow_scale <= 1 ? 1 : (shadow_scale >= 4 ? 4 : 2)));
  ReplaceJsonField(json, "ShadowPcfMode", "\"" + shadow_pcf_mode + "\"");
  ReplaceJsonField(json, "ShadowReceiverBias", shadow_receiver_bias ? "true" : "false");
  ReplaceJsonField(json, "ShadowTwoSided", shadow_two_sided ? "true" : "false");
  ReplaceJsonField(json, "ShadowTexelSnap", shadow_texel_snap ? "true" : "false");
  ReplaceJsonField(json, "ShadowSssmMode", "\"" + shadow_sssm_mode + "\"");
  ReplaceJsonField(json, "ShadowSlopeBias", slope_bias_buf);
  ReplaceJsonField(json, "ShadowConstantBias", const_bias_buf);
  ReplaceJsonField(json, "ShadowBiasClamp", bias_clamp_buf);
  ReplaceJsonField(json, "DevMode", dev_mode ? "true" : "false");

  std::ofstream outfile(config_path, std::ios::trunc);
  if (!outfile.is_open()) return false;
  outfile << json;
  outfile.close();

  REXLOG_INFO("[InGameMenu] Successfully updated launcher configuration: {}", config_path.string());
  return true;
}

void InGameMenuDialog::SelectNavItem(NavItem item) {
  if (active_nav_ != item) {
    active_nav_ = item;
    if (static_cast<int>(item) <= static_cast<int>(NavItem::kPreferences)) {
      last_settings_nav_ = item;
    }
    focus_content_pending_ = true;
  }
}

void InGameMenuDialog::DrawTopNavBar(bool& resume_requested) {
  const auto& fonts = GetUiFonts();
  const ImTextureID atlas_tex = PromptsAtlasTextureId();
  InitLayoutStyleOnce();
  const bool use_ps = g_overlay_state.use_playstation_layout;

  constexpr float kNavBarHeight = 48.0f;
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.075f, 0.086f, 0.118f, 0.96f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);

  if (ImGui::BeginChild("MajinTopNavBar", ImVec2(0.0f, kNavBarHeight),
                        ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                            ImGuiWindowFlags_NoNav)) {
    const float bar_w = ImGui::GetWindowWidth();
    const bool show_icons = bar_w >= 1120.0f;
    const bool compact_labels = bar_w < 960.0f;
    constexpr float kPillH = 32.0f;
    constexpr float kBumperSz = 24.0f;
    const float pill_y = (kNavBarHeight - kPillH) * 0.5f;
    const float bumper_y = (kNavBarHeight - kBumperSz) * 0.5f;

    auto draw_bumper = [&](InputPromptIcon icon) {
      const ImVec2 pos = ImGui::GetCursorScreenPos();
      ImGui::Dummy(ImVec2(kBumperSz, kBumperSz));
      if (atlas_tex) {
        const InputPromptUv uv = GetInputPromptUv(icon);
        ImGui::GetWindowDrawList()->AddImage(
            atlas_tex, pos, ImVec2(pos.x + kBumperSz, pos.y + kBumperSz), uv.uv0, uv.uv1);
      }
    };

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(5.0f, 0.0f));

    // Left bumper hint (LB / L1)
    ImGui::SetCursorPosY(bumper_y);
    draw_bumper(use_ps ? InputPromptIcon::kPsL1 : InputPromptIcon::kXboxLB);

    // 6 Settings Tabs
    struct TabDef {
      NavItem item;
      const char* id;
      const char* icon;
      const char* full_label;
      const char* short_label;
    };
    const TabDef tabs[] = {
        {NavItem::kGraphics, "##NavGraphics", ICON_SOLAR_MONITOR, "Graphics", "Graphics"},
        {NavItem::kShadow, "##NavShadow", ICON_SOLAR_SHADOW, "Shadow", "Shadow"},
        {NavItem::kAtmosphere, "##NavAtmosphere", ICON_SOLAR_ATMOSPHERE, "Atmosphere", "Atmo"},
        {NavItem::kControls, "##NavControls", ICON_SOLAR_GAMEPAD, "Controls", "Controls"},
        {NavItem::kFixes, "##NavFixes", ICON_SOLAR_SHIELD, "Fixes", "Fixes"},
        {NavItem::kPreferences, "##NavPreferences", ICON_SOLAR_SETTINGS, "Preferences", "Prefs"},
    };
    for (const auto& t : tabs) {
      ImGui::SameLine();
      ImGui::SetCursorPosY(pill_y);
      const char* lbl = compact_labels ? t.short_label : t.full_label;
      if (DrawTopNavPill(t.id, t.icon, lbl, active_nav_ == t.item, TopNavAccent::kTab,
                         show_icons)) {
        SelectNavItem(t.item);
      }
    }

    // Subtle vertical divider centered between settings tabs and session actions
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetCursorPosY(pill_y);
    {
      const float div_x = ImGui::GetCursorScreenPos().x;
      const float bar_top_y = ImGui::GetWindowPos().y;
      constexpr float kDivH = 22.0f;
      const float div_y0 = bar_top_y + (kNavBarHeight - kDivH) * 0.5f;
      ImGui::Dummy(ImVec2(1.0f, kPillH));
      ImGui::GetWindowDrawList()->AddLine(
          ImVec2(div_x, div_y0),
          ImVec2(div_x, div_y0 + kDivH),
          ImGui::GetColorU32(kColDarkBorder),
          1.0f);
    }

    // Action pills on the same L/R navigation rail: Save to Config, Resume, Quit Game
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetCursorPosY(pill_y);
    if (DrawTopNavPill("##NavSave", ICON_SOLAR_DISKETTE,
                       compact_labels ? "Save" : "Save to Config",
                       active_nav_ == NavItem::kSaveConfig, TopNavAccent::kSave, show_icons)) {
      if (SaveSettingsToLauncherConfig()) {
        save_status_msg_ = "Settings saved to launcher!";
        save_status_ok_ = true;
      } else {
        save_status_msg_ = "Could not save to config file.";
        save_status_ok_ = false;
      }
      save_status_timer_ = 3.5f;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosY(pill_y);
    if (DrawTopNavPill("##NavResume", ICON_SOLAR_PLAY, "Resume",
                       active_nav_ == NavItem::kResume, TopNavAccent::kResume, show_icons)) {
      resume_requested = true;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosY(pill_y);
    if (DrawTopNavPill("##NavQuit", ICON_SOLAR_LOGOUT,
                       compact_labels ? "Quit" : "Quit Game",
                       active_nav_ == NavItem::kQuitGame, TopNavAccent::kQuit, show_icons)) {
      SelectNavItem(NavItem::kQuitGame);
    }

    // Right bumper hint (RB / R1)
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetCursorPosY(bumper_y);
    draw_bumper(use_ps ? InputPromptIcon::kPsR1 : InputPromptIcon::kXboxRB);

    ImGui::PopStyleVar();

    // Crisp bottom divider
    const ImVec2 npos = ImGui::GetWindowPos();
    const ImVec2 nsz = ImGui::GetWindowSize();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(npos.x, npos.y + nsz.y - 1.0f),
        ImVec2(npos.x + nsz.x, npos.y + nsz.y - 1.0f),
        ImGui::GetColorU32(kColDarkBorder),
        1.0f);
  }
  ImGui::EndChild();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();
  (void)fonts;
}

void InGameMenuDialog::OnDraw(ImGuiIO& io) {
  if (close_dispatched_) {
    return;
  }
  if (save_status_timer_ > 0.0f) {
    save_status_timer_ -= io.DeltaTime;
    if (save_status_timer_ <= 0.0f) {
      save_status_msg_.clear();
    }
  }

  const bool nav_busy_before =
      ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  bool resume_requested = false;
  bool quit_requested = false;

  // Gamepad LB / RB (L1 / R1) moves across the entire top bar:
  // Graphics -> Shadow -> Atmosphere -> Controls -> Fixes -> Preferences -> Save -> Resume -> Quit
  constexpr int kNavCount = static_cast<int>(NavItem::kCount);
  if (!nav_busy_before && !nav_busy_prev_frame_) {
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) {
      SelectNavItem(
          static_cast<NavItem>((static_cast<int>(active_nav_) + kNavCount - 1) % kNavCount));
    } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) {
      SelectNavItem(
          static_cast<NavItem>((static_cast<int>(active_nav_) + 1) % kNavCount));
    }
  }

  const auto& fonts = GetUiFonts();
  PushFontSafe(fonts.body);

  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImVec2 vp_pos = viewport ? viewport->Pos : ImVec2(0.0f, 0.0f);
  const ImVec2 vp_size =
      (viewport && viewport->Size.x > 0.0f && viewport->Size.y > 0.0f)
          ? viewport->Size
          : io.DisplaySize;

  const bool is_fullscreen = g_overlay_state.is_fullscreen;

  // Zero-latency custom title bar drag when in windowed mode
  if (dragging_window_) {
    if (!is_fullscreen && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      g_overlay_state.windowed_pos = ImVec2(
          io.MousePos.x - drag_offset_.x,
          io.MousePos.y - drag_offset_.y);
      ClampWindowedRect(vp_pos, vp_size);
      ImGui::SetNextWindowPos(g_overlay_state.windowed_pos, ImGuiCond_Always);
    } else {
      dragging_window_ = false;
    }
  }

  ImGuiWindowFlags window_flags =
      ImGuiWindowFlags_NoCollapse |
      ImGuiWindowFlags_NoTitleBar |
      ImGuiWindowFlags_NoScrollbar |
      ImGuiWindowFlags_NoScrollWithMouse;

  if (is_fullscreen) {
    ImGui::SetNextWindowPos(vp_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(vp_size, ImGuiCond_Always);
    window_flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
  } else {
    if (!g_overlay_state.has_windowed_rect) {
      InitDefaultWindowedRect(vp_pos, vp_size);
      apply_windowed_rect_ = true;
    }

    const float min_w = std::min(780.0f, std::max(320.0f, vp_size.x - 24.0f));
    const float min_h = std::min(480.0f, std::max(280.0f, vp_size.y - 24.0f));
    const float max_w = std::max(min_w, vp_size.x - 16.0f);
    const float max_h = std::max(min_h, vp_size.y - 16.0f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, min_h), ImVec2(max_w, max_h));

    if (apply_windowed_rect_) {
      ClampWindowedRect(vp_pos, vp_size);
      ImGui::SetNextWindowPos(g_overlay_state.windowed_pos, ImGuiCond_Always);
      ImGui::SetNextWindowSize(g_overlay_state.windowed_size, ImGuiCond_Always);
      apply_windowed_rect_ = false;
    }
  }

  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, is_fullscreen ? 0.0f : 12.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, is_fullscreen ? 0.0f : 1.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.059f, 0.067f, 0.090f, 0.97f));

  const bool window_open =
      ImGui::Begin("Majistic Recomp - In-Game Settings###MajinInGameOverlay", nullptr, window_flags);

  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);

  if (window_open) {
    const ImVec2 parent_win_pos = ImGui::GetWindowPos();
    const ImVec2 parent_win_size = ImGui::GetWindowSize();
    if (!is_fullscreen) {
      g_overlay_state.windowed_pos = parent_win_pos;
      g_overlay_state.windowed_size = parent_win_size;
      g_overlay_state.has_windowed_rect = true;
    }

    // If the outer frame gained focus (e.g. clicking empty header space),
    // redirect navigation focus right back into the scrollable content list.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_None)) {
      focus_content_pending_ = true;
    }

    const bool dev_mode = rex::cvar::Query<bool>("majin_dev_mode");
    constexpr float kHeaderHeight = 46.0f;
    bool toggle_mode_requested = false;

    // =========================================================================
    // TOP HEADER BAR (brand, session badge, save toast, window controls)
    // Marked NoNav so gamepad D-Pad never leaves the settings area.
    // =========================================================================
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kColDarkCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    if (ImGui::BeginChild("MajinTopHeader", ImVec2(0.0f, kHeaderHeight),
                          ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                              ImGuiWindowFlags_NoNav)) {
      const float title_h = fonts.title ? fonts.title->LegacySize : ImGui::GetTextLineHeight();
      ImGui::SetCursorPosY((kHeaderHeight - title_h) * 0.5f);

      PushFontSafe(fonts.title);
      ImGui::PushStyleColor(ImGuiCol_Text, kColTextPrimary);
      ImGui::TextUnformatted("MAJISTIC RECOMP");
      ImGui::PopStyleColor();
      PopFontSafe(fonts.title);

      ImGui::SameLine(0.0f, 10.0f);
      ImGui::SetCursorPosY((kHeaderHeight - 20.0f) * 0.5f);
      DrawPillBadge("IN-GAME", kColSkyBadgeBg, kColSkyBadgeBdr, kColSkyAccent);

      if (dev_mode) {
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetCursorPosY((kHeaderHeight - 20.0f) * 0.5f);
        DrawPillBadge("DEV", kColAmberBg, kColAmberBdr, kColAmberText);
      }

      // Compact active session badge (moved from old sidebar)
      {
        const std::string backend = rex::cvar::GetFlagByName("gpu_backend");
        const std::string res_scale = rex::cvar::GetFlagByName("resolution_scale");
        const bool is_vulkan = (backend == "vulkan");
        const std::string session_txt =
            UpperAscii(backend.empty() ? "d3d12" : backend) + " " +
            (res_scale.empty() ? "1" : res_scale) + "x";
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetCursorPosY((kHeaderHeight - 20.0f) * 0.5f);
        DrawPillBadge(session_txt.c_str(),
                      ImVec4(0.059f, 0.067f, 0.090f, 0.85f),
                      kColDarkBorder,
                      is_vulkan ? kColSkyAccent : kColAmberText);
      }

      if (!save_status_msg_.empty()) {
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::SetCursorPosY((kHeaderHeight - ImGui::GetTextLineHeight()) * 0.5f);
        PushFontSafe(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, save_status_ok_ ? kColMajinLight : kColAmberText);
        ImGui::TextUnformatted(save_status_msg_.c_str());
        ImGui::PopStyleColor();
        PopFontSafe(fonts.caption);
      }

      // Right side: shortcut hint + windowed/fullscreen toggle + close button
      const char* shortcut_hint =
          is_fullscreen
              ? "[F1]/[ESC] or Hold [Start+Select]"
              : "Drag bar  |  [F1]/[ESC] or Hold [Start+Select]";
      PushFontSafe(fonts.caption);
      const float hint_w = ImGui::CalcTextSize(shortcut_hint).x;
      const float hint_h = ImGui::GetTextLineHeight();
      PopFontSafe(fonts.caption);

      constexpr float kHeaderBtnSz = 28.0f;
      constexpr float kHeaderBtnGap = 6.0f;
      const float right_edge = ImGui::GetWindowWidth() - 14.0f;
      const float close_btn_x = right_edge - kHeaderBtnSz;
      const float mode_btn_x = close_btn_x - kHeaderBtnGap - kHeaderBtnSz;
      const float hint_x = mode_btn_x - 14.0f - hint_w;

      if (hint_x > ImGui::GetCursorPosX() + 16.0f) {
        ImGui::SameLine();
        ImGui::SetCursorPos(ImVec2(hint_x, (kHeaderHeight - hint_h) * 0.5f));
        PushFontSafe(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
        ImGui::TextUnformatted(shortcut_hint);
        ImGui::PopStyleColor();
        PopFontSafe(fonts.caption);
      }

      const float btn_y = (kHeaderHeight - kHeaderBtnSz) * 0.5f;
      bool mode_btn_hovered = false;
      bool close_btn_hovered = false;

      ImGui::SetCursorPos(ImVec2(mode_btn_x, btn_y));
      if (DrawWindowModeButton("##HeaderWindowMode", kHeaderBtnSz, is_fullscreen, &mode_btn_hovered)) {
        toggle_mode_requested = true;
      }

      ImGui::SetCursorPos(ImVec2(close_btn_x, btn_y));
      if (DrawCloseButton("##HeaderClose", kHeaderBtnSz, &close_btn_hovered)) {
        resume_requested = true;
      }

      // Drag header to reposition window in windowed mode; double-click to toggle fullscreen
      const bool header_btn_hovered = mode_btn_hovered || close_btn_hovered;
      if (ImGui::IsWindowHovered() && !header_btn_hovered && !ImGui::IsAnyItemActive()) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          toggle_mode_requested = true;
        } else if (!is_fullscreen && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
          dragging_window_ = true;
          drag_offset_ = ImVec2(io.MousePos.x - parent_win_pos.x,
                                io.MousePos.y - parent_win_pos.y);
        }
      }

      // Bottom divider
      const ImVec2 hpos = ImGui::GetWindowPos();
      const ImVec2 hsz = ImGui::GetWindowSize();
      ImGui::GetWindowDrawList()->AddLine(
          ImVec2(hpos.x, hpos.y + hsz.y - 1.0f),
          ImVec2(hpos.x + hsz.x, hpos.y + hsz.y - 1.0f),
          ImGui::GetColorU32(kColDarkBorder),
          1.0f);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    if (toggle_mode_requested) {
      dragging_window_ = false;
      if (g_overlay_state.is_fullscreen) {
        g_overlay_state.is_fullscreen = false;
        if (!g_overlay_state.has_windowed_rect) {
          InitDefaultWindowedRect(vp_pos, vp_size);
        } else {
          ClampWindowedRect(vp_pos, vp_size);
        }
        apply_windowed_rect_ = true;
      } else {
        g_overlay_state.windowed_pos = parent_win_pos;
        g_overlay_state.windowed_size = parent_win_size;
        g_overlay_state.has_windowed_rect = true;
        g_overlay_state.is_fullscreen = true;
      }
    }

    // =========================================================================
    // TOP NAVIGATION BAR (L1/LB .. Tabs + Save / Resume / Quit .. R1/RB)
    // =========================================================================
    DrawTopNavBar(resume_requested);

    ImGui::PopStyleVar();  // ItemSpacing(0, 0)

    // =========================================================================
    // MAIN SCROLLABLE CONTENT AREA (Single flat nav scope for free D-Pad nav)
    // =========================================================================
    char scroll_id[32];
    snprintf(scroll_id, sizeof(scroll_id), "MajinTabScroll_%d", static_cast<int>(active_nav_));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, kColDarkBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 18.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));

    if (focus_content_pending_) {
      ImGui::SetNextWindowFocus();
    }

    if (ImGui::BeginChild(scroll_id, ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_AlwaysUseWindowPadding)) {
      if (focus_content_pending_) {
        ImGui::SetScrollY(0.0f);
        if (ImGuiContext* ctx = ImGui::GetCurrentContext()) {
          if (ImGuiWindow* cur_win = ctx->CurrentWindow) {
            cur_win->NavLastIds[0] = 0;
            cur_win->NavRectRel[0] = ImRect();
            ImGui::NavInitWindow(cur_win, true);
          }
        }
        focus_content_pending_ = false;
      }

      switch (active_nav_) {
        case NavItem::kGraphics:
          DrawGraphicsTab();
          break;
        case NavItem::kShadow:
          DrawShadowTab();
          break;
        case NavItem::kAtmosphere:
          DrawAtmosphereTab();
          break;
        case NavItem::kControls:
          DrawControlsTab();
          break;
        case NavItem::kFixes:
          DrawFixesTab();
          break;
        case NavItem::kPreferences:
          DrawPreferencesTab();
          break;
        case NavItem::kSaveConfig:
          DrawSaveActionTab();
          break;
        case NavItem::kResume:
          DrawResumeActionTab(resume_requested);
          break;
        case NavItem::kQuitGame:
          DrawQuitActionTab(quit_requested);
          break;
        case NavItem::kCount:
          break;
      }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
  }
  ImGui::End();

  PopFontSafe(fonts.body);

  const bool nav_busy_after =
      ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  if (!resume_requested && !nav_busy_prev_frame_ && !nav_busy_before && !nav_busy_after &&
      ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
    if (active_nav_ == NavItem::kQuitGame || active_nav_ == NavItem::kSaveConfig) {
      SelectNavItem(last_settings_nav_);
    } else {
      resume_requested = true;
    }
  }
  nav_busy_prev_frame_ = nav_busy_after;

  if (quit_requested && on_quit_) {
    close_dispatched_ = true;
    on_quit_();
  } else if (resume_requested && on_resume_) {
    close_dispatched_ = true;
    on_resume_();
  }
}

void InGameMenuDialog::DrawGraphicsTab() {
  DrawTabPageHeader(ICON_SOLAR_MONITOR, "Graphics",
                    "Display scaling, frame rate, sync, upscaling, anti-aliasing, camera, and visual effects.");

  const bool dev_mode = rex::cvar::Query<bool>("majin_dev_mode");
  const bool is_vulkan = (rex::cvar::GetFlagByName("gpu_backend") == "vulkan");

  // Card 0: Quality Preset (Low / Medium / High / Ultra + Custom indicator)
  if (BeginCard("CardGraphicsPreset", "QUALITY PRESET", ICON_SOLAR_SLIDERS)) {
    const auto& fonts = GetUiFonts();
    const int active_preset = DetectActiveGraphicsPreset();

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 6.0f));
    PushFontSafe(fonts.semibold);

    for (int i = 0; i < static_cast<int>(IM_ARRAYSIZE(kGraphicsPresets)); ++i) {
      if (i > 0) ImGui::SameLine(0.0f, 8.0f);
      const auto& preset = kGraphicsPresets[i];
      const bool is_active = (i == active_preset);

      if (is_active) {
        ImGui::PushStyleColor(ImGuiCol_Button, kColMajinTintBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.427f, 0.655f, 0.071f, 0.30f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.427f, 0.655f, 0.071f, 0.38f));
        ImGui::PushStyleColor(ImGuiCol_Border, kColMajinTintBdr);
        ImGui::PushStyleColor(ImGuiCol_Text, kColMajinLight);
      } else {
        ImGui::PushStyleColor(ImGuiCol_Button, kColDarkControl);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.180f, 0.205f, 0.270f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.220f, 0.250f, 0.330f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_Border, kColDarkBorder);
        ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
      }

      ImGui::PushID(preset.id);
      if (ImGui::Button(preset.label, ImVec2(88.0f, 0.0f))) {
        ApplyGraphicsPreset(preset, is_vulkan, on_clear_caches_);
      }
      ImGui::PopID();

      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", preset.description);
      }
      ImGui::PopStyleColor(5);
    }

    PopFontSafe(fonts.semibold);
    ImGui::PopStyleVar(3);

    if (active_preset < 0) {
      ImGui::SameLine(0.0f, 12.0f);
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
      DrawPillBadge("Custom", kColAmberBg, kColAmberBdr, kColAmberText);
    }

    ImGui::Spacing();
    DrawHintText(active_preset >= 0
                     ? kGraphicsPresets[active_preset].description
                     : "Custom configuration - one or more quality settings differ from the built-in presets.");
  }
  EndCard();

  // Card 1: Display & Output (Render Scale, Frame Rate Limit, VSync, Dither, Window FPS)
  if (BeginCard("CardGraphicsDisplay", "DISPLAY & OUTPUT", ICON_SOLAR_MONITOR)) {
    // Render Scale (Vulkan live hot-reload; D3D12 deprecated / restart required)
    {
      int32_t current_scale = 1;
      if (!rex::cvar::GetFlagByName("resolution_scale").empty()) {
        current_scale = std::clamp(rex::cvar::Query<int32_t>("resolution_scale"), 1, 3);
      }
      const char* scale_labels[] = {
          "1x - 720p (Native)",
          "2x - 1440p",
          "3x - 4K",
      };
      int scale_idx = current_scale - 1;

      DrawControlLabel("Render Scale");
      if (!is_vulkan) {
        DrawVulkanOnlyBadge();
      }
      ImGui::BeginDisabled(!is_vulkan);
      ImGui::SetNextItemWidth(ControlWidth());
      if (ImGui::Combo("##RenderScale", &scale_idx, scale_labels, IM_ARRAYSIZE(scale_labels))) {
        const int32_t new_scale = scale_idx + 1;
        rex::cvar::SetFlagByName("resolution_scale", std::to_string(new_scale));
      }
      ImGui::EndDisabled();
      if (is_vulkan) {
        DrawHintText("Changes internal 3D rendering resolution live on Vulkan (brief pause while pipelines rebuild).");
      } else {
        DrawHintText("Live Render Scale requires Vulkan. DirectX 12 is deprecated (Dev Mode only) and requires restarting via the launcher.");
      }
    }

    ImGui::Spacing();

    // Frame Rate Limit (live hot-reload via guest vblank pacing + Vulkan hook)
    {
      const int32_t current_fps = GetEffectiveFpsLimit();
      const char* fps_labels_std[] = {
          "30 FPS (Native)",
          "60 FPS (Patched)",
      };
      const int32_t fps_values_std[] = {30, 60};
      const char* fps_labels_dev[] = {
          "30 FPS (Native)",
          "60 FPS (Patched)",
          "Uncapped (Experimental)",
      };
      const int32_t fps_values_dev[] = {30, 60, 0};

      const char* const* fps_labels = dev_mode ? fps_labels_dev : fps_labels_std;
      const int32_t* fps_values = dev_mode ? fps_values_dev : fps_values_std;
      const int fps_count = dev_mode ? IM_ARRAYSIZE(fps_values_dev) : IM_ARRAYSIZE(fps_values_std);

      int fps_idx = (current_fps == 0 && dev_mode) ? 2 : (current_fps > 30 ? 1 : 0);
      DrawControlLabel("Frame Rate Limit");
      if (current_fps == 0) {
        DrawExperimentalBadge();
      }
      ImGui::SetNextItemWidth(ControlWidth());
      if (ImGui::Combo("##FrameRateLimit", &fps_idx, fps_labels, fps_count)) {
        ApplyLiveFpsLimit(fps_values[fps_idx]);
      }
      if (current_fps == 0 && rex::cvar::Query<bool>("vsync")) {
        DrawHintText("Uncapped guest pacing active. Disable VSync (or launch with VSync off on Vulkan) to exceed your monitor's refresh rate.");
      } else {
        DrawHintText("Switches guest frame pacing live without restarting (30 FPS native or 60 FPS patched).");
      }
    }

    ImGui::Spacing();

    bool vsync = rex::cvar::Query<bool>("vsync");
    if (ImGui::Checkbox("VSync", &vsync)) {
      rex::cvar::SetFlagByName("vsync", vsync ? "true" : "false");
    }

    ImGui::Spacing();

    bool dither = rex::cvar::Query<bool>("present_dither");
    if (ImGui::Checkbox("Output Dithering", &dither)) {
      rex::cvar::SetFlagByName("present_dither", dither ? "true" : "false");
    }
    DrawHintText("Applies swapchain color dithering (present_dither). Disable to eliminate screen grain/noise.");

    ImGui::Spacing();
    bool show_fps = rex::cvar::Query<bool>("majin_window_fps");
    if (ImGui::Checkbox("FPS Overlay", &show_fps)) {
      rex::cvar::SetFlagByName("majin_window_fps", show_fps ? "true" : "false");
    }
    DrawHintText("Show a compact live FPS counter in the top-right corner of the game.");
  }
  EndCard();

  // Card 2: Upscaling & Anti-Aliasing
  if (BeginCard("CardGraphicsAA", "UPSCALING & ANTI-ALIASING", ICON_SOLAR_SLIDERS)) {
    // Upscaler (present_effect)
    const std::string current_upscaler = rex::cvar::GetFlagByName("present_effect");
    const char* upscaler_labels[] = {
        "Bilinear (Native)",
        "FSR 1.0",
        "Contrast Adaptive Sharpening (CAS)",
    };
    const char* upscaler_values[] = {
        "bilinear",
        "fsr",
        "cas",
    };

    int upscaler_idx = 0;
    for (int i = 0; i < IM_ARRAYSIZE(upscaler_values); ++i) {
      if (current_upscaler == upscaler_values[i]) {
        upscaler_idx = i;
        break;
      }
    }

    DrawControlLabel("Upscaler");
    ImGui::SetNextItemWidth(ControlWidth());
    if (ImGui::Combo("##PresentEffect", &upscaler_idx, upscaler_labels, IM_ARRAYSIZE(upscaler_labels))) {
      rex::cvar::SetFlagByName("present_effect", upscaler_values[upscaler_idx]);
    }

    // Sharpening controls based on active upscaler
    if (current_upscaler == "cas") {
      ImGui::Spacing();
      float cas_sharp = static_cast<float>(rex::cvar::Query<double>("present_cas_additional_sharpness"));
      DrawControlLabel("CAS Sharpness");
      ImGui::SetNextItemWidth(ControlWidth(360.0f));
      if (ImGui::SliderFloat("##CasSharpness", &cas_sharp, 0.0f, 1.0f, "%.2f")) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2f", cas_sharp);
        rex::cvar::SetFlagByName("present_cas_additional_sharpness", buf);
      }
      DrawHintText("Contrast Adaptive Sharpening intensity (0.00 = default, 1.00 = max).");
    } else if (current_upscaler == "fsr") {
      ImGui::Spacing();
      float fsr_reduction = static_cast<float>(rex::cvar::Query<double>("present_fsr_sharpness_reduction"));
      DrawControlLabel("FSR RCAS Sharpness Reduction");
      ImGui::SetNextItemWidth(ControlWidth(360.0f));
      if (ImGui::SliderFloat("##FsrSharpnessReduction", &fsr_reduction, 0.0f, 2.0f, "%.2f stops")) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2f", fsr_reduction);
        rex::cvar::SetFlagByName("present_fsr_sharpness_reduction", buf);
      }
      DrawHintText("0.00 = max sharpness; higher values reduce RCAS sharpening strength.");
    }

    ImGui::Spacing();

    // Anti-Aliasing (swap_post_effect)
    const std::string current_post = rex::cvar::GetFlagByName("swap_post_effect");
    const char* post_effect_labels_dev[] = {
        "Off (Native)",
        "FXAA 3.11 Default",
        "FXAA 3.11 Quality",
        "De-Dither",
        "De-Dither + FXAA Fast",
        "De-Dither + FXAA High",
        "De-Dither Debug Heatmap",
    };
    const char* post_effect_values_dev[] = {
        "none",
        "fxaa",
        "fxaa_extreme",
        "dedither",
        "dedither_fxaa",
        "dedither_fxaa_extreme",
        "dedither_debug",
    };
    const char* post_effect_labels_std[] = {
        "Off (Native)",
        "FXAA 3.11 Default",
        "FXAA 3.11 Quality",
        "De-Dither + FXAA Fast",
        "De-Dither + FXAA High",
    };
    const char* post_effect_values_std[] = {
        "none",
        "fxaa",
        "fxaa_extreme",
        "dedither_fxaa",
        "dedither_fxaa_extreme",
    };

    const char* const* post_effect_labels = dev_mode ? post_effect_labels_dev : post_effect_labels_std;
    const char* const* post_effect_values = dev_mode ? post_effect_values_dev : post_effect_values_std;
    const int post_effect_count = dev_mode ? IM_ARRAYSIZE(post_effect_values_dev) : IM_ARRAYSIZE(post_effect_values_std);

    int post_idx = dev_mode ? 4 : 3;  // Default fallback to dedither_fxaa
    for (int i = 0; i < post_effect_count; ++i) {
      if (current_post == post_effect_values[i]) {
        post_idx = i;
        break;
      }
    }

    DrawControlLabel("Anti-Aliasing");
    ImGui::SetNextItemWidth(ControlWidth());
    if (ImGui::Combo("##SwapPostEffect", &post_idx, post_effect_labels, post_effect_count)) {
      rex::cvar::SetFlagByName("swap_post_effect", post_effect_values[post_idx]);
    }

    const std::string active_post = rex::cvar::GetFlagByName("swap_post_effect");
    const bool uses_dedither = (active_post.rfind("dedither", 0) == 0);
    if (uses_dedither) {
      ImGui::Spacing();
      double current_strength = rex::cvar::Query<double>("swap_dedither_strength");
      float slider_strength = static_cast<float>(current_strength);
      DrawControlLabel("De-Dither Intensity");
      ImGui::SetNextItemWidth(ControlWidth(360.0f));
      if (ImGui::SliderFloat("##DeDitherStrength", &slider_strength, 0.0f, 1.0f, "%.2f")) {
        char str_buf[32];
        snprintf(str_buf, sizeof(str_buf), "%.2f", slider_strength);
        rex::cvar::SetFlagByName("swap_dedither_strength", str_buf);
      }
      DrawHintText("Controls foliage cross-blend strength (0.00 = off, 1.00 = max smoothing).");
    }

    ImGui::Spacing();
    {
      std::string cur_a2m = rex::cvar::GetFlagByName("majin_foliage_alpha_mode");
      if (cur_a2m.empty()) cur_a2m = "solid";
      static const char* kA2mLabels[] = {
          "Solid Cutout (0.50 - Zero Dither)",
          "Smooth Fade (Anti-Hole + Camera Fade)",
          "Lush Cutout (0.25 - Fuller)",
          "Original 360 (Bayer 4x4 Dithered)",
      };
      static const char* kA2mValues[] = {"solid", "smooth", "lush", "original"};
      int a2m_idx = 0;
      for (int i = 0; i < 4; ++i) {
        if (cur_a2m == kA2mValues[i]) {
          a2m_idx = i;
          break;
        }
      }
      DrawControlLabel("Foliage Alpha Cutout (Anti-Holes)");
      ImGui::SetNextItemWidth(ControlWidth());
      if (ImGui::Combo("##FoliageAlphaMode", &a2m_idx, kA2mLabels, 4)) {
        rex::cvar::SetFlagByName("majin_foliage_alpha_mode", kA2mValues[a2m_idx]);
      }
      DrawHintText("Overrides 360 Bayer 4x4 foliage/shadow dither & A2M holes. Smooth Fade keeps leaves solid (>=0.75) while preserving camera fade (hot-reload).");
    }
  }
  EndCard();

  // Card 2: Camera & World Visibility
  if (BeginCard("CardGraphicsVisuals", "CAMERA & WORLD", ICON_SOLAR_SLIDERS)) {
    // FOV
    float fov_scale = static_cast<float>(rex::cvar::Query<double>("majin_fov_scale"));
    DrawControlLabel("Field of View (FOV)");
    DrawExperimentalBadge();
    ImGui::SetNextItemWidth(ControlWidth(360.0f));
    if (ImGui::SliderFloat("##FovScale", &fov_scale, 0.80f, 1.50f, "%.2fx")) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", fov_scale);
      rex::cvar::SetFlagByName("majin_fov_scale", buf);
    }
    DrawHintText("A wider FOV may cause parts of the environment to remain unrendered or appear missing (default: 1.00x).");

    ImGui::Spacing();

    // Draw Distance
    float draw_distance_scale =
        static_cast<float>(rex::cvar::Query<double>("majin_draw_distance_scale"));
    DrawControlLabel("Draw Distance");
    ImGui::SetNextItemWidth(ControlWidth(360.0f));
    if (ImGui::SliderFloat("##DrawDistanceScale", &draw_distance_scale, 0.50f, 3.00f, "%.2fx")) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", draw_distance_scale);
      rex::cvar::SetFlagByName("majin_draw_distance_scale", buf);
    }
    DrawHintText("Scales far clip planes and object draw distance (default: 1.00x).");
  }
  EndCard();

  // Card 3: Visual Effects
  if (BeginCard("CardGraphicsPost", "VISUAL EFFECTS", ICON_SOLAR_ATMOSPHERE)) {
    // Depth of Field Intensity & Mode
    float dof_intensity = static_cast<float>(rex::cvar::Query<double>("majin_dof"));
    DrawControlLabel("Depth of Field");
    ImGui::SetNextItemWidth(ControlWidth(360.0f));
    const char* dof_fmt = (dof_intensity <= 0.001f) ? "Off" : "%.2f";
    if (ImGui::SliderFloat("##DofIntensity", &dof_intensity, 0.0f, 2.0f, dof_fmt)) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", dof_intensity);
      rex::cvar::SetFlagByName("majin_dof", buf);
    }
    if (!rex::cvar::GetFlagByName("majin_dof_mode").empty()) {
      ImGui::Spacing();
      std::string cur_dof_mode = rex::cvar::Query<std::string>("majin_dof_mode");
      int dof_mode_idx = (cur_dof_mode == "native") ? 1 : 0;
      const char* dof_mode_labels[] = {"Optical Bokeh", "Native (Original 360)"};
      DrawControlLabel("Depth of Field Style");
      ImGui::SetNextItemWidth(ControlWidth(360.0f));
      if (ImGui::Combo("##DofMode", &dof_mode_idx, dof_mode_labels, IM_ARRAYSIZE(dof_mode_labels))) {
        rex::cvar::SetFlagByName("majin_dof_mode", dof_mode_idx == 1 ? "native" : "bokeh");
      }
    }
    DrawHintText("Controls optical lens blur intensity (0.00 = Off, 0.40 = default, 2.00 = strong bokeh). Optical Bokeh removes black dither dots and foreground halos.");

    ImGui::Spacing();

    // Bloom Intensity
    float bloom_intensity = static_cast<float>(rex::cvar::Query<double>("majin_bloom"));
    DrawControlLabel("Bloom Intensity");
    ImGui::SetNextItemWidth(ControlWidth(360.0f));
    const char* bloom_fmt = (bloom_intensity <= 0.001f) ? "Off" : "%.2f";
    if (ImGui::SliderFloat("##BloomIntensity", &bloom_intensity, 0.0f, 2.0f, bloom_fmt)) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", bloom_intensity);
      rex::cvar::SetFlagByName("majin_bloom", buf);
    }
    DrawHintText("Controls glare and specular light intensity (0.00 = disabled, 0.80 = default, 2.00 = 2x glow).");

    ImGui::Spacing();

    // Fog Intensity
    float fog_intensity = static_cast<float>(rex::cvar::Query<double>("majin_fog"));
    DrawControlLabel("Fog Intensity");
    ImGui::SetNextItemWidth(ControlWidth(360.0f));
    const char* fog_fmt = (fog_intensity <= 0.001f) ? "Off" : "%.2f";
    if (ImGui::SliderFloat("##FogIntensity", &fog_intensity, 0.0f, 1.0f, fog_fmt)) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", fog_intensity);
      rex::cvar::SetFlagByName("majin_fog", buf);
    }
    DrawHintText("Controls scene fog density and distance (0.00 = Off, 0.80 = default, 1.00 = original).");

    ImGui::Spacing();

    // Pause Background
    bool pause_distortion = rex::cvar::Query<bool>("majin_pause_distortion");
    if (ImGui::Checkbox("Pause Background Effect", &pause_distortion)) {
      rex::cvar::SetFlagByName("majin_pause_distortion", pause_distortion ? "true" : "false");
    }
  }
  EndCard();
}

void InGameMenuDialog::DrawShadowTab() {
  const std::string active_backend = rex::cvar::GetFlagByName("gpu_backend");
  const bool is_vulkan = (active_backend == "vulkan");

  DrawTabPageHeader(ICON_SOLAR_SHADOW, "Shadow",
                    "Dynamic shadow map resolution, sub-texel PCF filtering, stability, and depth bias.");

  // Card 1: Shadow Quality
  if (BeginCard("CardShadowQuality", "SHADOW QUALITY", ICON_SOLAR_SHADOW)) {
    const int32_t current_shadow_scale = rex::cvar::Query<int32_t>("majin_shadow_scale");
    const char* shadow_scale_labels[] = {
        "1x - Native",
        "2x - Enhanced",
        "4x - Ultra Clean",
    };
    const int shadow_scale_values[] = {1, 2, 4};

    int shadow_idx = 0;
    if (current_shadow_scale >= 4) {
      shadow_idx = 2;
    } else if (current_shadow_scale >= 2) {
      shadow_idx = 1;
    } else {
      shadow_idx = 0;
    }

    DrawControlLabel("Shadow Resolution Scale");
    ImGui::SetNextItemWidth(ControlWidth(330.0f));
    if (ImGui::Combo("##MajinShadowScale", &shadow_idx, shadow_scale_labels, IM_ARRAYSIZE(shadow_scale_labels))) {
      const int new_val = shadow_scale_values[shadow_idx];
      rex::cvar::SetFlagByName("majin_shadow_scale", std::to_string(new_val));
      if (on_clear_caches_) {
        on_clear_caches_();
      }
    }
    ImGui::SameLine();
    if (DrawDefaultResetButton("DefShadowScale", shadow_idx == 1, "Reset to default (2x - Enhanced)")) {
      rex::cvar::SetFlagByName("majin_shadow_scale", "2");
      if (on_clear_caches_) {
        on_clear_caches_();
      }
    }
    DrawHintText("Scales shadow map resolution dynamically (1x = native 360, 2x = enhanced, 4x = ultra clean).");
  }
  EndCard();

  // Card 2: Shadow Filtering & Stability
  if (BeginCard("CardShadowStability", "SHADOW FILTERING & STABILITY", ICON_SOLAR_SLIDERS)) {
    {
      ImGui::BeginDisabled(!is_vulkan);
      std::string cur_pcf = rex::cvar::GetFlagByName("majin_shadow_pcf_mode");
      if (cur_pcf.empty()) cur_pcf = "soft";
      static const char* kPcfLabels[] = {
          "4x4 Cubic PCF (Smooth, Zero Striping)",
          "2x2 Bilinear PCF (Sharp, Smooth Sun Motion)",
          "6x6 Tent PCF (Ultra Soft Penumbra)",
          "Original 360 (1-Tap Binary)",
      };
      static const char* kPcfValues[] = {"soft", "bilinear", "ultra", "original"};
      int pcf_idx = 0;
      for (int i = 0; i < 4; ++i) {
        if (cur_pcf == kPcfValues[i]) {
          pcf_idx = i;
          break;
        }
      }
      DrawControlLabel("Shadow Filtering (PCF)");
      if (!is_vulkan) {
        DrawVulkanOnlyBadge();
      }
      ImGui::SetNextItemWidth(ControlWidth(330.0f));
      if (ImGui::Combo("##ShadowPcfMode", &pcf_idx, kPcfLabels, 4)) {
        rex::cvar::SetFlagByName("majin_shadow_pcf_mode", kPcfValues[pcf_idx]);
      }
      ImGui::SameLine();
      if (DrawDefaultResetButton("DefShadowPcf", pcf_idx == 0, "Reset to default (4x4 Cubic PCF)")) {
        rex::cvar::SetFlagByName("majin_shadow_pcf_mode", "soft");
      }
      DrawHintText("Sub-texel shadow filtering in KbPreZSSSM* shaders. Eliminates stone-wall striping and makes sunlight move smoothly at 60 FPS (hot-reload).");

      ImGui::Spacing();

      bool rpb_enabled = true;
      if (!rex::cvar::GetFlagByName("majin_shadow_receiver_bias").empty()) {
        rpb_enabled = rex::cvar::Query<bool>("majin_shadow_receiver_bias");
      }
      if (ImGui::Checkbox("Receiver Plane Depth Bias (Anti-Striping)", &rpb_enabled)) {
        rex::cvar::SetFlagByName("majin_shadow_receiver_bias", rpb_enabled ? "true" : "false");
      }
      ImGui::SameLine(0.0f, 10.0f);
      if (DrawDefaultResetButton("DefShadowRpb", rpb_enabled, "Reset to default (On)")) {
        rex::cvar::SetFlagByName("majin_shadow_receiver_bias", "true");
      }
      DrawHintText("Computes per-texel tangent-plane depth slope in PCF to remove grazing stone-wall stripes without Peter-Panning (hot-reload).");

      ImGui::Spacing();

      bool two_sided_shadows = false;
      if (!rex::cvar::GetFlagByName("majin_shadow_two_sided").empty()) {
        two_sided_shadows = rex::cvar::Query<bool>("majin_shadow_two_sided");
      }
      if (ImGui::Checkbox("Two-Sided Shadow Casters (Experimental)", &two_sided_shadows)) {
        rex::cvar::SetFlagByName("majin_shadow_two_sided", two_sided_shadows ? "true" : "false");
      }
      ImGui::SameLine(0.0f, 10.0f);
      if (DrawDefaultResetButton("DefShadowTwoSided", !two_sided_shadows, "Reset to default (Off)")) {
        rex::cvar::SetFlagByName("majin_shadow_two_sided", "false");
      }
      DrawHintText("Default Off (native 360 front-face culling): prevents extra polygonal shadows on stone walls and ground. Enabling seals hollow rock bases at the cost of single-sided shell artifacts (hot-reload).");
      ImGui::EndDisabled();
    }

    ImGui::Spacing();

    // Cascade Texel Snapping (CPU/PPC - works on Vulkan & D3D12)
    {
      bool texel_snap = true;
      if (!rex::cvar::GetFlagByName("majin_shadow_texel_snap").empty()) {
        texel_snap = rex::cvar::Query<bool>("majin_shadow_texel_snap");
      }
      if (ImGui::Checkbox("Cascade Texel Snapping (Anti-Shimmer)", &texel_snap)) {
        rex::cvar::SetFlagByName("majin_shadow_texel_snap", texel_snap ? "true" : "false");
      }
      ImGui::SameLine(0.0f, 10.0f);
      if (DrawDefaultResetButton("DefShadowTexelSnap", texel_snap, "Reset to default (On)")) {
        rex::cvar::SetFlagByName("majin_shadow_texel_snap", "true");
      }
      DrawHintText("Snaps orthographic shadow cascade bounds to shadow-map texel increments so edges stay stable during camera movement (hot-reload).");
    }

    ImGui::Spacing();

    // Screen-Space Shadow Blur (SSSM) Integration
    {
      std::string cur_sssm = rex::cvar::GetFlagByName("majin_shadow_sssm_mode");
      if (cur_sssm.empty()) cur_sssm = "auto";
      static const char* kSssmLabels[] = {
          "Auto (Off for 4x4/6x6 PCF, 0.5x for 2x2, Full for Original)",
          "Original (Full SSSM Blur)",
          "Subtle (0.5x SSSM Blur)",
          "Off (Pure 3D Shadow Map / PCF)",
      };
      static const char* kSssmValues[] = {"auto", "original", "subtle", "off"};
      int sssm_idx = 0;
      for (int i = 0; i < 4; ++i) {
        if (cur_sssm == kSssmValues[i]) {
          sssm_idx = i;
          break;
        }
      }
      DrawControlLabel("Screen-Space Shadow Blur (SSSM)");
      ImGui::SetNextItemWidth(ControlWidth(330.0f));
      if (ImGui::Combo("##ShadowSssmMode", &sssm_idx, kSssmLabels, 4)) {
        rex::cvar::SetFlagByName("majin_shadow_sssm_mode", kSssmValues[sssm_idx]);
      }
      ImGui::SameLine();
      if (DrawDefaultResetButton("DefShadowSssm", sssm_idx == 0, "Reset to default (Auto)")) {
        rex::cvar::SetFlagByName("majin_shadow_sssm_mode", "auto");
      }
      DrawHintText("Coordinates screen-space shadow blur with 3D PCF so flat floors and steep walls share uniform shadow softness (hot-reload).");
    }
  }
  EndCard();

  // Card 3: Shadow Depth Bias
  if (BeginCard("CardShadowBias", "SHADOW DEPTH BIAS", ICON_SOLAR_SLIDERS)) {
    if (!is_vulkan) {
      DrawPillBadge("Off - Vulkan Only", kColAmberBg, kColAmberBdr, kColAmberText);
      DrawHintText("Shadow Depth Bias is Off on DirectX 12. Switch Render Path to Vulkan in the launcher to adjust these settings.");
      ImGui::Spacing();
    }

    ImGui::BeginDisabled(!is_vulkan);

    // Shadow Slope-Scaled Depth Bias
    double current_slope_bias = 0.00;
    const std::string slope_bias_str = rex::cvar::GetFlagByName("majin_shadow_slope_bias");
    if (!slope_bias_str.empty()) {
      current_slope_bias = rex::cvar::Query<double>("majin_shadow_slope_bias");
    }
    float slope_val = is_vulkan ? static_cast<float>(current_slope_bias) : 0.0f;
    DrawControlLabel("Shadow Slope-Scaled Depth Bias");
    ImGui::SetNextItemWidth(ControlWidth(260.0f));
    if (ImGui::SliderFloat("##ShadowSlopeBias", &slope_val, -2.0f, 3.0f, is_vulkan ? "%.2f" : "Off")) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", slope_val);
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("-0.05##SlopeMinus")) {
      slope_val = std::max(-2.0f, slope_val - 0.05f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", slope_val);
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("+0.05##SlopePlus")) {
      slope_val = std::min(3.0f, slope_val + 0.05f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.2f", slope_val);
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", buf);
    }
    ImGui::SameLine();
    if (DrawDefaultResetButton("DefShadowSlopeBias", std::abs(slope_val) < 0.005f, "Reset to default (0.00)")) {
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", "0.00");
    }
    DrawHintText("Signed slope bias for shadow passes (default: 0.00). With Two-Sided Off, positive bias is isolated to static world geometry so characters and foliage stay clean.");

    ImGui::Spacing();

    // Shadow Constant Depth Bias
    double current_const_bias = 0.000;
    const std::string const_bias_str = rex::cvar::GetFlagByName("majin_shadow_constant_bias");
    if (!const_bias_str.empty()) {
      current_const_bias = rex::cvar::Query<double>("majin_shadow_constant_bias");
    }
    float const_val = is_vulkan ? static_cast<float>(current_const_bias) : 0.0f;
    DrawControlLabel("Shadow Constant Depth Bias");
    ImGui::SetNextItemWidth(ControlWidth(260.0f));
    if (ImGui::SliderFloat("##ShadowConstBias", &const_val, -0.050f, 0.050f, is_vulkan ? "%.3f" : "Off")) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", const_val);
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("-0.001##ConstMinus")) {
      const_val = std::max(-0.050f, const_val - 0.001f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", const_val);
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("+0.001##ConstPlus")) {
      const_val = std::min(0.050f, const_val + 0.001f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", const_val);
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", buf);
    }
    ImGui::SameLine();
    if (DrawDefaultResetButton("DefShadowConstBias", std::abs(const_val) < 0.0005f, "Reset to default (0.000)")) {
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", "0.000");
    }
    DrawHintText("Fine signed constant offset added to shadow depth passes (default: 0.000; isolated to static world geometry when positive with Two-Sided Off).");

    ImGui::Spacing();

    // Shadow Depth Bias Clamp
    double current_bias_clamp = 0.000;
    const std::string bias_clamp_str = rex::cvar::GetFlagByName("majin_shadow_bias_clamp");
    if (!bias_clamp_str.empty()) {
      current_bias_clamp = rex::cvar::Query<double>("majin_shadow_bias_clamp");
    }
    float clamp_val = is_vulkan ? static_cast<float>(current_bias_clamp) : 0.0f;
    DrawControlLabel("Shadow Depth Bias Clamp");
    ImGui::SetNextItemWidth(ControlWidth(260.0f));
    if (ImGui::SliderFloat("##ShadowBiasClamp", &clamp_val, 0.000f, 0.020f, is_vulkan ? "%.3f" : "Off")) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", clamp_val);
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("-0.001##ClampMinus")) {
      clamp_val = std::max(0.000f, clamp_val - 0.001f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", clamp_val);
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", buf);
    }
    ImGui::SameLine();
    if (ImGui::Button("+0.001##ClampPlus")) {
      clamp_val = std::min(0.020f, clamp_val + 0.001f);
      char buf[32];
      snprintf(buf, sizeof(buf), "%.3f", clamp_val);
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", buf);
    }
    ImGui::SameLine();
    if (DrawDefaultResetButton("DefShadowBiasClamp", std::abs(clamp_val) < 0.0005f, "Reset to default (0.000)")) {
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", "0.000");
    }
    DrawHintText("Caps maximum slope bias magnitude on silhouette edges; sign automatically matches bias sign (default: 0.000).");

    ImGui::Spacing();

    // Shadow Bias Preset Buttons
    if (ImGui::Button("Zero Bias (Default)", ImVec2(158.0f, 30.0f))) {
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", "0.00");
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", "0.000");
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", "0.000");
    }
    ImGui::SameLine();
    if (ImGui::Button("Positive (+0.30)", ImVec2(138.0f, 30.0f))) {
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", "0.30");
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", "0.000");
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", "0.002");
    }
    ImGui::SameLine();
    if (ImGui::Button("Reversed-Z (-0.30)", ImVec2(154.0f, 30.0f))) {
      rex::cvar::SetFlagByName("majin_shadow_slope_bias", "-0.30");
      rex::cvar::SetFlagByName("majin_shadow_constant_bias", "0.000");
      rex::cvar::SetFlagByName("majin_shadow_bias_clamp", "0.002");
    }

    ImGui::EndDisabled();
  }
  EndCard();
}

void InGameMenuDialog::DrawAtmosphereTab() {
  DrawTabPageHeader(ICON_SOLAR_ATMOSPHERE, "Atmosphere",
                    "Player-attached atmospheric particle emitters and volumetric sun-ray screen filters.");

  // Card 1: Player-Attached Ambient VFX
  if (BeginCard("CardAtmoTepeuVfx", "PLAYER-ATTACHED AMBIENT VFX", ICON_SOLAR_ATMOSPHERE)) {
    bool tepeu_ambient_vfx = true;
    if (!rex::cvar::GetFlagByName("majin_tepeu_ambient_vfx").empty()) {
      tepeu_ambient_vfx = rex::cvar::Query<bool>("majin_tepeu_ambient_vfx");
    }
    if (ImGui::Checkbox("Ambient Dust & Smoke Around Tepeu", &tepeu_ambient_vfx)) {
      rex::cvar::SetFlagByName("majin_tepeu_ambient_vfx", tepeu_ambient_vfx ? "true" : "false");
    }
    DrawHintText(
        "Toggles area-specific dust, smoke, ash, embers, and heat-haze particle emitters attached "
        "to Tepeu (Areas 1, 3, 4 & 5). Area 2 rain and wet-surface effects remain unaffected (hot-reload).");
  }
  EndCard();

  // Card 2: Volumetric Screen-Space Light
  if (BeginCard("CardAtmoTyndall", "VOLUMETRIC SCREEN-SPACE LIGHT", ICON_SOLAR_SHADOW)) {
    bool tyndall_enabled = true;
    if (!rex::cvar::GetFlagByName("majin_tyndall").empty()) {
      tyndall_enabled = rex::cvar::Query<bool>("majin_tyndall");
    }
    if (ImGui::Checkbox("Sun God-Rays (Tyndall360)", &tyndall_enabled)) {
      rex::cvar::SetFlagByName("majin_tyndall", tyndall_enabled ? "true" : "false");
    }
    DrawHintText(
        "Toggles the full-screen additive volumetric sun-ray haze filter (filterTyndall360) "
        "that sweeps across the screen as the camera turns toward the sun (hot-reload).");
  }
  EndCard();
}

void InGameMenuDialog::DrawDeviceLayoutCard(bool mnk_enabled) {
  const ImTextureID atlas_tex = PromptsAtlasTextureId();
  const auto& fonts = GetUiFonts();

  auto draw_icon_at = [&](ImDrawList* dl, InputPromptIcon icon, const ImVec2& pos, float sz) {
    if (!atlas_tex) return;
    const InputPromptUv uv = GetInputPromptUv(icon);
    dl->AddImage(atlas_tex, pos, ImVec2(pos.x + sz, pos.y + sz), uv.uv0, uv.uv1);
  };

  auto draw_prompt_row_right = [&](const char* label, InputPromptIcon icon, float icon_sz = 29.0f) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float row_h = std::max(icon_sz, ImGui::GetTextLineHeight()) + 4.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, row_h));
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float icon_x = pos.x + avail_w - icon_sz;
    const float icon_y = pos.y + (row_h - icon_sz) * 0.5f;
    draw_icon_at(dl, icon, ImVec2(icon_x, icon_y), icon_sz);

    const ImVec2 text_sz = ImGui::CalcTextSize(label);
    const float text_x = std::max(pos.x, icon_x - 7.0f - text_sz.x);
    const float text_y = pos.y + (row_h - text_sz.y) * 0.5f;
    dl->AddText(ImVec2(text_x, text_y), ImGui::GetColorU32(kColTextPrimary), label);
  };

  auto draw_prompt_row_left = [&](InputPromptIcon icon, const char* label, float icon_sz = 29.0f) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float row_h = std::max(icon_sz, ImGui::GetTextLineHeight()) + 4.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, row_h));
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float icon_y = pos.y + (row_h - icon_sz) * 0.5f;
    draw_icon_at(dl, icon, ImVec2(pos.x, icon_y), icon_sz);

    const ImVec2 text_sz = ImGui::CalcTextSize(label);
    const float text_x = pos.x + icon_sz + 7.0f;
    const float text_y = pos.y + (row_h - text_sz.y) * 0.5f;
    dl->AddText(ImVec2(text_x, text_y), ImGui::GetColorU32(kColTextPrimary), label);
  };

  auto draw_pill_item = [&](const char* label,
                            std::initializer_list<InputPromptIcon> icons,
                            const char* prefix = nullptr,
                            bool icons_on_left = false,
                            float icon_sz = 27.0f,
                            const char* icon_sep = nullptr) {
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float pill_h = 38.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, pill_h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p_max(pos.x + avail_w, pos.y + pill_h);

    dl->AddRectFilled(pos, p_max, ImGui::GetColorU32(ImVec4(0.137f, 0.153f, 0.204f, 0.72f)), 8.0f);
    dl->AddRect(pos, p_max, ImGui::GetColorU32(ImVec4(0.196f, 0.220f, 0.290f, 0.45f)), 8.0f, 0, 1.0f);

    const float pad_x = 10.0f;
    const float icon_gap = 2.0f;
    const bool has_sep = icon_sep && icon_sep[0] != '\0';
    float sep_w = 0.0f;
    float sep_h = 0.0f;
    if (has_sep) {
      PushFontSafe(fonts.caption);
      const ImVec2 ssz = ImGui::CalcTextSize(icon_sep);
      sep_w = ssz.x + 6.0f;
      sep_h = ssz.y;
      PopFontSafe(fonts.caption);
    }
    const ImVec2 label_sz = ImGui::CalcTextSize(label);
    const float label_y = pos.y + (pill_h - label_sz.y) * 0.5f;
    const float icon_y = pos.y + (pill_h - icon_sz) * 0.5f;

    auto draw_icon_sequence = [&](float start_x) -> float {
      float cur_x = start_x;
      size_t idx = 0;
      for (InputPromptIcon ic : icons) {
        if (idx > 0) {
          if (has_sep) {
            PushFontSafe(fonts.caption);
            dl->AddText(ImVec2(cur_x + 3.0f, pos.y + (pill_h - sep_h) * 0.5f),
                        ImGui::GetColorU32(kColTextMuted), icon_sep);
            PopFontSafe(fonts.caption);
            cur_x += sep_w;
          } else {
            cur_x += icon_gap;
          }
        }
        draw_icon_at(dl, ic, ImVec2(cur_x, icon_y), icon_sz);
        cur_x += icon_sz;
        ++idx;
      }
      return cur_x;
    };

    if (icons_on_left) {
      const float end_x = draw_icon_sequence(pos.x + pad_x);
      dl->AddText(ImVec2(end_x + 7.0f, label_y), ImGui::GetColorU32(kColTextPrimary), label);
    } else {
      dl->AddText(ImVec2(pos.x + pad_x, label_y), ImGui::GetColorU32(kColTextPrimary), label);
      const float total_icons_w =
          icons.size() > 0
              ? (static_cast<float>(icons.size()) * icon_sz +
                 static_cast<float>(icons.size() - 1) * (has_sep ? sep_w : icon_gap))
              : 0.0f;
      float cur_x = p_max.x - pad_x - total_icons_w;
      if (prefix && prefix[0] != '\0') {
        PushFontSafe(fonts.caption);
        const ImVec2 pref_sz = ImGui::CalcTextSize(prefix);
        const float pref_y = pos.y + (pill_h - pref_sz.y) * 0.5f;
        dl->AddText(ImVec2(cur_x - pref_sz.x - 5.0f, pref_y), ImGui::GetColorU32(kColTextMuted), prefix);
        PopFontSafe(fonts.caption);
      }
      draw_icon_sequence(cur_x);
    }
  };

  InitLayoutStyleOnce();

  const bool use_ps = g_overlay_state.use_playstation_layout;
  const char* card_title =
      mnk_enabled ? "KEYBOARD & MOUSE LAYOUT"
                  : (use_ps ? "PLAYSTATION LAYOUT" : "XBOX LAYOUT");
  if (BeginCard("CardControlsLayout", card_title, ICON_SOLAR_GAMEPAD,
                "Input prompts by Kenney.nl (CC0)")) {
    if (!mnk_enabled) {
      // Compact Xbox / PlayStation prompt style selector
      {
        PushFontSafe(fonts.caption);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 0.0f));

        auto draw_style_btn = [&](const char* lbl, bool selected) -> bool {
          if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, kColMajinTintBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.427f, 0.655f, 0.071f, 0.30f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.427f, 0.655f, 0.071f, 0.38f));
            ImGui::PushStyleColor(ImGuiCol_Border, kColMajinTintBdr);
            ImGui::PushStyleColor(ImGuiCol_Text, kColMajinLight);
          } else {
            ImGui::PushStyleColor(ImGuiCol_Button, kColDarkControl);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.180f, 0.205f, 0.270f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.220f, 0.250f, 0.330f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_Border, kColDarkBorder);
            ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
          }
          const bool clicked = ImGui::Button(lbl);
          ImGui::PopStyleColor(5);
          return clicked;
        };

        if (draw_style_btn("Xbox##LayoutXbox", !use_ps)) {
          g_overlay_state.use_playstation_layout = false;
          SyncActiveTexturePackFromControls(IsHdButtonPromptsEnabled(), mnk_enabled, false);
        }
        ImGui::SameLine();
        if (draw_style_btn("PlayStation##LayoutPS", use_ps)) {
          g_overlay_state.use_playstation_layout = true;
          SyncActiveTexturePackFromControls(IsHdButtonPromptsEnabled(), mnk_enabled, true);
        }

        ImGui::PopStyleVar(3);
        PopFontSafe(fonts.caption);
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
      }

      struct GamepadPromptSet {
        InputPromptIcon controller;
        InputPromptIcon face_down;
        InputPromptIcon face_right;
        InputPromptIcon face_left;
        InputPromptIcon face_up;
        InputPromptIcon lb;
        InputPromptIcon rb;
        InputPromptIcon lt;
        InputPromptIcon rt;
        InputPromptIcon stick_l;
        InputPromptIcon stick_r;
        InputPromptIcon dpad;
        InputPromptIcon back;
        InputPromptIcon start;
      };

      const GamepadPromptSet ps =
          g_overlay_state.use_playstation_layout
              ? GamepadPromptSet{
                    InputPromptIcon::kPsController, InputPromptIcon::kPsCross,
                    InputPromptIcon::kPsCircle,     InputPromptIcon::kPsSquare,
                    InputPromptIcon::kPsTriangle,   InputPromptIcon::kPsL1,
                    InputPromptIcon::kPsR1,         InputPromptIcon::kPsL2,
                    InputPromptIcon::kPsR2,         InputPromptIcon::kPsStickL,
                    InputPromptIcon::kPsStickR,     InputPromptIcon::kPsDpad,
                    InputPromptIcon::kPsShare,      InputPromptIcon::kPsOptions,
                }
              : GamepadPromptSet{
                    InputPromptIcon::kXboxController, InputPromptIcon::kXboxA,
                    InputPromptIcon::kXboxB,          InputPromptIcon::kXboxX,
                    InputPromptIcon::kXboxY,          InputPromptIcon::kXboxLB,
                    InputPromptIcon::kXboxRB,         InputPromptIcon::kXboxLT,
                    InputPromptIcon::kXboxRT,         InputPromptIcon::kXboxStickL,
                    InputPromptIcon::kXboxStickR,     InputPromptIcon::kXboxDpad,
                    InputPromptIcon::kXboxView,       InputPromptIcon::kXboxMenu,
                };

      // Top schematic box: Left inputs | Controller Silhouette | Right inputs
      const float card_inner_w = std::max(64.0f, ImGui::GetContentRegionAvail().x - 16.0f);
      ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.137f, 0.153f, 0.204f, 0.45f));
      ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.196f, 0.220f, 0.290f, 0.55f));
      ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
      if (ImGui::BeginChild("GamepadSchematicBox", ImVec2(card_inner_w, 0.0f),
                            ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                                ImGuiChildFlags_AlwaysUseWindowPadding,
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav)) {
        if (ImGui::BeginTable("GamepadSchematicTbl", 3, ImGuiTableFlags_SizingStretchProp)) {
          ImGui::TableSetupColumn("Left", ImGuiTableColumnFlags_WidthStretch, 1.0f);
          ImGui::TableSetupColumn("Center", ImGuiTableColumnFlags_WidthFixed, 144.0f);
          ImGui::TableSetupColumn("Right", ImGuiTableColumnFlags_WidthStretch, 1.0f);
          ImGui::TableNextRow();

          // Left column
          ImGui::TableSetColumnIndex(0);
          draw_prompt_row_right("Crouch", ps.lt);
          draw_prompt_row_right("Throw Mode", ps.lb);
          draw_prompt_row_right("Move", ps.stick_l);
          draw_prompt_row_right("Navigate", ps.dpad);

          // Center column: Controller silhouette + Back/Map & Start/Pause pills
          ImGui::TableSetColumnIndex(1);
          {
            const float col_w = ImGui::GetContentRegionAvail().x;
            constexpr float kCtrlSz = 102.0f;
            const ImVec2 cpos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(col_w, kCtrlSz));
            draw_icon_at(ImGui::GetWindowDrawList(), ps.controller,
                         ImVec2(cpos.x + (col_w - kCtrlSz) * 0.5f, cpos.y), kCtrlSz);

            // Compact Back (Map) & Start (Pause) strip underneath
            const ImVec2 bpos = ImGui::GetCursorScreenPos();
            constexpr float kPillH = 24.0f;
            ImGui::Dummy(ImVec2(col_w, kPillH));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            PushFontSafe(fonts.caption);
            const float half_w = (col_w - 6.0f) * 0.5f;
            auto draw_mini_pill = [&](float x, InputPromptIcon ic, const char* txt) {
              const ImVec2 p0(x, bpos.y);
              const ImVec2 p1(x + half_w, bpos.y + kPillH);
              dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImVec4(0.059f, 0.067f, 0.090f, 0.78f)), 5.0f);
              dl->AddRect(p0, p1, ImGui::GetColorU32(ImVec4(0.196f, 0.220f, 0.290f, 0.55f)), 5.0f, 0, 1.0f);
              constexpr float kMiniIcon = 18.0f;
              const ImVec2 tsz = ImGui::CalcTextSize(txt);
              const float content_w = kMiniIcon + 4.0f + tsz.x;
              const float start_x = x + (half_w - content_w) * 0.5f;
              draw_icon_at(dl, ic, ImVec2(start_x, bpos.y + (kPillH - kMiniIcon) * 0.5f), kMiniIcon);
              dl->AddText(ImVec2(start_x + kMiniIcon + 4.0f, bpos.y + (kPillH - tsz.y) * 0.5f),
                          ImGui::GetColorU32(kColTextPrimary), txt);
            };
            draw_mini_pill(bpos.x, ps.back, "Map");
            draw_mini_pill(bpos.x + half_w + 6.0f, ps.start, "Pause");
            PopFontSafe(fonts.caption);
          }

          // Right column
          ImGui::TableSetColumnIndex(2);
          draw_prompt_row_left(ps.rt, "Command Partner");
          draw_prompt_row_left(ps.rb, "Special Ability");
          draw_prompt_row_left(ps.stick_r, "Camera");
          draw_prompt_row_left(ps.face_right, "Hold: Run / Dash");

          ImGui::EndTable();
        }
      }
      ImGui::EndChild();
      ImGui::PopStyleVar(2);
      ImGui::PopStyleColor(2);

      ImGui::Dummy(ImVec2(0.0f, 6.0f));

      // Face buttons 2x2 grid
      if (ImGui::BeginTable("GamepadFaceBtns", 2, ImGuiTableFlags_SizingStretchSame,
                            ImVec2(card_inner_w, 0.0f))) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Jump / Confirm", {ps.face_down}, nullptr, true, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Interact / Back", {ps.face_right}, nullptr, true, 27.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Attack", {ps.face_left}, nullptr, true, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Roll / Evade", {ps.face_up}, nullptr, true, 27.0f);
        ImGui::EndTable();
      }

      ImGui::Dummy(ImVec2(0.0f, 4.0f));

      // Bottom shortcut strip
      if (ImGui::BeginTable("GamepadShortcuts", 2, ImGuiTableFlags_SizingStretchSame,
                            ImVec2(card_inner_w, 0.0f))) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Hold: Fast-Forward", {ps.back}, nullptr, true, 22.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Hold: Overlay", {ps.back, ps.start}, nullptr, true, 22.0f, "+");
        ImGui::EndTable();
      }
    } else {
      // Keyboard & Mouse Layout
      const float card_inner_w = std::max(64.0f, ImGui::GetContentRegionAvail().x - 16.0f);
      auto draw_section_label = [&](const char* title) {
        PushFontSafe(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
        PopFontSafe(fonts.caption);
      };

      draw_section_label("MOVEMENT & CAMERA");
      if (ImGui::BeginTable("KbmMoveTbl", 2, ImGuiTableFlags_SizingStretchSame,
                            ImVec2(card_inner_w, 0.0f))) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Move",
                       {InputPromptIcon::kKeyW, InputPromptIcon::kKeyA, InputPromptIcon::kKeyS,
                        InputPromptIcon::kKeyD},
                       nullptr, false, 22.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Camera", {InputPromptIcon::kMouseMove}, nullptr, false, 27.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Jump / Confirm", {InputPromptIcon::kKeySpace}, nullptr, false, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Run / Dash", {InputPromptIcon::kKeyShift}, "Hold", false, 27.0f);
        ImGui::EndTable();
      }

      ImGui::Dummy(ImVec2(0.0f, 4.0f));
      draw_section_label("COMBAT & PARTNER");
      if (ImGui::BeginTable("KbmCombatTbl", 2, ImGuiTableFlags_SizingStretchSame,
                            ImVec2(card_inner_w, 0.0f))) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Attack", {InputPromptIcon::kMouseLeft}, nullptr, false, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Command Partner", {InputPromptIcon::kMouseRight}, nullptr, false, 27.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Interact / Back", {InputPromptIcon::kKeyE}, nullptr, false, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Roll / Evade", {InputPromptIcon::kKeyR}, nullptr, false, 27.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Crouch", {InputPromptIcon::kKeyQ}, "Hold", false, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Throw Mode", {InputPromptIcon::kKeyF}, nullptr, false, 27.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Special Ability", {InputPromptIcon::kKeyC}, nullptr, false, 27.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("D-Pad Navigate", {InputPromptIcon::kKeyArrows}, nullptr, false, 27.0f);
        ImGui::EndTable();
      }

      ImGui::Dummy(ImVec2(0.0f, 4.0f));
      draw_section_label("MENUS & SYSTEM");
      if (ImGui::BeginTable("KbmMenusTbl", 2, ImGuiTableFlags_SizingStretchSame,
                            ImVec2(card_inner_w, 0.0f))) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Map", {InputPromptIcon::kKeyTab}, nullptr, false, 22.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("Pause", {InputPromptIcon::kKeyEnter}, nullptr, false, 22.0f);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        draw_pill_item("Fast-Forward", {InputPromptIcon::kKeyTab}, "Hold", false, 22.0f);
        ImGui::TableSetColumnIndex(1);
        draw_pill_item("In-Game Overlay", {InputPromptIcon::kKeyF1, InputPromptIcon::kKeyEscape},
                       nullptr, false, 22.0f, "/");
        ImGui::EndTable();
      }
    }
  }
  EndCard();
}

void InGameMenuDialog::DrawControlsTab() {
  DrawTabPageHeader(ICON_SOLAR_GAMEPAD, "Controls",
                    "Switch between Gamepad and Keyboard & Mouse input and inspect active bindings.");

  auto draw_input_card = [&]() {
    if (BeginCard("CardControlsInput", "INPUT", ICON_SOLAR_GAMEPAD)) {
      InitLayoutStyleOnce();
      const bool mnk_enabled = rex::cvar::Query<bool>("mnk_mode");
      int input_mode_idx = mnk_enabled ? 1 : 0;
      const char* input_mode_items[] = {"Controller (Gamepad)", "Keyboard & Mouse"};

      DrawControlLabel("Input Mode");
      if (mnk_enabled) {
        DrawExperimentalBadge();
      }
      ImGui::SetNextItemWidth(ControlWidth(320.0f));
      if (ImGui::Combo("##InputMode", &input_mode_idx, input_mode_items,
                       IM_ARRAYSIZE(input_mode_items))) {
        const bool next_mnk = (input_mode_idx == 1);
        ApplyMajinInputMode(next_mnk);
        SyncActiveTexturePackFromControls(IsHdButtonPromptsEnabled(), next_mnk,
                                          g_overlay_state.use_playstation_layout);
      }
      DrawHintText(
          "Switches live between Gamepad and Keyboard & Mouse controls. Takes effect immediately "
          "when you resume gameplay.");

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      const bool active_mnk = rex::cvar::Query<bool>("mnk_mode");
      bool hd_prompts = IsHdButtonPromptsEnabled();
      const bool has_pack_root = !rex::cvar::GetFlagByName("texture_pack_root").empty();
      ImGui::BeginDisabled(!has_pack_root);
      if (ImGui::Checkbox("HD Button Prompts (Kenney.nl)", &hd_prompts)) {
        SyncActiveTexturePackFromControls(hd_prompts, active_mnk,
                                          g_overlay_state.use_playstation_layout);
      }
      ImGui::EndDisabled();
      if (!has_pack_root) {
        DrawHintText("Texture packs folder not configured for this session.");
      } else if (hd_prompts) {
        const char* active_style_label =
            active_mnk ? "PC (Keyboard & Mouse)"
                       : (g_overlay_state.use_playstation_layout ? "PlayStation HD" : "Xbox HD");
        std::string hint = std::string("Active pack: ") + active_style_label +
                           ". Switches live in-game when toggling or changing Xbox / PlayStation / Keyboard & Mouse.";
        DrawHintText(hint.c_str());
      } else {
        DrawHintText(
            "Using original Xbox 360 button textures. Enable to switch live to Kenney.nl HD prompts.");
      }

      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();

      ImGui::BeginDisabled(!active_mnk);
      float mouse_sens = static_cast<float>(rex::cvar::Query<double>("mnk_sensitivity"));
      DrawControlLabel("Mouse Sensitivity");
      DrawExperimentalBadge();
      ImGui::SetNextItemWidth(ControlWidth(360.0f));
      if (ImGui::SliderFloat("##MouseSens", &mouse_sens, 0.1f, 10.0f, "%.1fx")) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2f", mouse_sens);
        rex::cvar::SetFlagByName("mnk_sensitivity", buf);
      }
      DrawHintText("Camera look sensitivity when playing with Keyboard & Mouse.");
      ImGui::EndDisabled();
    }
    EndCard();
  };

  const bool side_by_side = ImGui::GetContentRegionAvail().x >= 720.0f;
  if (side_by_side) {
    if (ImGui::BeginTable("ControlsTwoCol", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("InputCol", ImGuiTableColumnFlags_WidthStretch, 0.42f);
      ImGui::TableSetupColumn("LayoutCol", ImGuiTableColumnFlags_WidthStretch, 0.58f);
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      draw_input_card();
      ImGui::TableSetColumnIndex(1);
      DrawDeviceLayoutCard(rex::cvar::Query<bool>("mnk_mode"));
      ImGui::EndTable();
    }
  } else {
    draw_input_card();
    DrawDeviceLayoutCard(rex::cvar::Query<bool>("mnk_mode"));
  }
}

void InGameMenuDialog::DrawFixesTab() {
  DrawTabPageHeader(ICON_SOLAR_SHIELD, "Fixes & Patches",
                    "High-FPS gameplay physics and animation timing normalizations.");

  if (BeginCard("CardFixesPhysics", "PHYSICS", ICON_SOLAR_SHIELD)) {
    bool step_fix = rex::cvar::Query<bool>("majin_step_fix");
    if (ImGui::Checkbox("High FPS Edge Climbing (Step Fix)", &step_fix)) {
      rex::cvar::SetFlagByName("majin_step_fix", step_fix ? "true" : "false");
    }
    DrawExperimentalBadge();
    DrawHintText(
        "Scales movement step when blocked on small edges for >80 FPS. Keep disabled if you feel your "
        "character being pushed away or repelled when close to walls, enemies, or Majin at 30-60 FPS.");

    ImGui::Spacing();

    bool dt_smooth = rex::cvar::Query<bool>("majin_dt_smooth");
    if (ImGui::Checkbox("Engine Delta-Time Smoothing (dt_smooth)", &dt_smooth)) {
      rex::cvar::SetFlagByName("majin_dt_smooth", dt_smooth ? "true" : "false");
    }
    DrawHintText(
        "Replaces guest frame delta-time with a smoothed moving average. Leave off for purest "
        "vanilla console physics pacing.");
  }
  EndCard();

  if (BeginCard("CardFixesAnimation", "ANIMATION", ICON_SOLAR_SLIDERS)) {
    bool submotion_fix = rex::cvar::Query<bool>("majin_submotion_fix");
    if (ImGui::Checkbox("Sub-Motion Animation Normalization", &submotion_fix)) {
      rex::cvar::SetFlagByName("majin_submotion_fix", submotion_fix ? "true" : "false");
    }
    DrawExperimentalBadge();
    DrawHintText(
        "Normalizes facial expressions and world object animations above 30 FPS. Keep disabled if "
        "you experience interaction timing or dialogue delay issues with Majin.");
  }
  EndCard();
}

void InGameMenuDialog::DrawPreferencesTab() {
  DrawTabPageHeader(ICON_SOLAR_SETTINGS, "Preferences",
                    "Cutscene playback speed, developer diagnostics, and active session details.");

  // Card 1: Cutscene Preferences
  if (BeginCard("CardPrefsGame", "CUTSCENE PLAYBACK", ICON_SOLAR_SETTINGS)) {
    int32_t cutscene_speed = rex::cvar::Query<int32_t>("majin_cutscene_speed");
    const char* speed_items[] = {"1x (Normal Speed)", "2x Speed", "4x Fast-Forward", "8x Hyper Speed"};
    int current_speed_idx = (cutscene_speed == 1) ? 0 : (cutscene_speed == 2) ? 1 : (cutscene_speed == 8) ? 3 : 2;

    DrawControlLabel("Cutscene Speed");
    ImGui::SetNextItemWidth(ControlWidth(300.0f));
    if (ImGui::Combo("##CutsceneSpeed", &current_speed_idx, speed_items, IM_ARRAYSIZE(speed_items))) {
      const int new_speed = (current_speed_idx == 0) ? 1 : (current_speed_idx == 1) ? 2 : (current_speed_idx == 3) ? 8 : 4;
      rex::cvar::SetFlagByName("majin_cutscene_speed", std::to_string(new_speed));
    }

    ImGui::Spacing();

    bool skip_cutscenes = rex::cvar::Query<bool>("majin_skip_cutscenes");
    if (ImGui::Checkbox("Allow Fast-Forwarding In-Game Cutscenes", &skip_cutscenes)) {
      rex::cvar::SetFlagByName("majin_skip_cutscenes", skip_cutscenes ? "true" : "false");
    }
    DrawExperimentalBadge();
    DrawHintText("Hold [View / Share] or [Tab] to fast-forward cutscenes.");
  }
  EndCard();

  // Card 2: Developer Mode
  if (BeginCard("CardPrefsDevMode", "DEVELOPER MODE", ICON_SOLAR_CODE)) {
    const bool dev_mode = rex::cvar::Query<bool>("majin_dev_mode");
    const auto& fonts = GetUiFonts();

    if (dev_mode) {
      DrawPillBadge("ENABLED", kColAmberBg, kColAmberBdr, kColAmberText);
    } else {
      DrawPillBadge("DISABLED", kColDarkControl, kColDarkBorder, kColTextMuted);
    }

    ImGui::Spacing();
    PushFontSafe(fonts.semibold);
    if (dev_mode) {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.36f, 0.08f, 1.0f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.46f, 0.12f, 1.0f));
      if (ImGui::Button(ICON_SOLAR_CODE "  Disable Developer Mode", ImVec2(246.0f, 32.0f))) {
        rex::cvar::SetFlagByName("majin_dev_mode", "false");
        const std::string cur_post = rex::cvar::GetFlagByName("swap_post_effect");
        if (cur_post == "dedither" || cur_post == "dedither_debug") {
          rex::cvar::SetFlagByName("swap_post_effect", "dedither_fxaa");
        }
        if (GetEffectiveFpsLimit() == 0) {
          ApplyLiveFpsLimit(60);
        }
      }
      ImGui::PopStyleColor(2);
    } else {
      if (ImGui::Button(ICON_SOLAR_CODE "  Enable Developer Mode", ImVec2(246.0f, 32.0f))) {
        rex::cvar::SetFlagByName("majin_dev_mode", "true");
      }
    }
    PopFontSafe(fonts.semibold);

    DrawHintText(
        "Reveal hidden experimental and diagnostic options in the in-game menu "
        "(Uncapped FPS and De-Dither debug modes). Disabled by default.");
  }
  EndCard();

  // Card 3: Session Info
  if (BeginCard("CardPrefsSession", "SESSION INFO", ICON_SOLAR_INFO)) {
    const std::string backend = rex::cvar::GetFlagByName("gpu_backend");
    const std::string res_scale = rex::cvar::GetFlagByName("resolution_scale");
    const std::string upscaler = rex::cvar::GetFlagByName("present_effect");
    const std::string aa = rex::cvar::GetFlagByName("swap_post_effect");
    const int32_t active_shadow_scale = rex::cvar::Query<int32_t>("majin_shadow_scale");
    const int32_t active_fps = GetEffectiveFpsLimit();
    const bool is_vulkan = (backend == "vulkan");

    ImGui::BulletText("Render Path: %s%s", backend.empty() ? "d3d12" : backend.c_str(),
                      is_vulkan ? "" : " (Deprecated - Dev Mode)");
    ImGui::BulletText("Render Scale: %sx (%s)", res_scale.empty() ? "1" : res_scale.c_str(),
                      is_vulkan ? "Live hot-reload" : "Requires Vulkan for live switching");
    ImGui::BulletText("Frame Rate Limit: %s (Live hot-reload)",
                      active_fps == 0 ? "Uncapped" : (active_fps > 30 ? "60 FPS" : "30 FPS"));
    ImGui::BulletText("Shadow Quality: %dx (Live dynamic scaling)", active_shadow_scale <= 1 ? 1 : (active_shadow_scale >= 4 ? 4 : 2));
    ImGui::BulletText("Upscaler: %s", upscaler.empty() ? "bilinear" : upscaler.c_str());
    ImGui::BulletText("Anti-Aliasing: %s", aa.empty() ? "none" : aa.c_str());
  }
  EndCard();
}

void InGameMenuDialog::DrawSaveActionTab() {
  DrawTabPageHeader(ICON_SOLAR_DISKETTE, "Save to Config",
                    "Write your live in-game settings back to the launcher configuration file.");

  const auto& fonts = GetUiFonts();
  if (BeginCard("CardActionSave", "LAUNCHER CONFIGURATION", ICON_SOLAR_DISKETTE)) {
    DrawHintText(
        "Persists graphics, shadow, atmosphere, controls, fixes, and cutscene preferences to "
        "private/launcher-usa.json so they are restored automatically next time you launch.");
    ImGui::Spacing();

    PushFontSafe(fonts.semibold);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, kColSkyBadgeBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.080f, 0.270f, 0.420f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.110f, 0.340f, 0.520f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, kColSkyAccent);
    ImGui::PushStyleColor(ImGuiCol_Text, kColTextPrimary);
    if (ImGui::Button(ICON_SOLAR_DISKETTE "  Save to Launcher Config", ImVec2(248.0f, 38.0f))) {
      if (SaveSettingsToLauncherConfig()) {
        save_status_msg_ = "Settings saved to launcher!";
        save_status_ok_ = true;
      } else {
        save_status_msg_ = "Could not save to config file.";
        save_status_ok_ = false;
      }
      save_status_timer_ = 4.0f;
    }
    ImGui::SetItemDefaultFocus();
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
    PopFontSafe(fonts.semibold);

    if (!save_status_msg_.empty()) {
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Text, save_status_ok_ ? kColMajinLight : kColAmberText);
      ImGui::TextUnformatted(save_status_msg_.c_str());
      ImGui::PopStyleColor();
    }
  }
  EndCard();
}

void InGameMenuDialog::DrawResumeActionTab(bool& resume_requested) {
  DrawTabPageHeader(ICON_SOLAR_PLAY, "Resume",
                    "Close the in-game settings overlay and return directly to gameplay.");

  const auto& fonts = GetUiFonts();
  if (BeginCard("CardActionResume", "RETURN TO GAME", ICON_SOLAR_PLAY)) {
    DrawHintText("All live settings are already active. Press Confirm to close this overlay.");
    ImGui::Spacing();

    PushFontSafe(fonts.semibold);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, kColMajinGreen);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kColMajinHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kColMajinActive);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.50f, 0.76f, 0.10f, 0.85f));
    if (ImGui::Button(ICON_SOLAR_PLAY "  Resume Gameplay", ImVec2(220.0f, 38.0f))) {
      resume_requested = true;
    }
    ImGui::SetItemDefaultFocus();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    PopFontSafe(fonts.semibold);
  }
  EndCard();
}

void InGameMenuDialog::DrawQuitActionTab(bool& quit_requested) {
  DrawTabPageHeader(ICON_SOLAR_LOGOUT, "Quit Game",
                    "Exit Majistic Recomp and close the game window.");

  const auto& fonts = GetUiFonts();
  if (BeginCard("CardActionQuit", "QUIT TO DESKTOP?", ICON_SOLAR_LOGOUT)) {
    PushFontSafe(fonts.semibold);
    ImGui::TextUnformatted("Are you sure you want to quit the game?");
    PopFontSafe(fonts.semibold);
    DrawHintText("Any unsaved progress since your last checkpoint will be lost.");
    ImGui::Spacing();

    PushFontSafe(fonts.semibold);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, kColRoseBtn);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kColRoseBtnHov);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.05f, 0.18f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Border, kColRoseBdr);
    if (ImGui::Button(ICON_SOLAR_LOGOUT "  Yes, Quit Game", ImVec2(180.0f, 38.0f))) {
      quit_requested = true;
    }
    ImGui::SetItemDefaultFocus();
    ImGui::PopStyleColor(4);

    ImGui::SameLine(0.0f, 12.0f);

    if (ImGui::Button("Cancel", ImVec2(124.0f, 38.0f))) {
      SelectNavItem(last_settings_nav_);
    }
    ImGui::PopStyleVar();
    PopFontSafe(fonts.semibold);
  }
  EndCard();
}

FpsOverlayDialog::FpsOverlayDialog(rex::ui::ImGuiDrawer* imgui_drawer,
                                   std::function<bool()> is_settings_menu_open)
    : rex::ui::ImGuiDialog(imgui_drawer),
      is_settings_menu_open_(std::move(is_settings_menu_open)) {}

void FpsOverlayDialog::OnDraw(ImGuiIO& io) {
  if (!rex::cvar::Query<bool>("majin_window_fps")) return;
  if (is_settings_menu_open_ && is_settings_menu_open_()) return;

  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const ImVec2 vp_pos = viewport ? viewport->Pos : ImVec2(0.0f, 0.0f);
  const ImVec2 vp_size =
      (viewport && viewport->Size.x > 0.0f && viewport->Size.y > 0.0f)
          ? viewport->Size
          : io.DisplaySize;

  constexpr float kMarginX = 14.0f;
  constexpr float kMarginY = 12.0f;
  ImGui::SetNextWindowPos(ImVec2(vp_pos.x + vp_size.x - kMarginX, vp_pos.y + kMarginY),
                          ImGuiCond_Always, ImVec2(1.0f, 0.0f));

  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 7.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 4.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.059f, 0.067f, 0.090f, 0.72f));
  ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.196f, 0.220f, 0.290f, 0.55f));

  constexpr ImGuiWindowFlags kHudFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_NoBringToFrontOnFocus;

  if (ImGui::Begin("###MajinFpsOverlay", nullptr, kHudFlags)) {
    const auto& fonts = GetUiFonts();
    const int64_t fps = rex::perf::GetSnapshotCounter(rex::perf::CounterId::kFps);
    const int64_t sample = rex::perf::GetSnapshotCounter(rex::perf::CounterId::kFrameTimeUs);

    PushFontSafe(fonts.semibold ? fonts.semibold : fonts.caption);
    if (sample > 0) {
      const ImVec4 num_col =
          (fps >= 55) ? kColMajinLight : (fps >= 28 ? kColSkyAccent : kColAmberText);
      ImGui::PushStyleColor(ImGuiCol_Text, num_col);
      ImGui::Text("%lld", static_cast<long long>(fps));
      ImGui::PopStyleColor();
    } else {
      ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
      ImGui::TextUnformatted("--");
      ImGui::PopStyleColor();
    }
    PopFontSafe(fonts.semibold ? fonts.semibold : fonts.caption);

    ImGui::SameLine(0.0f, 4.0f);
    PushFontSafe(fonts.caption);
    ImGui::PushStyleColor(ImGuiCol_Text, kColTextMuted);
    ImGui::TextUnformatted("FPS");
    ImGui::PopStyleColor();
    PopFontSafe(fonts.caption);
  }
  ImGui::End();

  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(4);
}

}  // namespace majin
