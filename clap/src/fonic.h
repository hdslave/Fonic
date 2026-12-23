// SPDX-License-Identifier: MIT
#pragma once

#include <clap/clap.h>

namespace fonic
{
extern const clap_plugin_descriptor_t kDescriptor;
const clap_plugin_t* create(const clap_host_t* host);
} // namespace fonic
