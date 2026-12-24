#include "pch.h"
#include "Views/WindowNavigation.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <wil/resource.h>

#include "Views/EntranceMotion.h"
#include "Views/SessionIcon.h"
#include "Views/WindowDialogs.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace Controls;

namespace {

hstring FormatOnlineTime(std::uint64_t seconds) {
    std::tm local{};
    const auto time = static_cast<std::time_t>(seconds);
    if (!seconds || localtime_s(&local, &time) != 0) return L"—";
    wchar_t text[32]{};
    wcsftime(text, std::size(text), L"%Y-%m-%d %H:%M:%S", &local);
    return hstring{text};
}

}

WindowNavigation::WindowNavigation(FrameworkElement root, std::shared_ptr<HostWorkspace> workspace,
    std::shared_ptr<WindowDialogs> dialogs)
    : root_(std::move(root)), workspace_(std::move(workspace)), dialogs_(std::move(dialogs)),
      navigation_(Find<NavigationView>(L"Navigation")), homeItem_(Find<NavigationViewItem>(L"HomeItem")),
      settingsItem_(Find<NavigationViewItem>(L"SettingsItem")), hostList_(Find<ListView>(L"HostList")),
      openButton_(Find<Button>(L"OpenButton")) {
    navigationChanged_ = navigation_.SelectionChanged(auto_revoke,
        [this](const auto&, const NavigationViewSelectionChangedEventArgs& args) {
            SelectPage(args.SelectedItem().try_as<NavigationViewItem>());
        });
    hostSelectionChanged_ = hostList_.SelectionChanged(auto_revoke, [this](const auto&, const auto&) { UpdateOpenButton(); });
    openClicked_ = openButton_.Click(auto_revoke, [this](const auto&, const auto&) { OpenHost(SelectedHost()); });
}

void WindowNavigation::ShowHome() { navigation_.SelectedItem(homeItem_); }

void WindowNavigation::SelectPage(NavigationViewItem item) {
    const bool animate = activeItem_ && activeItem_ != item;
    activeItem_ = item;
    const bool settings = item == settingsItem_;
    const bool shell = item && item != homeItem_ && !settings && item.Tag();
    const auto title = Find<TextBlock>(L"WorkspaceTitle");
    const auto home = Find<FrameworkElement>(L"HomePage");
    const auto settingsPage = Find<FrameworkElement>(L"SettingsPage");
    const auto session = Find<ContentPresenter>(L"SessionPage");
    title.Text(settings ? L"设置" : L"PaperPlane Remote Shell");
    title.Visibility(shell ? Visibility::Collapsed : Visibility::Visible);
    home.Visibility(!settings && !shell ? Visibility::Visible : Visibility::Collapsed);
    settingsPage.Visibility(settings ? Visibility::Visible : Visibility::Collapsed);
    session.Visibility(shell ? Visibility::Visible : Visibility::Collapsed);
    session.Content(nullptr);
    if (shell) {
        const auto id = to_string(unbox_value<hstring>(item.Tag()));
        if (const auto view = views_.find(id); view != views_.end()) {
            session.Content(view->second.view->Element());
            view->second.view->FocusInput();
        }
    }
    if (animate) {
        const auto page = settings ? settingsPage.as<UIElement>() : shell ? session.as<UIElement>() : home.as<UIElement>();
        PlayEntrance(page, 16, 0, std::chrono::milliseconds(180));
    }
}

std::string WindowNavigation::SelectedHost() const {
    const auto item = hostList_.SelectedItem().try_as<ListViewItem>();
    return item ? to_string(unbox_value<hstring>(item.Tag())) : std::string{};
}

void WindowNavigation::UpdateOpenButton() {
    const auto id = SelectedHost();
    const auto& clients = workspace_->Clients();
    const auto selected = std::ranges::find(clients, id, &ServerClientSnapshot::id);
    openButton_.IsEnabled(workspace_->State() == CoreState::Online &&
        selected != clients.end() && selected->authenticated && selected->asyncCommandsReady);
}

