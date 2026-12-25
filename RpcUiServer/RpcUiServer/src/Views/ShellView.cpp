#include "pch.h"
#include "Views/ShellView.h"

#include <algorithm>
#include <exception>
#include <limits>
#include <utility>

#include "Application/CommandHistory.h"
#include "Views/TerminalHistoryView.h"
#include "Views/TerminalInteraction.h"
#include "Views/TerminalEditor.h"
#include "Views/TerminalViewport.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;
using namespace Media;
using Windows::System::VirtualKey;
using winrt::WinUIEditor::EditorBaseControl;

Windows::UI::Color ToColor(std::uint32_t rgb) {
    return {255, static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8),
        static_cast<std::uint8_t>(rgb)};
}

std::uint32_t ToRgb(Windows::UI::Color color) {
    return (std::uint32_t{color.R} << 16) | (std::uint32_t{color.G} << 8) | color.B;
}

hstring DisplayText(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int length = static_cast<int>(utf8.size());
    const int count = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, nullptr, 0);
    std::wstring text(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, text.data(), count);
    return hstring{text};
}

namespace {

hstring StatusText(ShellStatus status) {
    switch (status) {
    case ShellStatus::Destroying: return L"正在销毁会话…";
    case ShellStatus::Offline: return L"已离线";
    case ShellStatus::NotReady: return L"命令通道未就绪";
    case ShellStatus::Checking: return L"正在查询任务…";
    case ShellStatus::Submitting: return L"正在提交请求…";
    case ShellStatus::Ready: return L"就绪";
    case ShellStatus::Queued: return L"任务已排队";
    case ShellStatus::Cancelling: return L"正在取消";
    case ShellStatus::Running: return L"任务运行中";
    }
    std::terminate();
}

}

struct ShellView::Impl {
    FrameworkElement root;
    Border surface;
    TextBlock title;
    TextBlock status;
    RichTextBlock prompt;
    Documents::Run promptText;
    Border promptSeparator;
    RichTextBlock output;
    EditorBaseControl input;
    Grid inputLine;
    ScrollViewer scroll;
    MenuFlyout tools;
    MenuFlyoutItem interrupt;
    MenuFlyoutItem clear;
    MenuFlyoutItem destroy;
    InfoBar notice;
    ShellActions actions;
    TerminalHistoryView historyView;
    TerminalEditor editor;
    TerminalInteraction interaction;
    TerminalViewport viewport;
    CommandHistory commands;
    bool canSend = false;
    MenuFlyoutItem::Click_revoker interruptClick, clearClick, destroyClick;
    UIElement::PreviewKeyDown_revoker terminalKeys;
    FrameworkElement::SizeChanged_revoker inputLineSize, scrollSize;
    FrameworkElement::Loaded_revoker loaded;
    TextBlock measure;

    void UpdateTerminalSize() {
        const auto width = inputLine.ActualWidth();
        const auto height = scroll.ActualHeight() - inputLine.ActualHeight() - 10.0;
        if (!scroll.IsLoaded() || width <= 0 || height <= 0) return;
        constexpr float infinity = std::numeric_limits<float>::infinity();
        measure.Measure({infinity, infinity});
        const auto sample = measure.DesiredSize();
        if (sample.Width <= 0 || sample.Height <= 0) return;
        actions.resize(TerminalSize::Fit(
            static_cast<int>(width * 32 / sample.Width),
            static_cast<int>(height / sample.Height)));
    }

    template<typename T>
    T Find(wchar_t const* name) { return root.FindName(name).as<T>(); }

    MenuFlyoutItem FindTool(const wchar_t* id) const {
        for (const auto& item : tools.Items()) {
            if (Automation::AutomationProperties::GetAutomationId(item) == id) return item.as<MenuFlyoutItem>();
        }
        throw hresult_error(E_UNEXPECTED, id);
    }

