#include "portable_paths.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <zen/extra_log.h>
#include <zen/file_access.h>
#include <zen/file_path.h>
#include <zen/sys_info.h>

using namespace zen;

namespace
{
Zstring getExeDirPath()
{
    try
    {
        const Zstring processPath = getProcessPath();
        if (const auto parent = getParentFolderPath(processPath))
            return *parent;
    }
    catch (const FileError&) {}
    return Zstring();
}

Zstring getInstallRootPath()
{
    const Zstring exeDir = getExeDirPath();
    if (exeDir.empty())
        return exeDir;

    // Standard FFS layout puts binaries in <InstallDir>/Bin/<exe> or <InstallDir>/<exe>
    const Zstring dirName = getItemName(exeDir);
    if (dirName == Zstr("Bin") || dirName == Zstr("bin"))
    {
        if (const auto parent = getParentFolderPath(exeDir))
            return *parent;
    }
    return exeDir;
}
} // namespace

bool ext::isPortableMode()
{
    static const bool portable = []() -> bool
    {
        if (const char* envVal = std::getenv("FFS_PORTABLE"))
        {
            std::string lower(envVal);
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower == "1" || lower == "true" || lower == "yes" || lower == "on")
                return true;
            if (lower == "0" || lower == "false" || lower == "no" || lower == "off")
                return false;
        }

        const Zstring exeDir      = getExeDirPath();
        const Zstring installRoot = getInstallRootPath();

        auto hasMarker = [](const Zstring& dir) -> bool
        {
            if (dir.empty())
                return false;
            try
            {
                if (itemExists(appendPath(dir, Zstr("portable.flag"))))
                    return true;
                if (itemExists(appendPath(appendPath(dir, Zstr("Data")), Zstr("GlobalSettings.xml"))))
                    return true;
            }
            catch (const FileError&) {}
            return false;
        };

        return hasMarker(exeDir) || (installRoot != exeDir && hasMarker(installRoot));
    }();
    return portable;
}

Zstring ext::getPortableConfigDirPath()
{
    static const Zstring dataDir = []() -> Zstring
    {
        const Zstring installRoot = getInstallRootPath();
        if (installRoot.empty())
            return Zstring(); // Never fall back to creating a relative ./Data directory in arbitrary CWD

        const Zstring targetDir = appendPath(installRoot, Zstr("Data"));
        try
        {
            createDirectoryIfMissingRecursion(targetDir);
        }
        catch (const FileError& e)
        {
            logExtraError(e.toString());
        }
        return targetDir;
    }();
    return dataDir;
}
