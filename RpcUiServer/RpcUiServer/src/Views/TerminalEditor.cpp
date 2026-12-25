#include "pch.h"
#include "Views/TerminalEditor.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <winrt/Microsoft.UI.Input.h>

#include "Views/ShellView.h"
#include "Views/TerminalLexer.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace WinUIEditor;
using namespace Microsoft::UI::Xaml;

namespace {

constexpr int kSelectionBackgroundIndicator = 8;
constexpr int kSelectionTextIndicator = 9;
constexpr double kInputHeight = 23.0;

void UpdatePromptIndent(const Editor& editor, const FrameworkElement& prompt) {
    const auto root = prompt.XamlRoot();
    if (!root) return;
    const auto space = editor.TextWidth(static_cast<int>(StylesCommon::Default), L" ");
    const auto stop = prompt.Visibility() == Visibility::Visible
        ? static_cast<int>(std::round(prompt.ActualWidth() * root.RasterizationScale())) + space : 1;
    if (editor.GetNextTabStop(0, 0) == stop) return;
    editor.ClearTabStops(0);
    editor.AddTabStop(0, stop);
    // Changing a per-line tab stop redraws the editor but leaves its cached wrapping intact.
    editor.TabWidth(editor.TabWidth());
}

void ClampDraftSelection(const Editor& editor) {
    const auto anchor = editor.Anchor();
    const auto caret = editor.CurrentPos();
    if (anchor < kDraftStart || caret < kDraftStart) {
        editor.SetSel((std::max)(anchor, kDraftStart), (std::max)(caret, kDraftStart));
    }
}

}

