#pragma once

#include <winrt/WinUIEditor.h>

#include "Application/TerminalCommand.h"
#include "Application/Appearance.h"

namespace rpc::ui::views {

class TerminalEditor {
public:
    TerminalEditor(const winrt::WinUIEditor::EditorBaseControl& input,
        const winrt::Microsoft::UI::Xaml::FrameworkElement& prompt,
        const winrt::Microsoft::UI::Xaml::Controls::ScrollViewer& viewport);
    std::string Text() const;
    void Text(std::string_view text) const;
    bool ReadOnly() const;
    void ReadOnly(bool readOnly) const;
    bool HasSelection() const;
    void Deselect() const;
    bool CopyAndDeselect() const;
    std::int64_t Length() const;
    std::int64_t PositionAt(winrt::Windows::Foundation::Point point, double scale) const;
    void HighlightRange(std::int64_t first, std::int64_t last) const;
    void Paste() const;
    void SetDialect(ShellDialect dialect);
    void SetAppearance(std::wstring_view font, winrt::Windows::UI::Color background,
        winrt::Windows::UI::Color foreground, const ShellSyntaxPalette& syntax, bool highContrast);

private:
    void ApplySyntaxColors() const;

    winrt::WinUIEditor::Editor editor_;
    ShellDialect dialect_ = ShellDialect::Cmd;
    ShellSyntaxPalette syntax_ = kPalettes[0].syntax;
    bool highContrast_ = false;
    winrt::Windows::UI::Color foreground_{};
    winrt::WinUIEditor::Editor::Modified_revoker modified_;
    winrt::WinUIEditor::Editor::Painted_revoker painted_;
    winrt::WinUIEditor::Editor::UpdateUI_revoker updated_;
    winrt::Microsoft::UI::Xaml::FrameworkElement::Loaded_revoker editorLoaded_;
    winrt::Microsoft::UI::Xaml::FrameworkElement::SizeChanged_revoker promptSize_;
    winrt::Microsoft::UI::Xaml::UIElement::PreviewKeyDown_revoker previewKey_;
};

}