    Impl(DataTemplate const& markup, hstring const& name, ShellActions callbacks)
        : root(markup.LoadContent().as<FrameworkElement>()),
          surface(Find<Border>(L"TerminalSurface")), title(Find<TextBlock>(L"ShellTitle")),
          status(Find<TextBlock>(L"ShellStatus")), prompt(Find<RichTextBlock>(L"ShellPrompt")),
          promptText(prompt.Blocks().GetAt(0).as<Documents::Paragraph>().Inlines().GetAt(0).as<Documents::Run>()),
          promptSeparator(Find<Border>(L"PromptSeparator")),
          output(Find<RichTextBlock>(L"ShellOutput")), input(Find<EditorBaseControl>(L"ShellInput")),
          inputLine(Find<Grid>(L"InputLine")),
          scroll(Find<ScrollViewer>(L"TerminalScroll")),
          tools(Find<Button>(L"TerminalTools").Flyout().as<MenuFlyout>()),
          interrupt(FindTool(L"InterruptCommand")), clear(FindTool(L"ClearOutput")), destroy(FindTool(L"DestroySession")),
          notice(Find<InfoBar>(L"ShellNotice")),
        actions(std::move(callbacks)), historyView(output), editor(input, prompt, scroll),
          interaction(surface, input, output, prompt, promptSeparator, editor),
          viewport(scroll, inputLine, Find<Border>(L"TerminalScrollReserve"), interaction) {
        title.Text(name);
        measure.Text(L"00000000000000000000000000000000");
        measure.FontSize(output.FontSize());
        loaded = scroll.Loaded(auto_revoke,
            [this](auto const&, auto const&) { UpdateTerminalSize(); });
        scrollSize = scroll.SizeChanged(auto_revoke,
            [this](auto const&, auto const&) { UpdateTerminalSize(); });
        inputLineSize = inputLine.SizeChanged(auto_revoke, [this](auto const&, SizeChangedEventArgs const& args) {
            prompt.MaxWidth((std::max)(0.0, static_cast<double>(args.NewSize().Width) - 96.0));
            UpdateTerminalSize();
        });
        interruptClick = interrupt.Click(auto_revoke, [this](auto const&, auto const&) { actions.interrupt(); });
        clearClick = clear.Click(auto_revoke, [this](auto const&, auto const&) {
            interaction.ClearCombinedSelection();
            actions.clear();
        });
        destroyClick = destroy.Click(auto_revoke, [this](auto const&, auto const&) { actions.destroy(); });
        terminalKeys = surface.PreviewKeyDown(auto_revoke, [this](auto const&, Input::KeyRoutedEventArgs const& args) {
            const auto key = args.Key();
            const bool shift = GetKeyState(VK_SHIFT) < 0;
            const bool alt = GetKeyState(VK_MENU) < 0;
            const bool control = GetKeyState(VK_CONTROL) < 0;
            const bool inputFocused = input.FocusState() != FocusState::Unfocused;
            if (key == VirtualKey::Enter && inputFocused) {
                args.Handled(true);
                auto command = editor.Text();
                if (canSend && actions.send(command)) {
                    commands.Record(std::move(command));
                    editor.Text({});
                    interaction.FocusInput();
                    viewport.FollowInput();
                }
            } else if (key == VirtualKey::C && control && !alt && !shift) {
                if (interaction.CopySelection(inputFocused)) {
                    args.Handled(true);
                } else if (inputFocused && editor.HasSelection()) {
                    return;
                } else if (inputFocused && !editor.ReadOnly()) {
                    args.Handled(true);
                    actions.interrupt();
                }
            } else if ((key == VirtualKey::Up || key == VirtualKey::Down) && !shift && !alt && !control) {
                args.Handled(true);
                if (editor.ReadOnly()) return;
                if (const auto entry = commands.Navigate(key == VirtualKey::Up, editor.Text())) {
                    editor.Text(*entry);
                    interaction.FocusInput();
                    viewport.FollowInput();
                }
            } else if (inputFocused && !editor.ReadOnly()) {
                viewport.FollowInput();
            }
        });
    }
};

