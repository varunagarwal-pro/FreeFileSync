// *****************************************************************************
// * This file is part of the FreeFileSync project. It is distributed under    *
// * GNU General Public License: https://www.gnu.org/licenses/gpl-3.0          *
// * Copyright (C) Zenju (zenju AT freefilesync DOT org) - All Rights Reserved *
// *****************************************************************************

#include "darkmode.h"
#include "../FreeFileSync/Source/ext/ui_modernizer.h"
#include <zen/sys_version.h>
#include <wx/settings.h>
#include <wx/window.h>
#include "color_tools.h"
    #include <gtk/gtk.h>

using namespace zen;


bool zen::darkModeAvailable()
{
    return true;

}


namespace
{
#if wxCHECK_VERSION(3, 3, 4)
class SysColorsHook : public wxColorHook
{
public:
    wxColor getColor(wxSystemColour index) const override
    {
        if (index == wxSYS_COLOUR_GRAYTEXT)
            return colGreyTextEnhContrast_;
        return wxSystemSettingsNative::GetColour(index);
    }

private:
    const wxColor colGreyTextEnhContrast_ =
        enhanceContrast(wxSystemSettingsNative::GetColour(wxSYS_COLOUR_GRAYTEXT),
                        wxSystemSettingsNative::GetColour(wxSYS_COLOUR_WINDOW), 4.5);
};
#endif

std::optional<bool> globalDefaultThemeIsDark;
}


void zen::colorThemeInit(wxApp& app, ColorTheme colTheme) //throw FileError
{
#if wxCHECK_VERSION(3, 3, 4)
    assert(!refGlobalColorHook());
#endif
    assert(wxTopLevelWindows.empty());

    globalDefaultThemeIsDark = wxSystemSettings::GetAppearance().AreAppsDark();
#if wxCHECK_VERSION(3, 3, 4)
    ZEN_ON_SCOPE_EXIT(if (!refGlobalColorHook()) refGlobalColorHook() = std::make_unique<SysColorsHook>());
#endif

    if (colTheme != ColorTheme::System && darkModeAvailable())
        changeColorTheme(colTheme); //throw (ErrorRestartRequired), FileError
    ext::ui_modernizer::refreshTheme();
}


void zen::colorThemeCleanup()
{
#if wxCHECK_VERSION(3, 3, 4)
    assert(refGlobalColorHook());
    refGlobalColorHook().reset();
#endif
}


bool zen::equalAppearance(ColorTheme colTheme1, ColorTheme colTheme2)
{
    if (colTheme1 == ColorTheme::System) colTheme1 = *globalDefaultThemeIsDark ? ColorTheme::Dark : ColorTheme::Light;
    if (colTheme2 == ColorTheme::System) colTheme2 = *globalDefaultThemeIsDark ? ColorTheme::Dark : ColorTheme::Light;
    return colTheme1 == colTheme2;
}


void zen::changeColorTheme(ColorTheme colTheme) //throw ErrorRestartRequired, FileError
{
    if (colTheme == ColorTheme::System) //SetAppearance(System) isn't working reliably! surprise!?
        colTheme = *globalDefaultThemeIsDark ? ColorTheme::Dark : ColorTheme::Light;

    try
    {
        if (const wxApp::AppearanceResult rv = wxTheApp->SetAppearance(colTheme);
            rv != wxApp::AppearanceResult::Ok)
            assert(rv != wxApp::AppearanceResult::CannotChange), //unused since wx 3.3.4
                   throw SysError(formatSystemError("wxApp::SetAppearance", L"", L"" /*errorMsg*/));
                
#if wxCHECK_VERSION(3, 3, 4)
        refGlobalColorHook() = std::make_unique<SysColorsHook>();
#endif
        ext::ui_modernizer::refreshTheme();
    }
    catch (const SysError& e) { throw FileError(_("Failed to update the color theme."), e.toString()); }
}
