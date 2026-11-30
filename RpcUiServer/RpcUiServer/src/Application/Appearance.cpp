#include "Application/Appearance.h"

#include <exception>

namespace rpc::ui {
namespace {

template<typename Palette>
auto& ColorField(Palette& palette, ShellColor field) {
    switch (field) {
    case ShellColor::Background: return palette.background;
    case ShellColor::Foreground: return palette.foreground;
    case ShellColor::Highlight: return palette.highlight;
    case ShellColor::Command: return palette.syntax.command;
    case ShellColor::Variable: return palette.syntax.variable;
    case ShellColor::String: return palette.syntax.string;
    case ShellColor::Number: return palette.syntax.number;
    case ShellColor::Operator: return palette.syntax.operatorColor;
    case ShellColor::Comment: return palette.syntax.comment;
    }
    std::terminate();
}

}

const ShellPalette& Appearance::Palette() const {
    return paletteIndex == kCustomPalette ? customPalette : kPalettes[paletteIndex];
}

std::uint32_t Appearance::Color(ShellColor field) const { return ColorField(Palette(), field); }

void Appearance::SetColor(ShellColor field, std::uint32_t rgb) {
    if (paletteIndex != kCustomPalette) customPalette = Palette();
    paletteIndex = kCustomPalette;
    ColorField(customPalette, field) = rgb;
}

}
