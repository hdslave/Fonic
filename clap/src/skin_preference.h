// SPDX-License-Identifier: MIT
#pragma once

#include "canvas.h"

namespace fonic::appearance
{
struct Preference
{
    tpl::Skin skin = tpl::Skin::Classic;
    bool unsaved = false;
};

// Paired CLAP entry calls. No file access during plug-in discovery.
void init(const char* pluginPath);
void deinit();

// Screen main thread only. Presets, project state and the voice never touch these.
Preference current();
Preference choose(tpl::Skin skin);
} // namespace fonic::appearance
