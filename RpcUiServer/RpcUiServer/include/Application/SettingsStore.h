#pragma once

#include "Application/Appearance.h"
#include "Application/GeneralPreferences.h"

namespace rpc::ui {

class SettingsStore {
public:
    virtual ~SettingsStore() = default;
    virtual Appearance LoadAppearance() const = 0;
    virtual bool SaveAppearance(const Appearance& appearance) = 0;
    virtual GeneralPreferences LoadGeneralPreferences() const = 0;
    virtual bool SaveGeneralPreferences(const GeneralPreferences& preferences) = 0;
    virtual bool IsAutoStartEnabled() const = 0;
    virtual bool SetAutoStartEnabled(bool enabled) = 0;
};

}