TerminalEditor::TerminalEditor(const EditorBaseControl& input, const FrameworkElement& prompt,
    const Controls::ScrollViewer& viewport) : editor_(input.Editor()) {
    editor_.Margins(0);
    editor_.MarginLeft(0);
    editor_.HScrollBar(false);
    editor_.VScrollBar(false);
    editor_.WrapMode(Wrap::Char);
    editor_.WrapIndentMode(WrapIndentMode::Fixed);
    editor_.TabMinimumWidth(0);
    editor_.AddTabStop(0, 1);
    editor_.SetText(L"\t");
    editor_.EmptyUndoBuffer();
    editor_.SetEmptySelection(kDraftStart);
    editor_.CaretStyle(CaretStyle::Line);
    const auto background = GetSysColor(COLOR_HIGHLIGHT);
    const auto foreground = GetSysColor(COLOR_HIGHLIGHTTEXT);
    editor_.IndicSetStyle(kSelectionBackgroundIndicator, IndicatorStyle::FullBox);
    editor_.IndicSetFore(kSelectionBackgroundIndicator, background);
    editor_.IndicSetUnder(kSelectionBackgroundIndicator, true);
    editor_.IndicSetAlpha(kSelectionBackgroundIndicator, Alpha::Opaque);
    editor_.IndicSetOutlineAlpha(kSelectionBackgroundIndicator, Alpha::Opaque);
    editor_.IndicSetStyle(kSelectionTextIndicator, IndicatorStyle::TextFore);
    editor_.IndicSetFore(kSelectionTextIndicator, foreground);
    for (const auto& element : {Element::SelectionBack, Element::SelectionInactiveBack}) {
        editor_.SetElementColour(element, static_cast<int>(background | 0xff000000u));
    }
    for (const auto& element : {Element::SelectionText, Element::SelectionInactiveText}) {
        editor_.SetElementColour(element, static_cast<int>(foreground | 0xff000000u));
    }
    const auto blink = GetCaretBlinkTime();
    editor_.CaretPeriod(blink == INFINITE ? 0 : static_cast<int>(blink));
    editor_.UsePopUp(PopUp::Never);
    InstallTerminalLexer(editor_, dialect_);
    editor_.StyleSetChangeable(kPromptSpacerStyle, false);
    editor_.Colourise(0, -1);
    editor_.ModEventMask(editor_.ModEventMask() | ModificationFlags::InsertCheck);
    modified_ = editor_.Modified(auto_revoke, [](const Editor& editor, const ModifiedEventArgs& args) {
        if (args.ModificationType() != static_cast<int>(ModificationFlags::InsertCheck)) return;
        const auto text = args.Text();
        const auto line = std::wstring_view(text).find_first_of(L"\r\n");
        if (line == std::wstring_view::npos) return;
        const hstring singleLine{std::wstring_view(text).substr(0, line)};
        editor.ChangeInsertion(static_cast<std::int64_t>(to_string(singleLine).size()), singleLine);
    });
    promptSize_ = prompt.SizeChanged(auto_revoke, [editor = editor_](const Windows::Foundation::IInspectable& sender, const auto&) {
        UpdatePromptIndent(editor, sender.as<FrameworkElement>());
    });
    painted_ = editor_.Painted(auto_revoke, [control = make_weak(input), label = make_weak(prompt)](const Editor& editor, const auto&) {
        const auto input = control.get();
        if (!input || !input.IsLoaded()) return;
        if (const auto prompt = label.get()) UpdatePromptIndent(editor, prompt);
        // Scintilla computes its display lines during painting.
        const auto wraps = (std::max<std::int64_t>)(1, editor.WrapCount(0));
        const auto lineHeight = editor.TextHeight(0) / input.XamlRoot().RasterizationScale();
        const auto height = kInputHeight + std::ceil((wraps - 1) * lineHeight);
        if (input.Height() != height) {
            input.Height(height);
            if (editor.FirstVisibleLine() != 0) editor.FirstVisibleLine(0);
        }
    });
    updated_ = editor_.UpdateUI(auto_revoke, [](const Editor& editor, const UpdateUIEventArgs& args) {
        if (args.Updated() & static_cast<int>(Update::Selection)) ClampDraftSelection(editor);
    });
    previewKey_ = input.PreviewKeyDown(auto_revoke, [editor = editor_](const auto&, const Input::KeyRoutedEventArgs& args) {
        ClampDraftSelection(editor);
        if (args.Key() == Windows::System::VirtualKey::A && GetKeyState(VK_CONTROL) < 0 &&
            GetKeyState(VK_SHIFT) >= 0 && GetKeyState(VK_MENU) >= 0) {
            args.Handled(true);
            editor.SetSel(kDraftStart, editor.TextLength());
        }
    });
    editorLoaded_ = input.Loaded(auto_revoke,
        [host = make_weak(viewport), press = std::make_shared<UIElement::PointerPressed_revoker>()](
            const Windows::Foundation::IInspectable& sender, const auto&) {
                const auto control = sender.as<FrameworkElement>();
                control.DispatcherQueue().TryEnqueue([control = make_weak(control), host, press] {
                    const auto input = control.get();
                    const auto scroll = host.get();
                    if (!input || !input.IsLoaded() || !scroll) return;
                    const auto hitTarget = Media::VisualTreeHelper::GetChild(input, 0).as<FrameworkElement>();
                    // WinUI may cull the scrolled row's VirtualSurfaceImageSource near the window edge.
                    // Share its update region with the viewport. Only ImageTarget paints the pixels.
                    const auto image = hitTarget.FindName(L"ImageTarget").as<Controls::Border>();
                    Media::ImageBrush updates;
                    updates.ImageSource(image.Background().as<Media::ImageBrush>().ImageSource());
                    updates.Opacity(0);
                    scroll.Background(updates);
                    *press = hitTarget.PointerPressed(auto_revoke,
                    [](const Windows::Foundation::IInspectable& target, const Input::PointerRoutedEventArgs& args) {
                        if (args.GetCurrentPoint(target.as<UIElement>()).Properties().PointerUpdateKind() ==
                            Microsoft::UI::Input::PointerUpdateKind::RightButtonPressed) args.Handled(true);
                    });
            });
        });
}

std::string TerminalEditor::Text() const {
    const auto text = editor_.GetText(editor_.TextLength() + 1);
    const auto draft = std::wstring_view(text).substr(kDraftStart);
    return to_string(draft.substr(0, draft.find(L'\0')));
}

void TerminalEditor::Text(std::string_view text) const {
    editor_.SetTargetRange(kDraftStart, editor_.TextLength());
    editor_.ReplaceTarget(-1, DisplayText(text));
    editor_.GotoPos(editor_.TextLength());
}

bool TerminalEditor::ReadOnly() const { return editor_.ReadOnly(); }
void TerminalEditor::ReadOnly(bool readOnly) const { editor_.ReadOnly(readOnly); }
bool TerminalEditor::HasSelection() const {
    return editor_.SelectionEnd() > (std::max)(kDraftStart, editor_.SelectionStart());
}

