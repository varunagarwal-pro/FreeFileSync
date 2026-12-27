// *****************************************************************************
// * FreeFileSync Modern Portable Fork — Zone-3 Sovereign Extension            *
// * GitHub Releases Update Checker (replaces upstream api.freefilesync.org)   *
// * Copyright (C) Varun Agarwal (@varunagarwal-pro) — AGPLv3                  *
// *****************************************************************************
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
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
constexpr const char* kReleasesLatestUrl  = "https://github.com/varunagarwal-pro/FreeFileSync/releases/latest";
constexpr const char* kReleasesApiUrl     = "https://api.github.com/repos/varunagarwal-pro/FreeFileSync/releases/latest";
constexpr const char* kAllowedUrlPrefix   = "https://github.com/varunagarwal-pro/FreeFileSync/releases/";
constexpr size_t      kMaxResponseBytes   = 1024 * 1024; // 1 MiB cap on GitHub Releases JSON
constexpr size_t      kMaxReleaseNotesLen = 8192;

struct ReleaseInfo
{
    std::string  version;      // normalized dotted numeric version, e.g. "14.14" or "14.15.1"
    std::wstring releaseNotes; // unescaped release body text
    std::wstring htmlUrl;      // validated GitHub release page URL
};

namespace detail
{
inline bool parseHex4(std::string_view json, size_t pos, unsigned int& outCp)
{
    if (pos + 4 > json.size())
        return false;
    unsigned int cp = 0;
    for (size_t k = 0; k < 4; ++k)
    {
        const char h = json[pos + k];
        cp <<= 4;
        if (h >= '0' && h <= '9')      cp |= static_cast<unsigned int>(h - '0');
        else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
        else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
        else return false;
    }
    outCp = cp;
    return true;
}

inline void appendUtf8(unsigned int cp, std::string& out)
{
    if (cp < 0x80)
        out.push_back(static_cast<char>(cp));
    else if (cp < 0x800)
    {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else if (cp < 0x10000)
    {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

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
                {
                    unsigned int cp = 0;
                    if (!parseHex4(json, i, cp))
                        return false;
                    i += 4;

                    // Properly decode UTF-16 surrogate pairs (e.g. emoji in release notes)
                    if (cp >= 0xD800 && cp <= 0xDBFF)
                    {
                        if (i + 2 > json.size() || json[i] != '\\' || json[i + 1] != 'u')
                            return false;
                        unsigned int low = 0;
                        if (!parseHex4(json, i + 2, low) || low < 0xDC00 || low > 0xDFFF)
                            return false;
                        i += 6;
                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    }
                    else if (cp >= 0xDC00 && cp <= 0xDFFF)
                    {
                        return false; // unexpected lone low surrogate
                    }
                    if (cp == 0)
                        return false; // reject embedded NUL
                    appendUtf8(cp, out);
                    break;
                }
                default:
                    out.push_back(esc);
                    break;
            }
        }
        else
        {
            if (c == '\0')
                return false;
            out.push_back(c);
        }
    }
    return false;
}

inline void skipWhitespace(std::string_view json, size_t& i)
{
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n'))
        ++i;
}

inline bool isJsonValueDelimiter(std::string_view json, size_t pos) noexcept
{
    if (pos >= json.size())
        return true;
    const char c = json[pos];
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '}' || c == ']';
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
            if (depth == 0)
                return std::nullopt;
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

inline std::optional<bool> extractJsonBool(std::string_view json, std::string_view targetKey)
{
    int depth = 0;
    size_t i = 0;
    while (i < json.size())
    {
        const char c = json[i];
        if (c == '{' || c == '[') { ++depth; ++i; }
        else if (c == '}' || c == ']')
        {
            if (depth == 0)
                return std::nullopt;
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
                    ++i;
                    skipWhitespace(json, i);
                    if (str == targetKey)
                    {
                        const std::string_view rest = json.substr(i);
                        if (rest.starts_with("true") && isJsonValueDelimiter(json, i + 4))
                            return true;
                        if (rest.starts_with("false") && isJsonValueDelimiter(json, i + 5))
                            return false;
                        return std::nullopt;
                    }
                }
            }
        }
        else
            ++i;
    }
    return std::nullopt;
}

