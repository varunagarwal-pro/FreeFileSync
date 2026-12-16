// *****************************************************************************
// * FreeFileSync Modern Portable Fork - Native Win32 darkmode implementation  *
// * Zone-3 Sovereign Extension (Win10/11 AppsUseLightTheme + Fluent Refresh)  *
// * Copyright (C) Varun Agarwal - Licensed under GNU AGPLv3                   *
// *****************************************************************************
#include <wx+/darkmode.h>
#include "win32_common.h"
#include "../../ui_modernizer.h"
#include <wx/settings.h>

using namespace zen;

namespace
{
bool isWindowsDarkThemeActive()
{
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return false;
    ZEN_ON_SCOPE_EXIT(::RegCloseKey(hKey));

    DWORD val = 1;
    DWORD cbData = sizeof(val);
    if (::RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
                           reinterpret_cast<LPBYTE>(&val), &cbData) != ERROR_SUCCESS)
        return false;

    return val == 0;
}

ColorTheme globalActiveTheme = ColorTheme::System;
} // namespace

bool zen::darkModeAvailable()
{
    return true;
}

void zen::colorThemeInit(wxApp& app, ColorTheme colTheme)
{
    globalActiveTheme = colTheme;
#if wxCHECK_VERSION(3, 3, 0)
    app.SetAppearance(colTheme);
#else
    (void)app;
#endif
    ext::ui_modernizer::refreshTheme();
}

void zen::colorThemeCleanup()
{
}

bool zen::equalAppearance(ColorTheme colTheme1, ColorTheme colTheme2)
{
    auto resolve = [](ColorTheme t) -> bool
    {
        if (t == ColorTheme::Dark)
            return true;
        if (t == ColorTheme::Light)
            return false;
        return isWindowsDarkThemeActive();
    };
    return resolve(colTheme1) == resolve(colTheme2);
}

void zen::changeColorTheme(ColorTheme colTheme)
{
    const bool wasDark = !equalAppearance(globalActiveTheme, ColorTheme::Light);
    const bool nowDark = !equalAppearance(colTheme, ColorTheme::Light);
    globalActiveTheme = colTheme;

#if wxCHECK_VERSION(3, 3, 0)
    if (wxTheApp)
        wxTheApp->SetAppearance(colTheme);
#endif
    ext::ui_modernizer::refreshTheme();

    if (wasDark != nowDark)
        throw ErrorRestartRequired(_("Restart the application for the color theme change to take effect."));
}
