// SPDX-License-Identifier: MIT
#pragma once

#include <clap/clap.h>

#include <cstdint>

namespace fonic
{
constexpr uint32_t kPresetValues = 23; // the sound; the snap parameters came later and are not in a preset

// A bundled preset: load key (stable once released), display name, category as a preset-discovery feature,
// one stored value per parameter in the enum order of fonic.cpp.
struct Preset
{
    const char* key;
    const char* name;
    const char* category;
    double values[kPresetValues];
};
extern const Preset kPresets[];
extern const uint32_t kPresetCount;
extern const clap_preset_discovery_factory_t kPresetDiscoveryFactory;
} // namespace fonic
