#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace rpc::ui {

class CommandHistory {
public:
    void Record(std::string command);
    std::optional<std::string_view> Navigate(bool older, std::string_view draft);

private:
    std::deque<std::string> entries_;
    std::optional<std::size_t> position_;
    std::string draft_;
};

}
