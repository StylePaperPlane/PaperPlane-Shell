#include "pch.h"
#include "Views/RingColorPicker.h"

#include <array>
#include <limits>

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;

namespace {

// Ring and channel arrangement adapted from the Logitech settings picker.
void ArrangeChannels(IControlProtected const& parts, wchar_t const* panelName,
    std::array<wchar_t const*, 3> const& channels) {
    auto panel = parts.GetTemplateChild(panelName).try_as<Grid>();
    if (!panel) return;
    std::array<TextBlock, 3> labels{nullptr, nullptr, nullptr};
    std::array<TextBox, 3> inputs{nullptr, nullptr, nullptr};
    for (std::size_t i = 0; i < channels.size(); ++i) {
        const std::wstring prefix = channels[i];
        labels[i] = parts.GetTemplateChild(prefix + L"Label").try_as<TextBlock>();
        inputs[i] = parts.GetTemplateChild(prefix + L"TextBox").try_as<TextBox>();
        if (!labels[i] || !inputs[i]) return;
    }
    panel.RowDefinitions().Clear();
    panel.ColumnDefinitions().Clear();
    panel.RowDefinitions().Append(RowDefinition());
    panel.RowDefinitions().Append(RowDefinition());
    panel.Margin({0, 12, 0, 0});
    panel.ColumnSpacing(8);
    panel.RowSpacing(4);
    for (int column = 0; column < 3; ++column) {
        panel.ColumnDefinitions().Append(ColumnDefinition());
        auto label = labels[column];
        auto field = inputs[column];
        label.Margin({});
        field.Margin({});
        field.MinWidth(0);
        field.Width(std::numeric_limits<double>::quiet_NaN());
        field.HorizontalAlignment(HorizontalAlignment::Stretch);
        Grid::SetColumn(label, column);
        Grid::SetRow(label, 0);
        Grid::SetColumn(field, column);
        Grid::SetRow(field, 1);
    }
}

}

Windows::Foundation::IAsyncOperation<bool> PickColor(
    FrameworkElement root, hstring title, Windows::UI::Color initial,
    std::shared_ptr<Windows::UI::Color> selection) {
    ColorPicker picker;
    picker.Color(initial);
    picker.Style(root.Resources().Lookup(box_value(L"ShellColorPickerStyle")).as<Style>());
    Automation::AutomationProperties::SetAutomationId(picker, L"ShellColorPicker");
    picker.Loaded([](auto const& sender, auto const&) {
        const auto control = sender.template as<ColorPicker>();
        control.ApplyTemplate();
        const auto parts = control.template as<IControlProtected>();
        ArrangeChannels(parts, L"RgbPanel", {L"Red", L"Green", L"Blue"});
        ArrangeChannels(parts, L"HsvPanel", {L"Hue", L"Saturation", L"Value"});
    });
    ScrollViewer scroll;
    scroll.Content(picker);
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);

    ContentDialog dialog;
    dialog.XamlRoot(root.XamlRoot());
    dialog.RequestedTheme(root.ActualTheme());
    dialog.Title(box_value(title));
    dialog.Content(scroll);
    dialog.PrimaryButtonText(L"应用");
    dialog.CloseButtonText(L"取消");
    if (co_await dialog.ShowAsync() != ContentDialogResult::Primary) co_return false;
    *selection = picker.Color();
    co_return true;
}

}
