// SPDX-License-Identifier: GPL-3.0-only
// Majistic Recomp - Embedded Kenney.nl Input Prompts (CC0) Texture Atlas for Dear ImGui

#pragma once

#include <imgui.h>
#include <cstddef>
#include <cstdint>

namespace majin {

enum class InputPromptIcon : uint32_t {
  kXboxController = 0,
  kXboxA = 1,
  kXboxB = 2,
  kXboxX = 3,
  kXboxY = 4,
  kXboxLB = 5,
  kXboxRB = 6,
  kXboxLT = 7,
  kXboxRT = 8,
  kXboxStickL = 9,
  kXboxStickR = 10,
  kXboxDpad = 11,
  kXboxView = 12,
  kXboxMenu = 13,
  kKeyW = 14,
  kKeyA = 15,
  kKeyS = 16,
  kKeyD = 17,
  kKeySpace = 18,
  kKeyShift = 19,
  kKeyE = 20,
  kKeyR = 21,
  kKeyQ = 22,
  kKeyF = 23,
  kKeyC = 24,
  kKeyTab = 25,
  kKeyEnter = 26,
  kKeyEscape = 27,
  kKeyF1 = 28,
  kKeyArrows = 29,
  kMouseMove = 30,
  kMouseLeft = 31,
  kMouseRight = 32,
  kPsController = 33,
  kPsCross = 34,
  kPsCircle = 35,
  kPsSquare = 36,
  kPsTriangle = 37,
  kPsL1 = 38,
  kPsR1 = 39,
  kPsL2 = 40,
  kPsR2 = 41,
  kPsStickL = 42,
  kPsStickR = 43,
  kPsDpad = 44,
  kPsShare = 45,
  kPsOptions = 46,
  kCount,
};

struct InputPromptUv {
  ImVec2 uv0;
  ImVec2 uv1;
};

constexpr uint32_t kInputPromptsAtlasCols = 7;
constexpr uint32_t kInputPromptsAtlasRows = 7;

const uint8_t* GetInputPromptsAtlasPngData();
size_t GetInputPromptsAtlasPngSize();
InputPromptUv GetInputPromptUv(InputPromptIcon icon);

}  // namespace majin