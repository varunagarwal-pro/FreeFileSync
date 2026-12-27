// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 resolve_path             *
// * Zone-3 Sovereign Extension (%ENVVAR%, [VolumeName], GetFullPathNameW)     *
// *****************************************************************************
#include <zen/resolve_path.h>
#include <zen/file_path.h>
#include <zen/string_tools.h>
#include <zen/time.h>
#include <zen/sys_info.h>
#include "win32_common.h"
#include <shlobj.h>

using namespace zen;

namespace
{
std::optional<Zstring> expandBuiltInMacro(const Zstring& macroName)
{
    const TimeComp tc = getLocalTime();
    if (equalAsciiNoCase(macroName, "time"))       return formatTime(Zstr("%H%M%S"), tc);
    if (equalAsciiNoCase(macroName, "date"))       return formatTime(formatIsoDateTag, tc);
    if (equalAsciiNoCase(macroName, "timestamp"))  return formatTime(Zstr("%Y-%m-%d %H%M%S"), tc);
    if (equalAsciiNoCase(macroName, "year"))       return formatTime(Zstr("%Y"), tc);
    if (equalAsciiNoCase(macroName, "month"))      return formatTime(Zstr("%m"), tc);
    if (equalAsciiNoCase(macroName, "day"))        return formatTime(Zstr("%d"), tc);
    if (equalAsciiNoCase(macroName, "hour"))       return formatTime(Zstr("%H"), tc);
    if (equalAsciiNoCase(macroName, "min"))        return formatTime(Zstr("%M"), tc);
    if (equalAsciiNoCase(macroName, "sec"))        return formatTime(Zstr("%S"), tc);
    if (equalAsciiNoCase(macroName, "weekday"))    return formatTime(Zstr("%A"), tc);

    if (equalAsciiNoCase(macroName, "csidl_desktop"))
    {
        PWSTR p = nullptr;
        if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &p)) && p)
        {
            ZEN_ON_SCOPE_EXIT(::CoTaskMemFree(p));
            return ffs_win32::wideToZstring(p);
        }
    }
    if (equalAsciiNoCase(macroName, "csidl_documents") || equalAsciiNoCase(macroName, "csidl_personal"))
    {
        PWSTR p = nullptr;
        if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p)) && p)
        {
            ZEN_ON_SCOPE_EXIT(::CoTaskMemFree(p));
            return ffs_win32::wideToZstring(p);
        }
    }
    if (equalAsciiNoCase(macroName, "csidl_downloads"))
    {
        try { return getUserDownloadsPath(); } catch (const FileError&) {}
    }

    return getEnvironmentVar(macroName);
}

Zstring expandVolumeName(const Zstring& pathPhrase)
{
    if (pathPhrase.size() < 3 || pathPhrase[0] != '[')
        return pathPhrase;

    const ZstringView sv(pathPhrase.data(), pathPhrase.size());
    const size_t closeBracket = sv.find(']', 1);
    if (closeBracket == ZstringView::npos)
        return pathPhrase;

    const ZstringView targetVolLabel = sv.substr(1, closeBracket - 1);
    const Zstring rest(sv.substr(closeBracket + 1));
    const std::wstring wTarget = ffs_win32::utf8ToWide(targetVolLabel);

    wchar_t volName[MAX_PATH] = {};
    HANDLE hFind = ::FindFirstVolumeW(volName, MAX_PATH);
    if (hFind == INVALID_HANDLE_VALUE)
        return pathPhrase;
    ZEN_ON_SCOPE_EXIT(::FindVolumeClose(hFind));

    do
    {
        wchar_t labelBuf[MAX_PATH] = {};
        if (::GetVolumeInformationW(volName, labelBuf, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0))
        {
            if (::CompareStringOrdinal(labelBuf, -1, wTarget.c_str(), -1, TRUE) == CSTR_EQUAL)
            {
                DWORD chars = 0;
                ::GetVolumePathNamesForVolumeNameW(volName, nullptr, 0, &chars);
                if (chars > 0)
                {
                    std::wstring mountPaths(chars, L'\0');
                    if (::GetVolumePathNamesForVolumeNameW(volName, mountPaths.data(), chars, &chars) && !mountPaths.empty())
                    {
                        std::wstring firstMount(mountPaths.c_str());
                        while (!firstMount.empty() && firstMount.back() == L'\\')
                            firstMount.pop_back();
                        return ffs_win32::wideToZstring(firstMount) + rest;
                    }
                }
            }
        }
    } while (::FindNextVolumeW(hFind, volName, MAX_PATH));

    return pathPhrase;
}
} // namespace

