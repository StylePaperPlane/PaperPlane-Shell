#include "pch.h"
#include "Views/WindowSettings.h"

#include <format>
#include <wil/resource.h>

#include "Views/RingColorPicker.h"
#include "Views/ShellView.h"
#include "Views/WindowDialogs.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Windowing;
using namespace Controls;
using namespace Media;

namespace {

struct ColorControl {
    const wchar_t* name;
    ShellColor field;
    std::wstring_view label;
    std::wstring_view title;
};

constexpr std::array kColorControls{
    ColorControl{L"BackgroundColor", ShellColor::Background, L"背景色", L"Shell 背景色"},
    ColorControl{L"ForegroundColor", ShellColor::Foreground, L"文字色", L"Shell 普通文字色"},
    ColorControl{L"HighlightColor", ShellColor::Highlight, L"提示符", L"Shell 提示符颜色"},
    ColorControl{L"SyntaxCommandColor", ShellColor::Command, L"命令与关键字", L"命令与关键字"},
    ColorControl{L"SyntaxVariableColor", ShellColor::Variable, L"变量", L"变量"},
    ColorControl{L"SyntaxStringColor", ShellColor::String, L"字符串", L"字符串"},
    ColorControl{L"SyntaxNumberColor", ShellColor::Number, L"数字与标签", L"数字与标签"},
    ColorControl{L"SyntaxOperatorColor", ShellColor::Operator, L"运算符", L"运算符"},
    ColorControl{L"SyntaxCommentColor", ShellColor::Comment, L"注释", L"注释"}
};

}

void WindowSettings::BindAppearanceControls() {
    appearanceSelections_[0] = Find<ComboBox>(L"ThemeChoice").SelectionChanged(auto_revoke,
        [this](const Windows::Foundation::IInspectable& sender, const auto&) {
            const auto index = sender.as<ComboBox>().SelectedIndex();
            if (updatingAppearance_ || index < 0) return;
            appearance_.theme = static_cast<AppTheme>(index);
            SaveAppearance();
        });
    appearanceSelections_[1] = Find<ComboBox>(L"PaletteChoice").SelectionChanged(auto_revoke,
        [this](const Windows::Foundation::IInspectable& sender, const auto&) {
            const auto index = static_cast<std::uint32_t>(sender.as<ComboBox>().SelectedIndex());
            if (updatingAppearance_ || index > kCustomPalette) return;
            appearance_.paletteIndex = index;
            SaveAppearance();
        });
    appearanceSelections_[2] = Find<ComboBox>(L"FontChoice").SelectionChanged(auto_revoke,
        [this](const Windows::Foundation::IInspectable& sender, const auto&) {
            const auto index = static_cast<std::uint32_t>(sender.as<ComboBox>().SelectedIndex());
            if (updatingAppearance_ || index >= kShellFonts.size()) return;
            appearance_.font = index;
            SaveAppearance();
        });
    for (std::size_t i = 0; i < kColorControls.size(); ++i) {
        const auto setting = kColorControls[i];
        colorClicked_[i] = Find<Button>(setting.name).Click(auto_revoke, [this, setting](const auto&, const auto&) {
            ChooseColor(setting.field, hstring{setting.title});
        });
    }
}

void WindowSettings::ApplyAppearance() {
    updatingAppearance_ = true;
    Find<ComboBox>(L"ThemeChoice").SelectedIndex(static_cast<int>(appearance_.theme));
    Find<ComboBox>(L"FontChoice").SelectedIndex(static_cast<int>(appearance_.font));
    Find<ComboBox>(L"PaletteChoice").SelectedIndex(static_cast<int>(appearance_.paletteIndex));
    root_.RequestedTheme(appearance_.theme == AppTheme::Dark ? ElementTheme::Dark
        : appearance_.theme == AppTheme::Light ? ElementTheme::Light : ElementTheme::Default);
    if (AppWindowTitleBar::IsCustomizationSupported()) {
        auto titleTheme = TitleBarTheme::UseDefaultAppMode;
        if (!highContrast_ && appearance_.theme == AppTheme::Dark) titleTheme = TitleBarTheme::Dark;
        if (!highContrast_ && appearance_.theme == AppTheme::Light) titleTheme = TitleBarTheme::Light;
        window_.TitleBar().PreferredTheme(titleTheme);
    }
    for (const auto& setting : kColorControls) {
        Find<Button>(setting.name).Content(box_value(std::format(L"{} #{:06X}", setting.label,
            appearance_.Color(setting.field))));
    }
    const auto font = FontFamily(hstring{kShellFonts[appearance_.font]});
    const auto shellPreview = Find<Border>(L"ShellPreview");
    const auto promptPreview = Find<TextBlock>(L"PromptPreview");
    const auto textPreview = Find<TextBlock>(L"TextPreview");
    promptPreview.FontFamily(font);
    textPreview.FontFamily(font);
    if (highContrast_) {
        shellPreview.ClearValue(Border::BackgroundProperty());
        promptPreview.ClearValue(TextBlock::ForegroundProperty());
        textPreview.ClearValue(TextBlock::ForegroundProperty());
    } else {
        const auto& palette = appearance_.Palette();
        shellPreview.Background(SolidColorBrush(ToColor(palette.background)));
        promptPreview.Foreground(SolidColorBrush(ToColor(palette.highlight)));
        textPreview.Foreground(SolidColorBrush(ToColor(palette.foreground)));
    }
    appearanceChanged_(appearance_, highContrast_);
    updatingAppearance_ = false;
}

void WindowSettings::SaveAppearance() {
    ShowNotice(L"无法保存外观设置。", !store_->SaveAppearance(appearance_));
    ApplyAppearance();
}

fire_and_forget WindowSettings::ChooseColor(ShellColor field, hstring title) {
    if (!dialogs_->TryOpen()) co_return;
    const auto lifetime = shared_from_this();
    const auto clearDialog = wil::scope_exit([this] { dialogs_->Dismissed(); });
    auto selection = std::make_shared<Windows::UI::Color>();
    try {
        const bool accepted = co_await PickColor(root_, std::move(title), ToColor(appearance_.Color(field)), selection);
        if (accepted && !dialogs_->IsClosed() && ToRgb(*selection) != appearance_.Color(field)) {
            appearance_.SetColor(field, ToRgb(*selection));
            SaveAppearance();
        }
    } catch (hresult_error const& error) {
        if (!dialogs_->IsClosed()) ShowNotice(error.message(), true);
    }
}

}
