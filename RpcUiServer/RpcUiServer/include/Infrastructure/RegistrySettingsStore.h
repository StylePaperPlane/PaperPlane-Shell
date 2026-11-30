#pragma once

#include "Application/SettingsStore.h"

namespace rpc::ui {

class RegistrySettingsStore final : public SettingsStore {
public:
    Appearance LoadAppearance() const override;
    bool SaveAppearance(const Appearance& appearance) override;
    GeneralPreferences LoadGeneralPreferences() const override;
    bool SaveGeneralPreferences(const GeneralPreferences& preferences) override;
    bool IsAutoStartEnabled() const override;
    bool SetAutoStartEnabled(bool enabled) override;
};

}
