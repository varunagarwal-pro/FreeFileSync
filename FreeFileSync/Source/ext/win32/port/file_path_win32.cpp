// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 file_path implementation *
// * Zone-3 Sovereign Extension (Drive, UNC, Extended \\?\ Paths)              *
// *****************************************************************************
#include <zen/file_path.h>
#include <zen/string_tools.h>
#include "win32_common.h"

using namespace zen;

namespace
{
bool isAsciiAlpha(Zchar c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
} // namespace

std::optional<PathComponents> zen::parsePathComponents(const Zstring& itemPath)
{
    Zstring path = itemPath;
    for (Zchar& c : path)
        if (c == '/')
            c = '\\';

    // Handle extended UNC: \\?\UNC\server\share[\rel]
    if (startsWith(path, Zstr("\\\\?\\UNC\\")))
    {
        const size_t restPos = 8;
        const size_t slash1 = path.find('\\', restPos);
        if (slash1 == Zstring::npos || slash1 == restPos)
            return std::nullopt;
        const size_t slash2 = path.find('\\', slash1 + 1);
        if (slash2 == Zstring::npos)
            return PathComponents{path, Zstring()};
        Zstring rel = path.substr(slash2 + 1);
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{path.substr(0, slash2), rel};
    }

    // Handle extended local: \\?\C:\...
    if (startsWith(path, Zstr("\\\\?\\")) && path.size() >= 6 && isAsciiAlpha(path[4]) && path[5] == ':')
    {
        Zstring root = path.substr(0, 6) + Zstr("\\");
        Zstring rel = (path.size() > 7 && path[6] == '\\') ? path.substr(7) : Zstring();
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{root, rel};
    }

    // Handle standard UNC: \\server\share[\rel]
    if (startsWith(path, Zstr("\\\\")))
    {
        const size_t slash1 = path.find('\\', 2);
        if (slash1 == Zstring::npos || slash1 == 2)
            return std::nullopt;
        const size_t slash2 = path.find('\\', slash1 + 1);
        if (slash2 == Zstring::npos)
            return PathComponents{path, Zstring()};
        Zstring rel = path.substr(slash2 + 1);
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{path.substr(0, slash2), rel};
    }

    // Handle standard drive letter: C:\... or C:
    if (path.size() >= 2 && isAsciiAlpha(path[0]) && path[1] == ':')
    {
        Zstring root = path.substr(0, 2) + Zstr("\\");
        Zstring rel;
        if (path.size() > 2)
            rel = (path[2] == '\\') ? path.substr(3) : path.substr(2);
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{root, rel};
    }

    return std::nullopt;
}

std::optional<Zstring> zen::getParentFolderPath(const Zstring& itemPath)
{
    const auto comp = parsePathComponents(itemPath);
    if (!comp || comp->relPath.empty())
        return std::nullopt;

    const size_t lastSep = comp->relPath.rfind(FILE_NAME_SEPARATOR);
    if (lastSep == Zstring::npos)
        return comp->rootPath;

    return appendPath(comp->rootPath, comp->relPath.substr(0, lastSep));
}

Zstring zen::getFileExtension(const ZstringView filePath)
{
    const ZstringView fileName = afterLast(filePath, FILE_NAME_SEPARATOR, IfNotFoundReturn::all);
    const ZstringView ext = afterLast(fileName, Zstr('.'), IfNotFoundReturn::none);
    return Zstring(ext);
}

Zstring zen::appendSeparator(Zstring path)
{
    if (!path.empty() && path.back() != FILE_NAME_SEPARATOR && path.back() != '/')
        path += FILE_NAME_SEPARATOR;
    return path;
}

bool zen::isValidRelPath(const ZstringView relPath)
{
    if (relPath.empty())
        return true;
    if (relPath.front() == '\\' || relPath.front() == '/' ||
        relPath.back()  == '\\' || relPath.back()  == '/')
        return false;
    return relPath.find(Zstr("\\\\")) == ZstringView::npos &&
           relPath.find(Zstr("//"))   == ZstringView::npos;
}

Zstring zen::appendPath(const Zstring& basePath, const Zstring& relPath)
{
    if (relPath.empty())
        return basePath;
    if (basePath.empty())
        return relPath;
    return appendSeparator(basePath) + relPath;
}

std::weak_ordering zen::compareNativePath(const Zstring& lhs, const Zstring& rhs)
{
    const std::wstring wl = ffs_win32::utf8ToWide(std::string_view(lhs.data(), lhs.size()));
    const std::wstring wr = ffs_win32::utf8ToWide(std::string_view(rhs.data(), rhs.size()));
    const int cmp = ::CompareStringOrdinal(wl.data(), static_cast<int>(wl.size()),
                                           wr.data(), static_cast<int>(wr.size()),
                                           TRUE /*bIgnoreCase*/);
    if (cmp == CSTR_LESS_THAN)
        return std::weak_ordering::less;
    if (cmp == CSTR_GREATER_THAN)
        return std::weak_ordering::greater;
    return std::weak_ordering::equivalent;
}

std::optional<Zstring> zen::getEnvironmentVar(const ZstringView name)
{
    const std::wstring wname = ffs_win32::utf8ToWide(std::string_view(name.data(), name.size()));
    const DWORD needed = ::GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (needed == 0)
        return std::nullopt;

    std::wstring val(needed, L'\0');
    const DWORD written = ::GetEnvironmentVariableW(wname.c_str(), val.data(), needed);
    if (written == 0)
        return std::nullopt;
    val.resize(written);
    return ffs_win32::wideToZstring(val);
}