void WindowNavigation::RenderHosts() {
    const auto selected = SelectedHost();
    const auto rows = hostList_.Items();
    rows.Clear();
    const auto markup = root_.Resources().Lookup(box_value(L"HostRowTemplate")).as<DataTemplate>();
    for (const auto& client : workspace_->Clients()) {
        auto row = markup.LoadContent().as<FrameworkElement>();
        const auto name = DisplayText(client.DisplayName());
        row.FindName(L"HostName").as<TextBlock>().Text(name);
        row.FindName(L"HostAddress").as<TextBlock>().Text(DisplayText(client.ipAddress));
        const auto fingerprint = row.FindName(L"HostFingerprint").as<TextBlock>();
        fingerprint.Text(client.hostName.empty() ? hstring{L"—"} : DisplayText(client.id));
        ToolTipService::SetToolTip(fingerprint, box_value(fingerprint.Text()));
        auto details = "会话 #" + std::to_string(client.sessionIndex);
        if (!client.shellDirectory.workingDirectory.empty()) details += " · " + client.shellDirectory.workingDirectory;
        row.FindName(L"HostDetails").as<TextBlock>().Text(DisplayText(details));
        const hstring state = !client.authenticated ? L"离线"
            : client.asyncCommandsReady ? L"可连接" : L"正在等待命令通道";
        row.FindName(L"HostAvailability").as<TextBlock>().Text(state);
        const auto onlineTime = FormatOnlineTime(client.onlineSinceUnixSeconds);
        row.FindName(L"HostOnlineSince").as<TextBlock>().Text(onlineTime);
        ListViewItem item;
        item.Content(row);
        item.Tag(box_value(DisplayText(client.id)));
        item.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        item.DoubleTapped([weak = weak_from_this(), id = client.id](const auto&, const Input::DoubleTappedRoutedEventArgs& args) {
            args.Handled(true);
            if (const auto self = weak.lock()) self->OpenHost(id);
        });
        Automation::AutomationProperties::SetName(item,
            hstring{name + L"，" + DisplayText(client.ipAddress) + L"，" +
                fingerprint.Text() + L"，" + state + L"，上线时间 " + onlineTime});
        rows.Append(item);
        if (client.id == selected) hostList_.SelectedItem(item);
    }
}

void WindowNavigation::OpenHost(const std::string& id) {
    if (!workspace_->Open(id)) return;
    if (const auto existing = views_.find(id); existing != views_.end()) {
        navigation_.SelectedItem(existing->second.item);
        return;
    }

    const auto weak = weak_from_this();
    const auto name = workspace_->Tab(id)->name;
    auto view = std::make_unique<ShellView>(
        Application::Current().Resources().Lookup(box_value(L"ShellTemplate")).as<DataTemplate>(),
        DisplayText(name), ShellActions{
            [weak, id](std::string text) {
                if (auto self = weak.lock()) {
                    std::optional<std::uint32_t> seconds;
                    if (self->commandTimeout_) seconds = self->commandTimeout_;
                    const bool sent = self->workspace_->Send(id, std::move(text), seconds);
                    self->Render();
                    return sent;
                }
                return false;
            },
            [weak, id] {
                if (auto self = weak.lock()) {
                    if (const auto* tab = self->workspace_->Tab(id); tab && tab->CanSend() && !tab->Active()) {
                        self->ShowHome();
                    } else {
                        self->workspace_->Interrupt(id);
                    }
                    self->Render();
                }
            },
            [weak, id] {
                if (auto self = weak.lock()) {
                    self->workspace_->Clear(id);
                    self->Render();
                }
            },
            [weak, id] { if (auto self = weak.lock()) self->ConfirmDestroy(id); },
            [weak, id](TerminalSize size) {
                if (auto self = weak.lock()) self->workspace_->Resize(id, size);
            }
        });
    view->ApplyAppearance(appearance_, highContrast_);
    NavigationViewItem item;
    item.Tag(box_value(to_hstring(id)));
    item.Icon(MakeSessionIcon(name));
    Grid row;
    row.Width(140);
    row.ColumnDefinitions().Append(ColumnDefinition());
    ColumnDefinition closeColumn;
    closeColumn.Width(GridLengthHelper::Auto());
    row.ColumnDefinitions().Append(closeColumn);
    TextBlock label;
    label.Text(DisplayText(name));
    label.TextTrimming(TextTrimming::CharacterEllipsis);
    label.VerticalAlignment(VerticalAlignment::Center);
    row.Children().Append(label);
    Button close;
    close.Content(SymbolIcon(Symbol::Cancel));
    close.Style(root_.Resources().Lookup(box_value(L"SessionCloseStyle")).as<Style>());
    Automation::AutomationProperties::SetName(close, L"销毁会话");
    Automation::AutomationProperties::SetAutomationId(close, L"DestroySessionFromNavigation");
    ToolTipService::SetToolTip(close, box_value(L"销毁会话"));
    close.Click([weak, id](auto const&, auto const&) {
        if (auto self = weak.lock()) self->ConfirmDestroy(id);
    });
    Grid::SetColumn(close, 1);
    row.Children().Append(close);
    item.Content(row);
    Automation::AutomationProperties::SetName(item, DisplayText(name));
    Automation::AutomationProperties::SetAutomationId(item, L"HostShellPage");
    views_.emplace(id, OpenView{item, close, std::move(view)});
    navigation_.MenuItems().Append(item);
    navigation_.SelectedItem(item);
    Render();
}

