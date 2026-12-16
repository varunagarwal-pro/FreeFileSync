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

    const ZstringView sv(path.data(), path.size());

    // Handle extended UNC: \\?\UNC\server\share[\rel]
    if (startsWith(path, Zstr("\\\\?\\UNC\\")))
    {
        const size_t restPos = 8;
        const size_t slash1 = sv.find('\\', restPos);
        if (slash1 == ZstringView::npos || slash1 == restPos)
            return std::nullopt;
        const size_t slash2 = sv.find('\\', slash1 + 1);
        if (slash2 == ZstringView::npos)
            return PathComponents{path, Zstring()};
        Zstring rel(sv.substr(slash2 + 1));
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{Zstring(sv.substr(0, slash2)), rel};
    }

    // Handle extended local: \\?\C:\...
    if (startsWith(path, Zstr("\\\\?\\")) && path.size() >= 6 && isAsciiAlpha(path[4]) && path[5] == ':')
    {
        Zstring root = Zstring(sv.substr(0, 6)) + Zstr("\\");
        Zstring rel = (path.size() > 7 && path[6] == '\\') ? Zstring(sv.substr(7)) : Zstring();
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{root, rel};
    }

    // Handle standard UNC: \\server\share[\rel]
    if (startsWith(path, Zstr("\\\\")))
    {
        const size_t slash1 = sv.find('\\', 2);
        if (slash1 == ZstringView::npos || slash1 == 2)
            return std::nullopt;
        const size_t slash2 = sv.find('\\', slash1 + 1);
        if (slash2 == ZstringView::npos)
            return PathComponents{path, Zstring()};
        Zstring rel(sv.substr(slash2 + 1));
        trim(rel, TrimSide::right, [](Zchar c) { return c == '\\'; });
        return PathComponents{Zstring(sv.substr(0, slash2)), rel};
    }

    // Handle standard drive letter: C:\... or C:
    if (path.size() >= 2 && isAsciiAlpha(path[0]) && path[1] == ':')
    {
        Zstring root = Zstring(sv.substr(0, 2)) + Zstr("\\");
        Zstring rel;
        if (path.size() > 2)
            rel = (path[2] == '\\') ? Zstring(sv.substr(3)) : Zstring(sv.substr(2));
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

    const ZstringView relSv(comp->relPath.data(), comp->relPath.size());
    const size_t lastSep = relSv.rfind(FILE_NAME_SEPARATOR);
    if (lastSep == ZstringView::npos)
        return comp->rootPath;

    return appendPath(comp->rootPath, Zstring(relSv.substr(0, lastSep)));
}

Zstring zen::getFileExtension(const ZstringView filePath)
{
    const ZstringView fileName = afterLast(filePath, FILE_NAME_SEPARATOR, IfNotFoundReturn::all);
    const ZstringView ext = afterLast(fileName, Zstr('.'), IfNotFoundReturn::none);
    return Zstring(ext);
}

Zstring zen::appendSeparator(Zstring path)
{
    if (!path.empty() && path[path.size() - 1] != FILE_NAME_SEPARATOR && path[path.size() - 1] != '/')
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
