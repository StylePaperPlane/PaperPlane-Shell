#pragma once

#include <memory>
#include "Application/CoreGateway.h"

namespace rpc::ui {

// UI and callbacks exchange values with the worker. PipeClient and its
// blocking calls are confined to the worker; no XAML object crosses this seam.
class CoreConnection final : public CoreGateway {
public:
    CoreConnection();
    ~CoreConnection() override;
    CoreConnection(const CoreConnection&) = delete;
    CoreConnection& operator=(const CoreConnection&) = delete;

    void Post(CoreRequest request) override;
    std::vector<CoreUpdate> Drain() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