void TerminalEditor::Deselect() const {
    if (!editor_.SelectionEmpty()) editor_.SetEmptySelection((std::max)(kDraftStart, editor_.CurrentPos()));
}

std::int64_t TerminalEditor::Length() const { return editor_.TextLength() - kDraftStart; }

std::int64_t TerminalEditor::PositionAt(Windows::Foundation::Point point, double scale) const {
    const auto position = editor_.PositionFromPoint(
        static_cast<int>((std::max)(0.0f, point.X) * scale), static_cast<int>(point.Y * scale));
    return position < 0 ? Length() : (std::max)(position - kDraftStart, std::int64_t{0});
}

void TerminalEditor::HighlightRange(std::int64_t first, std::int64_t last) const {
    const auto previous = editor_.IndicatorCurrent();
    const auto length = Length();
    for (const auto indicator : {kSelectionBackgroundIndicator, kSelectionTextIndicator}) {
        editor_.IndicatorCurrent(indicator);
        editor_.IndicatorClearRange(kDraftStart, length);
        if (first < last) editor_.IndicatorFillRange(first + kDraftStart, last - first);
    }
    editor_.IndicatorCurrent(previous);
}

bool TerminalEditor::CopyAndDeselect() const {
    if (!HasSelection()) return false;
    editor_.CopyRange((std::max)(kDraftStart, editor_.SelectionStart()), editor_.SelectionEnd());
    Deselect();
    return true;
}

void TerminalEditor::Paste() const {
    if (!ReadOnly()) {
        ClampDraftSelection(editor_);
        editor_.Paste();
    }
}

void TerminalEditor::SetDialect(ShellDialect dialect) {
    if (dialect_ == dialect) return;
    dialect_ = dialect;
    InstallTerminalLexer(editor_, dialect);
    editor_.StyleClearAll();
    ApplySyntaxColors();
}

void TerminalEditor::SetAppearance(std::wstring_view font, Windows::UI::Color background,
    Windows::UI::Color foreground, const ShellSyntaxPalette& syntax, bool highContrast) {
    foreground_ = foreground;
    syntax_ = syntax;
    highContrast_ = highContrast;
    const auto standard = static_cast<int>(StylesCommon::Default);
    editor_.StyleSetFont(standard, hstring{font});
    editor_.StyleSetSizeFractional(standard, 1125);
    editor_.StyleSetBack(standard, RGB(background.R, background.G, background.B));
    editor_.StyleSetFore(standard, RGB(foreground.R, foreground.G, foreground.B));
    editor_.StyleClearAll();
    editor_.CaretFore(RGB(foreground.R, foreground.G, foreground.B));
    ApplySyntaxColors();
}

void TerminalEditor::ApplySyntaxColors() const {
    editor_.StyleSetChangeable(kPromptSpacerStyle, false);
    const auto color = [this](auto style, std::uint32_t rgb) {
        const auto value = highContrast_ ? foreground_ : ToColor(rgb);
        editor_.StyleSetFore(static_cast<int>(style), RGB(value.R, value.G, value.B));
    };
    if (dialect_ == ShellDialect::Cmd) {
        color(Batch::BatWord, syntax_.command);
        color(Batch::BatCommand, syntax_.command);
        color(Batch::BatIdentifier, syntax_.variable);
        color(Batch::BatOperator, syntax_.operatorColor);
        color(Batch::BatLabel, syntax_.number);
        color(Batch::BatComment, syntax_.comment);
    } else {
        for (const auto style : {PowerShell::PowershellKeyword, PowerShell::PowershellCmdlet, PowerShell::PowershellAlias,
            PowerShell::PowershellFunction}) color(style, syntax_.command);
        for (const auto style : {PowerShell::PowershellString, PowerShell::PowershellCharacter,
            PowerShell::PowershellHereString, PowerShell::PowershellHereCharacter}) color(style, syntax_.string);
        color(PowerShell::PowershellVariable, syntax_.variable);
        color(PowerShell::PowershellOperator, syntax_.operatorColor);
        color(PowerShell::PowershellNumber, syntax_.number);
        for (const auto style : {PowerShell::PowershellComment, PowerShell::PowershellCommentstream,
            PowerShell::PowershellCommentdockeyword}) color(style, syntax_.comment);
    }
    editor_.Colourise(0, -1);
}

}
