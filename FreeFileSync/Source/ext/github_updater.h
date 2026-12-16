// *****************************************************************************
// * FreeFileSync Modern Portable Fork — Zone-3 Sovereign Extension            *
// * GitHub Releases Update Checker (replaces upstream api.freefilesync.org)   *
// * Copyright (C) Varun Agarwal (@varunagarwal-pro) — AGPLv3                  *
// *****************************************************************************
#pragma once

#include <algorithm>
#include <cctype>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <zen/http.h>
#include <zen/sys_error.h>
#include <zen/utf.h>
#include <zen/zstring.h>

namespace ext::github_updater
{
constexpr const char* kReleasesLatestUrl = "https://github.com/varunagarwal-pro/FreeFileSync/releases/latest";
constexpr const char* kReleasesApiUrl    = "https://api.github.com/repos/varunagarwal-pro/FreeFileSync/releases/latest";

struct ReleaseInfo
{
    std::string  version;      // normalized dotted numeric version, e.g. "14.14" or "14.15.1"
    std::wstring releaseNotes; // unescaped release body text
    std::wstring htmlUrl;      // release page URL
};

namespace detail
{
inline bool decodeJsonString(std::string_view json, size_t& i, std::string& out)
{
    if (i >= json.size() || json[i] != '"')
        return false;
    ++i; // skip opening quote
    out.clear();
    while (i < json.size())
    {
        const char c = json[i++];
        if (c == '"')
            return true;
        if (c == '\\' && i < json.size())
        {
            const char esc = json[i++];
            switch (esc)
            {
                case '"':  out.push_back('"');  break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/');  break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u':
                    if (i + 4 <= json.size())
                    {
                        unsigned int cp = 0;
                        bool validHex = true;
                        for (size_t k = 0; k < 4; ++k)
                        {
                            const char h = json[i + k];
                            cp <<= 4;
                            if (h >= '0' && h <= '9')      cp |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
                            else { validHex = false; break; }
                        }
                        if (validHex)
                        {
                            i += 4;
                            if (cp < 0x80)
                                out.push_back(static_cast<char>(cp));
                            else if (cp < 0x800)
                            {
                                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            }
                            else
                            {
                                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            }
                        }
                    }
                    break;
                default:
                    out.push_back(esc);
                    break;
            }
        }
        else
            out.push_back(c);
    }
    return false;
}

inline void skipWhitespace(std::string_view json, size_t& i)
{
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n'))
        ++i;
}

// Extracts a top-level string property from a JSON object (ignores nested objects/arrays and string values).
inline std::optional<std::string> extractJsonString(std::string_view json, std::string_view targetKey)
{
    int depth = 0;
    size_t i = 0;
    while (i < json.size())
    {
        const char c = json[i];
        if (c == '{' || c == '[')
        {
            ++depth;
            ++i;
        }
        else if (c == '}' || c == ']')
        {
            --depth;
            ++i;
        }
        else if (c == '"')
        {
            std::string str;
            if (!decodeJsonString(json, i, str))
                return std::nullopt;

            if (depth == 1)
            {
                skipWhitespace(json, i);
                if (i < json.size() && json[i] == ':')
                {
                    ++i; // consume ':'
                    skipWhitespace(json, i);
                    if (str == targetKey)
                    {
                        if (i < json.size() && json[i] == '"')
                        {
                            std::string val;
                            if (decodeJsonString(json, i, val))
                                return val;
                        }
                        return std::nullopt; // key matched, but value is null/non-string
                    }
                }
            }
        }
        else
        {
            ++i;
        }
    }
    return std::nullopt;
}

inline std::string normalizeVersionTag(std::string_view tag, char sep)
{
    size_t start = 0;
    while (start < tag.size() && !std::isdigit(static_cast<unsigned char>(tag[start])))
        ++start;

    std::string ver;
    for (size_t i = start; i < tag.size(); ++i)
    {
        const char c = tag[i];
        if (std::isdigit(static_cast<unsigned char>(c)) || c == sep)
            ver.push_back(c);
        else
            break;
    }
    while (!ver.empty() && ver.back() == sep)
        ver.pop_back();
    return ver;
}

inline std::mutex& cacheMutex()
{
    static std::mutex m;
    return m;
}

inline std::optional<ReleaseInfo>& cachedRelease()
{
    static std::optional<ReleaseInfo> info;
    return info;
}
} // namespace detail

inline std::wstring getDownloadPageUrl()
{
    std::lock_guard<std::mutex> lock(detail::cacheMutex());
    if (detail::cachedRelease() && !detail::cachedRelease()->htmlUrl.empty())
        return detail::cachedRelease()->htmlUrl;
    return zen::utfTo<std::wstring>(std::string(kReleasesLatestUrl));
}

inline std::wstring getCachedReleaseNotes()
{
    std::lock_guard<std::mutex> lock(detail::cacheMutex());
    if (detail::cachedRelease() && !detail::cachedRelease()->releaseNotes.empty())
        return detail::cachedRelease()->releaseNotes;
    return L"See full release notes on GitHub:\n" + zen::utfTo<std::wstring>(std::string(kReleasesLatestUrl));
}

inline std::string fetchLatestVersion(const Zstring& userAgent, char versionSep) //throw zen::SysError
{
    const std::string json = zen::sendHttpGet(
        zen::utfTo<Zstring>(std::string(kReleasesApiUrl)),
        userAgent,
        Zstring() /*caCertFilePath*/).readAll(nullptr /*notifyUnbufferedIO*/); //throw SysError

    const auto tagOpt = detail::extractJsonString(json, "tag_name");
    if (!tagOpt)
        throw zen::SysError(L"GitHub Releases response did not contain a valid \"tag_name\" field.");

    const std::string version = detail::normalizeVersionTag(*tagOpt, versionSep);
    if (version.empty() ||
        version.front() == versionSep ||
        version.back() == versionSep ||
        version.find(std::string(2, versionSep)) != std::string::npos)
        throw zen::SysError(L"Unexpected GitHub release tag: \"" + zen::utfTo<std::wstring>(*tagOpt) + L'"');

    ReleaseInfo info;
    info.version = version;
    if (const auto bodyOpt = detail::extractJsonString(json, "body"))
        info.releaseNotes = zen::utfTo<std::wstring>(*bodyOpt);
    if (const auto urlOpt = detail::extractJsonString(json, "html_url"))
        info.htmlUrl = zen::utfTo<std::wstring>(*urlOpt);

    {
        std::lock_guard<std::mutex> lock(detail::cacheMutex());
        detail::cachedRelease() = std::move(info);
    }
    return version;
}
} // namespace ext::github_updater