ShellView::ShellView(DataTemplate markup, hstring title, ShellActions actions)
    : impl_(std::make_unique<Impl>(markup, title, std::move(actions))) {}

ShellView::~ShellView() = default;

FrameworkElement ShellView::Element() const { return impl_->root; }

void ShellView::FocusInput() {
    impl_->interaction.FocusInput();
}

void ShellView::Render(const HostTab& tab) {
    auto& view = *impl_;
    std::string_view transcript = tab.transcript.Text();
    const auto livePrompt = tab.transcript.TrailingPrompt();
    const auto rootPrompt = tab.Prompt();
    const bool useLivePrompt = !livePrompt.empty() && (tab.Active() || livePrompt == rootPrompt);
    if (useLivePrompt) transcript = transcript.substr(0, livePrompt.data() - transcript.data());
    const auto prompt = useLivePrompt ? livePrompt :
        !tab.pending && !tab.Active() ? std::string_view{rootPrompt} : std::string_view{};
    const auto separator = !prompt.empty() && transcript.ends_with("\n\n") ? Visibility::Visible : Visibility::Collapsed;
    const bool separatorChanged = view.promptSeparator.Visibility() != separator;
    // The spacer supplies the trailing blank row while the prompt is visible.
    if (transcript.ends_with('\n')) transcript.remove_suffix(separator == Visibility::Visible ? 2 : 1);
    const bool changed = view.historyView.Render(transcript, tab.transcript.FirstByte());
    const auto promptText = DisplayText(prompt);
    const bool promptChanged = view.promptText.Text() != promptText;
    if (promptChanged) {
        view.interaction.ClearCombinedSelection();
        view.promptText.Text(promptText);
    }
    view.prompt.Visibility(prompt.empty() ? Visibility::Collapsed : Visibility::Visible);
    view.promptSeparator.Visibility(separator);
    if (!prompt.empty()) view.editor.SetDialect(DialectForPrompt(prompt));
    if (changed || separatorChanged || promptChanged) view.viewport.ContentChanged();
    view.status.Text(StatusText(tab.Status()));
    view.canSend = tab.CanSend();
    view.editor.ReadOnly(!tab.online || !tab.ready);
    const bool canInterrupt = tab.CanSend() && tab.Active();
    view.interrupt.IsEnabled(canInterrupt);
    view.interrupt.Icon().Opacity(canInterrupt ? 1.0 : 0.70);
    view.destroy.IsEnabled(tab.CanDestroy());
    view.notice.Message(DisplayText(tab.notice));
    view.notice.IsOpen(!tab.notice.empty());
}

void ShellView::ApplyAppearance(const Appearance& appearance, bool highContrast) {
    auto& view = *impl_;
    const auto family = FontFamily(hstring{kShellFonts[appearance.font]});
    view.historyView.SetFont(family);
    view.measure.FontFamily(family);
    view.UpdateTerminalSize();
    view.prompt.FontFamily(family);
    const auto& palette = appearance.Palette();
    auto backgroundColor = ToColor(palette.background);
    auto foregroundColor = ToColor(palette.foreground);
    auto promptColor = ToColor(palette.highlight);
    if (highContrast) {
        const Windows::UI::ViewManagement::UISettings system;
        using Windows::UI::ViewManagement::UIColorType;
        backgroundColor = system.GetColorValue(UIColorType::Background);
        foregroundColor = system.GetColorValue(UIColorType::Foreground);
        promptColor = foregroundColor;
    }

    const SolidColorBrush background(backgroundColor);
    view.surface.Background(background);
    view.historyView.SetColors(foregroundColor, promptColor);
    view.editor.SetAppearance(kShellFonts[appearance.font], backgroundColor, foregroundColor, palette.syntax, highContrast);
    view.prompt.Foreground(SolidColorBrush(promptColor));
}

}
