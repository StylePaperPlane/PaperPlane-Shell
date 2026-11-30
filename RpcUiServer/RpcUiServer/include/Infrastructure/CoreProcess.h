#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>

namespace rpc::ui {

class CoreProcessError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

class CoreProcess {
public:
    CoreProcess();
    ~CoreProcess();
    bool EnsureRunning(std::string_view pipe, std::uint16_t port, std::stop_token stop);
    bool IsOwnedAndRunning() const;
    void Stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::optional<std::string> OpenConsoleHost();

}
