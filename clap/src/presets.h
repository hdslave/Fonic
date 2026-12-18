// SPDX-License-Identifier: MIT
#pragma once

#include <clap/clap.h>

#include <cstdint>

namespace mini
{
// A bundled preset: load key (stable once released), display name, category as a preset-discovery feature,
// one stored value per parameter in the enum order of minitonic.cpp.
struct Preset
{
    const char* key;
    const char* name;
    const char* category;
    double values[23];
};
extern const Preset kPresets[];
extern const uint32_t kPresetCount;
extern const clap_preset_discovery_factory_t kPresetDiscoveryFactory;
} // namespace mini
