#pragma once

#include <wx/app.h>
#include <wx/string.h>

namespace ext::ui_modernizer
{
// Installs a global wxEventFilter on the application to apply the theme-aware
// Fluent 2 design system (surface colors, contrast-checked typography, sizer
// spacing, DWM dark title bars on Windows 11, and [Portable] badge) to every
// wxFrame and wxDialog without modifying upstream UI code.
void install(wxApp& app, const wxString& appDisplayName);

// Re-applies the active Fluent 2 Light/Dark palette to all currently open
// top-level frames and dialogs (called on live theme switches).
void refreshTheme();
} // namespace ext::ui_modernizer
