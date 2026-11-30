#pragma once

#include <utility>

namespace rpc::ui::views {

// WinUI permits one ContentDialog per XamlRoot.
class WindowDialogs {
public:
    bool TryOpen() { return !closed_ && !std::exchange(open_, true); }
    void Dismissed() { open_ = false; }
    void Close() { closed_ = true; }
    bool IsClosed() const { return closed_; }

private:
    bool open_ = false;
    bool closed_ = false;
};

}