inline bool isAllowedReleaseUrl(std::string_view url)
{
    if (!url.starts_with(kAllowedUrlPrefix))
        return false;
    if (url.find("..") != std::string_view::npos)
        return false;
    for (unsigned char c : url)
        if (c <= 0x20 || c == 0x7F || c == '\\')
            return false;
    return true;
}

inline std::wstring sanitizeReleaseNotes(const std::string& utf8Body)
{
    const std::wstring raw = zen::utfTo<std::wstring>(utf8Body);
    std::wstring clean;
    clean.reserve(std::min(raw.size(), kMaxReleaseNotesLen));
    for (wchar_t ch : raw)
    {
        if (clean.size() >= kMaxReleaseNotesLen)
        {
            clean.append(L"\n...");
            break;
        }
        const uint32_t cp = static_cast<uint32_t>(ch);
        // Strip ASCII control chars (keep \n and \t) and Unicode bidi override/isolate controls
        if ((cp < 0x20 && cp != '\n' && cp != '\t') || cp == 0x7F ||
            (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069))
            continue;
        clean.push_back(ch);
    }
    return clean;
}

inline std::string normalizeVersionTag(std::string_view tag, char sep)
{
    size_t start = 0;
    if (start < tag.size() && (tag[start] == 'v' || tag[start] == 'V'))
        ++start;

    std::string ver;
    size_t pos = start;
    while (pos < tag.size())
    {
        const char c = tag[pos];
        if (std::isdigit(static_cast<unsigned char>(c)) || c == sep)
        {
            ver.push_back(c);
            ++pos;
        }
        else
            break;
    }

    // Reject prerelease suffixes (e.g. -rc1, -beta, -alpha, -dev); allow our -portable tag suffix
    const std::string_view suffix = tag.substr(pos);
    if (!suffix.empty() && suffix != "-portable")
        return {};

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

inline std::string fetchLatestVersion(const Zstring& userAgent,
                                       char versionSep,
                                       const Zstring& caCertFilePath) //throw zen::SysError
{
    if (caCertFilePath.empty())
        throw zen::SysError(L"Missing CA certificate bundle for TLS-verified update check.");

    std::string json;
    {
        auto resp = zen::sendHttpGet(
            zen::utfTo<Zstring>(std::string(kReleasesApiUrl)),
            userAgent,
            caCertFilePath); //throw SysError
        const size_t blockSize = resp.getBlockSize();
        std::string chunk(blockSize > 0 ? blockSize : 65536, '\0');
        for (;;)
        {
            const size_t n = resp.tryRead(chunk.data(), chunk.size(), nullptr /*notifyUnbufferedIO*/);
            if (n == 0)
                break;
            if (json.size() + n > kMaxResponseBytes)
                throw zen::SysError(L"GitHub Releases response exceeded maximum allowed size.");
            json.append(chunk.data(), n);
        }
    }

    const auto prereleaseOpt = detail::extractJsonBool(json, "prerelease");
    if (!prereleaseOpt.has_value())
        throw zen::SysError(L"GitHub Releases response did not contain a valid \"prerelease\" field.");
    if (*prereleaseOpt)
        throw zen::SysError(L"Ignoring GitHub prerelease entry.");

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
        info.releaseNotes = detail::sanitizeReleaseNotes(*bodyOpt);
    if (const auto urlOpt = detail::extractJsonString(json, "html_url");
        urlOpt && detail::isAllowedReleaseUrl(*urlOpt))
    {
        info.htmlUrl = zen::utfTo<std::wstring>(*urlOpt);
    }

    {
        std::lock_guard<std::mutex> lock(detail::cacheMutex());
        detail::cachedRelease() = std::move(info);
    }
    return version;
}
} // namespace ext::github_updater
