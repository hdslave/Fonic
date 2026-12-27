// SPDX-License-Identifier: MIT
//
// The .clap file's one exported symbol, clap_entry (SPEC 1, Format and binary): hands out the plug-in factory.
#include "fonic.h"
#include "presets.h"
#include "skin_preference.h"

#include <cstring>

namespace
{
uint32_t pluginCount(const clap_plugin_factory_t*) { return 1; }

const clap_plugin_descriptor_t* pluginDescriptor(const clap_plugin_factory_t*, uint32_t index)
{
    return index == 0 ? &fonic::kDescriptor : nullptr;
}

// Each instance owns its sound and controls. Only the screen appearance is shared.
const clap_plugin_t* createPlugin(const clap_plugin_factory_t*, const clap_host_t* host, const char* id)
{
    if (! host || ! id || ! clap_version_is_compatible(host->clap_version) || std::strcmp(id, fonic::kDescriptor.id))
        return nullptr;
    return fonic::create(host);
}

const clap_plugin_factory_t kPluginFactory = {pluginCount, pluginDescriptor, createPlugin};

bool entryInit(const char* path)
{
    fonic::appearance::init(path);
    return true;
}
void entryDeinit() { fonic::appearance::deinit(); }

const void* entryFactory(const char* id)
{
    if (! std::strcmp(id, CLAP_PLUGIN_FACTORY_ID))
        return &kPluginFactory;
#ifndef FONIC_DIAG_NO_PRESETS
    if (! std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID) || ! std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT))
        return &fonic::kPresetDiscoveryFactory;
#endif
    return nullptr;
}
} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entryInit, entryDeinit, entryFactory};
