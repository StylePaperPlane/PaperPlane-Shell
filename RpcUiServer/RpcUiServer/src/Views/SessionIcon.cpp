#include "pch.h"
#include "Views/SessionIcon.h"

#include <array>

#include "Views/ShellView.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;
using namespace Media;

FontIcon MakeSessionIcon(std::string_view id) {
    constexpr std::array<std::uint32_t, 8> light{
        0x1D5C99, 0x6D46A3, 0xA12661, 0x995016, 0x16714E, 0x106778, 0x8E382A, 0x53651A};
    constexpr std::array<std::uint32_t, 8> dark{
        0x87BDFF, 0xC3A3F4, 0xF49CC2, 0xFFB67B, 0x71D5A4, 0x71D1E2, 0xFF9C8F, 0xC4D88B};

    std::uint32_t hash = 2166136261U;
    for (const auto byte : id) hash = (hash ^ static_cast<unsigned char>(byte)) * 16777619U;
    const auto index = hash % light.size();
    const auto text = DisplayText(id);
    auto glyph = std::wstring_view(text).substr(0, 1);
    if (text.size() > 1 && glyph.front() >= 0xD800 && glyph.front() <= 0xDBFF) {
        glyph = std::wstring_view(text).substr(0, 2);
    }

    FontIcon icon;
    icon.Glyph(hstring{glyph});
    icon.FontFamily(FontFamily{L"Segoe UI"});
    icon.FontSize(16);
    const auto updateColor = [lightColor = light[index], darkColor = dark[index]](const FontIcon& target) {
        target.Foreground(SolidColorBrush(ToColor(target.ActualTheme() == ElementTheme::Light ? lightColor : darkColor)));
    };
    updateColor(icon);
    icon.ActualThemeChanged([updateColor](const FrameworkElement& sender, const auto&) {
        updateColor(sender.as<FontIcon>());
    });
    return icon;
}

}
