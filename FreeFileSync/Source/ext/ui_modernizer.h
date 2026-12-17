#pragma once

#include <wx/app.h>
#include <wx/colour.h>
#include <wx/string.h>

namespace ext::ui_modernizer
{
enum class ThemeMode
{
    system,
    dark,
    light
};

// Installs a global wxEventFilter on the application to apply the theme-aware
// Fluent 2 design system (surface colors, contrast-checked typography, sizer
// spacing, DWM dark title bars on Windows 11, and [Portable] badge) to every
// wxFrame and wxDialog without modifying upstream UI code.
void install(wxApp& app, const wxString& appDisplayName);

// Re-applies the active Fluent 2 Light/Dark palette to all currently open
// top-level frames and dialogs (called on live theme switches).
void refreshTheme();

// Runtime theme state & manual Dark/Light override controls
bool      isDarkTheme();
ThemeMode getThemeMode();
void      setThemeMode(ThemeMode mode);
void      toggleThemeMode();

// Shared Fluent 2 surface & semantic palette tokens
wxColour getSurfaceCanvas();   // Recessed chrome / sidebar / window frame
wxColour getSurfaceElevated(); // Elevated grid / input surface
wxColour getSurfaceSubtle();   // Toolbar / header / secondary strip
wxColour getBorderColor();     // Crisp 1px hairline divider
wxColour getTextPrimary();     // Main readable ink
wxColour getTextMuted();       // Secondary metadata / placeholders
wxColour getAccentColor();     // Fluent cobalt / azure accent
} // namespace ext::ui_modernizer
