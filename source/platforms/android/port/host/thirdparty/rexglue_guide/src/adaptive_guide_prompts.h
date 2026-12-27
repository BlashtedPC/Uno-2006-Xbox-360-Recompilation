#pragma once
#include <string_view>
namespace rexglue_guide::adaptive {
constexpr std::string_view PlaystationGuideIcon(char b) {
  switch (b) {
    case 'A': return "playstation_button_color_cross";
    case 'B': return "playstation_button_color_circle";
    case 'X': return "playstation_button_color_square";
    case 'Y': return "playstation_button_color_triangle";
    default: return {};
  }
}
}