Zstring zen::expandMacros(const Zstring& text)
{
    const ZstringView sv(text.data(), text.size());
    Zstring output;
    size_t pos = 0;
    while (pos < sv.size())
    {
        const size_t pct1 = sv.find('%', pos);
        if (pct1 == ZstringView::npos)
        {
            output.append(sv.data() + pos, sv.size() - pos);
            break;
        }
        output.append(sv.data() + pos, pct1 - pos);
        const size_t pct2 = sv.find('%', pct1 + 1);
        if (pct2 == ZstringView::npos)
        {
            output.append(sv.data() + pct1, sv.size() - pct1);
            break;
        }

        const Zstring name(sv.substr(pct1 + 1, pct2 - pct1 - 1));
        if (!name.empty())
        {
            if (const auto val = expandBuiltInMacro(name))
                output += *val;
            else
                output.append(sv.data() + pct1, pct2 - pct1 + 1);
        }
        else
            output += Zstr("%%");

        pos = pct2 + 1;
    }
    return output;
}

Zstring zen::getResolvedFilePath(const Zstring& pathPhrase)
{
    Zstring path = expandMacros(pathPhrase);
    trim(path);
    if (path.empty())
        return {};

    for (Zchar& c : path)
        if (c == '/')
            c = '\\';

    path = expandVolumeName(path);

    // Strip redundant trailing backslashes (except drive roots "C:\" and "\\?\C:\")
    const size_t minRootLen = (path.size() >= 7 && path.rfind(Zstr("\\\\?\\"), 0) == 0 && path[5] == ':') ? 7 : 3;
    while (path.size() > minRootLen && path[path.size() - 1] == '\\')
        path.pop_back();

    // Resolve relative paths via GetFullPathNameW
    if (!parsePathComponents(path))
    {
        const std::wstring w = ffs_win32::utf8ToWide(std::string_view(path.data(), path.size()));
        const DWORD needed = ::GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
        if (needed > 0)
        {
            std::wstring full(needed, L'\0');
            const DWORD written = ::GetFullPathNameW(w.c_str(), needed, full.data(), nullptr);
            if (written > 0 && written < needed)
            {
                full.resize(written);
                path = ffs_win32::wideToZstring(full);
            }
        }
    }

    return path;
}

std::vector<Zstring> zen::getPathPhraseAliases(const Zstring& itemPath)
{
    std::vector<Zstring> aliases;
    if (itemPath.empty())
        return aliases;

    const ZstringView itemSv(itemPath.data(), itemPath.size());

    // Suggest %USERPROFILE% alias if inside user home
    try
    {
        const Zstring home = getUserHome();
        if (!home.empty() && itemSv.size() >= home.size() &&
            (itemSv.size() == home.size() || itemSv[home.size()] == '\\') &&
            compareNativePath(Zstring(itemSv.substr(0, home.size())), home) == std::weak_ordering::equivalent)
        {
            aliases.push_back(Zstr("%USERPROFILE%") + Zstring(itemSv.substr(home.size())));
        }
    }
    catch (const FileError&) {}

    // Suggest [VolumeName] alias if drive has a label
    if (itemSv.size() >= 3 && itemSv[1] == ':' && itemSv[2] == '\\')
    {
        const std::wstring rootW = ffs_win32::utf8ToWide(itemSv.substr(0, 3));
        wchar_t volLabel[MAX_PATH] = {};
        if (::GetVolumeInformationW(rootW.c_str(), volLabel, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) &&
            volLabel[0] != L'\0')
        {
            aliases.push_back(Zstr("[") + ffs_win32::wideToZstring(volLabel) + Zstr("]") + Zstring(itemSv.substr(2)));
        }
    }

    return aliases;
}

Zstring zen::makePathPhrase(const Zstring& itemPath)
{
    return itemPath;
}
