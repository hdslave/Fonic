// SPDX-License-Identifier: MIT
#include "skin_preference.h"

#include <mutex>

#ifndef _WIN32
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits.h>
#include <strings.h>
#include <unistd.h>
#endif

namespace fonic::appearance
{
namespace
{
// CLAP serializes entry calls, but screens of different instances can have different main threads.
unsigned users = 0;
std::mutex screenMutex;
Preference preference;
bool loaded = false;

#ifndef _WIN32
char path[PATH_MAX]{};

void setPath(const char* binary)
{
    // Keep the preference in Plugins itself. The Fonic/ package is replaced on updates.
    path[0] = 0;
    if (!binary || binary[0] != '/') return;
    const char* root = nullptr;
    for (const char* p = binary; p; p = std::strchr(p+1, '/'))
        if (!strncasecmp(p, "/Plugins/", 9)) root = p+9;
    if (!root) return;

    constexpr char file[] = ".fonic-skin";
    const auto n = static_cast<size_t>(root - binary);
    if (n + sizeof file > sizeof path) return;
    std::memcpy(path, binary, n);
    std::memcpy(path+n, file, sizeof file);
}

constexpr char desktop[] = "desktop\n", classic[] = "classic\n";
constexpr size_t length = sizeof desktop - 1;
static_assert(sizeof desktop == sizeof classic);

tpl::Skin readSkin()
{
    if (!path[0]) return tpl::Skin::Classic;
    const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return tpl::Skin::Classic;
    char bytes[length+1]; // Reject a valid prefix with trailing data.
    const auto n = read(fd, bytes, sizeof bytes);
    close(fd);
    return n == ssize_t(length) && !std::memcmp(bytes, desktop, length) ? tpl::Skin::Desktop : tpl::Skin::Classic;
}

bool writeSkin(tpl::Skin skin)
{
    if (!path[0]) return false;
    char tmp[PATH_MAX];
    const int n = std::snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
    if (n < 0 || n >= int(sizeof tmp)) return false;
    const int fd = mkstemp(tmp);
    if (fd < 0) return false;
    const char* text = skin == tpl::Skin::Desktop ? desktop : classic;
    const bool complete = write(fd, text, length) == ssize_t(length) && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (complete && closed && std::rename(tmp, path) == 0) return true;
    unlink(tmp);
    return false;
}
#else
// The Windows development build has no SP-16 stick.
void setPath(const char*) {}
tpl::Skin readSkin() { return tpl::Skin::Classic; }
bool writeSkin(tpl::Skin) { return false; }
#endif
} // namespace

void init(const char* pluginPath)
{
    if (users++ == 0) setPath(pluginPath);
}

void deinit()
{
    if (users && --users == 0)
    {
        preference = {};
        loaded = false;
    }
}

Preference current()
{
    std::lock_guard<std::mutex> lock(screenMutex);
    if (!loaded)
    {
        preference.skin = readSkin();
        loaded = true;
    }
    return preference;
}

Preference choose(tpl::Skin skin)
{
    std::lock_guard<std::mutex> lock(screenMutex);
    if (!loaded || skin != preference.skin || preference.unsaved)
    {
        preference = {skin, !writeSkin(skin)};
        loaded = true;
    }
    return preference;
}
} // namespace fonic::appearance
