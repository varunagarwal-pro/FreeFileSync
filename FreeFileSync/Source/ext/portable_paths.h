#pragma once

#include <zen/zstring.h>

namespace ext
{
// Returns true if FreeFileSync is running in Portable Mode:
//   1. Environment variable FFS_PORTABLE=1 (or "true")
//   2. Presence of "portable.flag" next to the executable / install dir
//   3. Presence of "GlobalSettings.xml" directly in <InstallDir>/Data/
bool isPortableMode();

// Returns the active configuration directory:
//   - Portable mode: <InstallDir>/Data
//   - Standard mode: std::nullopt (caller falls back to OS user config dir)
zen::Zstring getPortableConfigDirPath();
} // namespace ext
