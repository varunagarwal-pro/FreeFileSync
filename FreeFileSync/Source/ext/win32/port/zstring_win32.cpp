// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 zstring implementation   *
// * Zone-3 Sovereign Extension (Unicode Normalization & Uppercase via Win32)  *
// *****************************************************************************
#include <zen/zstring.h>
#include "win32_common.h"
#include <winnls.h>

Zstring getUnicodeNormalForm(const Zstring& str, UnicodeNormalForm form)
{
    if (str.empty())
        return str;

    const std::wstring wide = ffs_win32::utf8ToWide(std::string_view(str.data(), str.size()));
    if (wide.empty())
        return str;

    const NORM_FORM normForm = (form == UnicodeNormalForm::nfc) ? NormalizationC : NormalizationD;

    if (::IsNormalizedString(normForm, wide.data(), static_cast<int>(wide.size())) == TRUE)
        return str;

    int estLen = ::NormalizeString(normForm, wide.data(), static_cast<int>(wide.size()), nullptr, 0);
    if (estLen <= 0)
        return str;

    std::wstring norm(static_cast<size_t>(estLen), L'\0');
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const int actual = ::NormalizeString(normForm, wide.data(), static_cast<int>(wide.size()),
                                             norm.data(), static_cast<int>(norm.size()));
        if (actual > 0)
        {
            norm.resize(static_cast<size_t>(actual));
            return ffs_win32::wideToZstring(norm);
        }
        if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            return str;
        norm.resize(norm.size() * 2 + 16);
    }
    return str;
}

Zstring getUpperCase(const Zstring& str)
{
    if (str.empty())
        return str;

    const Zstring normUtf8 = getUnicodeNormalForm(str, UnicodeNormalForm::nfc);
    const std::wstring wide = ffs_win32::utf8ToWide(std::string_view(normUtf8.data(), normUtf8.size()));
    if (wide.empty())
        return normUtf8;

    const int needed = ::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                                       wide.data(), static_cast<int>(wide.size()),
                                       nullptr, 0, nullptr, nullptr, 0);
    if (needed <= 0)
        return normUtf8;

    std::wstring upper(static_cast<size_t>(needed), L'\0');
    const int written = ::LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                                        wide.data(), static_cast<int>(wide.size()),
                                        upper.data(), needed, nullptr, nullptr, 0);
    if (written <= 0)
        return normUtf8;

    upper.resize(static_cast<size_t>(written));
    return ffs_win32::wideToZstring(upper);
}

namespace
{
std::weak_ordering compareWide(const Zstring& lhs, const Zstring& rhs, DWORD flags)
{
    const Zstring lhsNorm = getUnicodeNormalForm(lhs, UnicodeNormalForm::nfc);
    const Zstring rhsNorm = getUnicodeNormalForm(rhs, UnicodeNormalForm::nfc);
    const std::wstring wl = ffs_win32::utf8ToWide(std::string_view(lhsNorm.data(), lhsNorm.size()));
    const std::wstring wr = ffs_win32::utf8ToWide(std::string_view(rhsNorm.data(), rhsNorm.size()));

    const int cmp = ::CompareStringEx(LOCALE_NAME_INVARIANT, flags,
                                      wl.data(), static_cast<int>(wl.size()),
                                      wr.data(), static_cast<int>(wr.size()),
                                      nullptr, nullptr, 0);
    if (cmp == CSTR_LESS_THAN)
        return std::weak_ordering::less;
    if (cmp == CSTR_GREATER_THAN)
        return std::weak_ordering::greater;
    if (cmp == CSTR_EQUAL)
        return std::weak_ordering::equivalent;
    // Fallback to deterministic ordinal comparison on CompareStringEx error to preserve strict weak ordering.
    return wl <=> wr;
}
} // namespace

std::weak_ordering compareNoCase(const Zstring& lhs, const Zstring& rhs)
{
    return compareWide(lhs, rhs, NORM_IGNORECASE);
}

bool equalNoCase(const Zstring& lhs, const Zstring& rhs)
{
    return compareNoCase(lhs, rhs) == std::weak_ordering::equivalent;
}

std::weak_ordering compareNatural(const Zstring& lhs, const Zstring& rhs)
{
    return compareWide(lhs, rhs, NORM_IGNORECASE | SORT_DIGITSASNUMBERS);
}
