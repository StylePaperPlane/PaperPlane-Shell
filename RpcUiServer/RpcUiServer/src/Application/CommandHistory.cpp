#include "Application/CommandHistory.h"

#include <utility>

namespace rpc::ui {

void CommandHistory::Record(std::string command) {
    position_.reset();
    draft_.clear();
    if (command.find_first_not_of(" \t\r\n") == std::string::npos) return;
    constexpr std::size_t maxEntries = 1024;
    if (entries_.size() == maxEntries) entries_.pop_front();
    entries_.push_back(std::move(command));
}

std::optional<std::string_view> CommandHistory::Navigate(bool older, std::string_view draft) {
    if (entries_.empty()) return std::nullopt;
    if (!position_) {
        if (!older) return std::nullopt;
        draft_ = draft;
        position_ = entries_.size() - 1;
    } else if (older) {
        if (*position_ == 0) return std::nullopt;
        --*position_;
    } else if (++*position_ == entries_.size()) {
        position_.reset();
        return draft_;
    }
    return entries_[*position_];
}

}