void WindowNavigation::RemoveView(const std::string& id) {
    const auto found = views_.find(id);
    const auto item = found->second.item;
    if (navigation_.SelectedItem() == item) ShowHome();
    std::uint32_t index = 0;
    const auto items = navigation_.MenuItems();
    if (items.IndexOf(item, index)) items.RemoveAt(index);
    workspace_->Close(id);
    views_.erase(found);
}

fire_and_forget WindowNavigation::ConfirmDestroy(std::string client) {
    const auto* tab = workspace_->Tab(client);
    if (!tab || !tab->CanDestroy() || !dialogs_->TryOpen()) co_return;
    const auto lifetime = shared_from_this();
    const auto clearDialog = wil::scope_exit([this] { dialogs_->Dismissed(); });
    ContentDialog dialog;
    dialog.XamlRoot(root_.XamlRoot());
    dialog.RequestedTheme(root_.ActualTheme());
    dialog.Title(box_value(L"销毁此 Shell 会话？"));
    auto message = std::wstring(DisplayText(tab->name).c_str());
    message += tab->online && tab->ready
        ? L" 的 Shell 会退出，运行中的任务将结束。其他 Host 正在查看此会话时也会受到影响。"
        : L" 当前离线。销毁会移除此工作台中的会话页面。";
    TextBlock content;
    content.Text(message);
    content.TextWrapping(TextWrapping::Wrap);
    dialog.Content(content);
    dialog.PrimaryButtonText(L"销毁会话");
    dialog.CloseButtonText(L"取消");
    dialog.DefaultButton(ContentDialogButton::Close);
    const auto result = co_await dialog.ShowAsync();
    if (result == ContentDialogResult::Primary && !dialogs_->IsClosed()) {
        workspace_->Destroy(client);
        Render();
    }
}

void WindowNavigation::Render() {
    if (std::exchange(clientsRevision_, workspace_->ClientsRevision()) != workspace_->ClientsRevision()) RenderHosts();
    const auto empty = Find<TextBlock>(L"EmptyHosts");
    empty.Text(workspace_->State() == CoreState::Online ? L"等待主机上线…" : L"连接 Core 后查看主机");
    empty.Visibility(workspace_->Clients().empty() ? Visibility::Visible : Visibility::Collapsed);
    UpdateOpenButton();
    std::vector<std::string> destroyed;
    for (const auto& [id, item] : views_) {
        if (const auto* tab = workspace_->Tab(id)) {
            if (tab->destroyed) destroyed.push_back(id);
            else {
                item.close.IsEnabled(tab->CanDestroy());
                item.view->Render(*tab);
            }
        }
    }
    for (const auto& id : destroyed) RemoveView(id);
}

void WindowNavigation::ApplyAppearance(const Appearance& appearance, bool highContrast) {
    appearance_ = appearance;
    highContrast_ = highContrast;
    for (const auto& [id, item] : views_) item.view->ApplyAppearance(appearance_, highContrast_);
}

}
