#include "ui_modernizer.h"
#include "portable_paths.h"
#include <algorithm>
#include <wx+/color_tools.h>
#include <wx+/dc.h>
#include <wx+/image_tools.h>
#include <zen/format_unit.h>
#include <zen/time.h>

#include <atomic>
#include <memory>
#include <unordered_set>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/combobox.h>
#include <wx/dialog.h>
#include <wx/eventfilter.h>
#include <wx/frame.h>
#include <wx/listbox.h>
#include <wx/notebook.h>
#include <wx/panel.h>
#include <wx/radiobut.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toplevel.h>

#ifdef _WIN32
#include "win32/win32_hal.h"
#endif

namespace
{
struct FluentPalette
{
    wxColour canvas;        // Recessed chrome / sidebar / window frame
    wxColour surface;       // Elevated grid / card / input background
    wxColour surfaceSubtle; // Toolbar / header / secondary strip
    wxColour border;        // Crisp 1px hairline divider
    wxColour textPrimary;   // Main readable ink
    wxColour textMuted;     // Secondary metadata / placeholders
    wxColour accent;        // Fluent Cobalt / Azure
    bool     isDark = false;
};

std::atomic<int>& getThemeModeStorage()
{
    static std::atomic<int> mode{static_cast<int>(ext::ui_modernizer::ThemeMode::system)};
    return mode;
}

bool computeIsDark()
{
    const auto mode = static_cast<ext::ui_modernizer::ThemeMode>(getThemeModeStorage().load(std::memory_order_relaxed));
    if (mode == ext::ui_modernizer::ThemeMode::dark)
        return true;
    if (mode == ext::ui_modernizer::ThemeMode::light)
        return false;
    return wxSystemSettings::GetAppearance().AreAppsDark();
}

FluentPalette getActivePalette()
{
    if (computeIsDark())
    {
        return {
            wxColour(0x18, 0x1C, 0x24), // #181C24 Recessed Deep Obsidian Chrome / Sidebar
            wxColour(0x1E, 0x22, 0x2B), // #1E222B Elevated Slate Grid & Input Surface
            wxColour(0x25, 0x2A, 0x36), // #252A36 Subtle Toolbar / Header Surface
            wxColour(0x2E, 0x34, 0x42), // #2E3442 Crisp Hairline Border
            wxColour(0xE8, 0xEC, 0xF4), // #E8ECF4 Primary Ink
            wxColour(0x8E, 0x98, 0xAC), // #8E98AC Muted Metadata / Placeholders
            wxColour(0x3B, 0x82, 0xF6), // #3B82F6 Fluent Cobalt Azure
            true
        };
    }
    return {
        wxColour(0xF1, 0xF4, 0xF8), // #F1F4F8 Neutral Recessed Slate Chrome / Sidebar
        wxColour(0xFF, 0xFF, 0xFF), // #FFFFFF Elevated Crisp White Surface
        wxColour(0xE9, 0xEE, 0xF5), // #E9EEF5 Subtle Toolbar / Header Surface
        wxColour(0xD8, 0xDF, 0xEA), // #D8DFEA Crisp Hairline Border
        wxColour(0x16, 0x1B, 0x26), // #161B26 Primary Ink
        wxColour(0x5B, 0x65, 0x77), // #5B6577 Muted Metadata / Placeholders
        wxColour(0x0F, 0x6C, 0xBD), // #0F6CBD Fluent Cobalt
        false
    };
}

void styleWindowTree(wxWindow* win, const FluentPalette& pal, bool forceRestyle)
{
    if (!win)
        return;

    // Preserve explicit custom-tinted pills/badges marked with a custom window name
    const wxString winName = win->GetName();
    if (winName == wxT("ffs_accent_badge"))
        return;

    if (dynamic_cast<wxDialog*>(win) || dynamic_cast<wxFrame*>(win))
    {
        win->SetBackgroundColour(pal.canvas);
        win->SetForegroundColour(pal.textPrimary);
    }
    else if (dynamic_cast<wxNotebook*>(win))
    {
        win->SetBackgroundColour(pal.canvas);
        win->SetForegroundColour(pal.textPrimary);
    }
    else if (dynamic_cast<wxPanel*>(win) || dynamic_cast<wxScrolledWindow*>(win))
    {
        const wxColour curBg = win->GetBackgroundColour();
        if (forceRestyle || !curBg.IsOk() ||
            curBg == wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE) ||
            curBg == wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW))
        {
            win->SetBackgroundColour(winName == wxT("ffs_toolbar_surface") ? pal.surfaceSubtle : pal.canvas);
        }
        win->SetForegroundColour(pal.textPrimary);
    }
    else if (auto* st = dynamic_cast<wxStaticText*>(win))
    {
        const wxColour curFg = st->GetForegroundColour();
        if (forceRestyle || !curFg.IsOk() ||
            curFg == wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT) ||
            curFg == wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT))
        {
            st->SetForegroundColour(pal.textPrimary);
        }
    }
    else if (dynamic_cast<wxTextCtrl*>(win) || dynamic_cast<wxListBox*>(win) || dynamic_cast<wxComboBox*>(win))
    {
        win->SetBackgroundColour(pal.surface);
        win->SetForegroundColour(pal.textPrimary);
    }
    else if (dynamic_cast<wxCheckBox*>(win) || dynamic_cast<wxRadioButton*>(win) || dynamic_cast<wxStaticBox*>(win))
    {
        win->SetForegroundColour(pal.textPrimary);
    }

    for (wxWindow* child : win->GetChildren())
        styleWindowTree(child, pal, forceRestyle);
}

std::unordered_set<wxTopLevelWindow*>& getStyledWindowsSet()
{
    static std::unordered_set<wxTopLevelWindow*> s;
    return s;
}

void applyModernStyle(wxTopLevelWindow* tlw, bool forceRestyle)
{
    if (!tlw)
        return;

    auto& styledWindows = getStyledWindowsSet();
    if (!forceRestyle && styledWindows.contains(tlw))
        return;
    styledWindows.insert(tlw);

    const FluentPalette pal = getActivePalette();
    styleWindowTree(tlw, pal, forceRestyle);

    // Subtle [Portable] indicator in main window title when running in portable mode
    if (ext::isPortableMode() && dynamic_cast<wxFrame*>(tlw))
    {
        const wxString title = tlw->GetTitle();
        if (!title.empty() && !title.Contains(wxT("[Portable]")))
            tlw->SetTitle(title + wxT(" [Portable]"));
    }

#ifdef _WIN32
    ext::win32::applyDwmTheme(tlw->GetHandle(), pal.isDark);
#endif

    tlw->Refresh();
}

class FluentUiEventFilter final : public wxEventFilter
{
public:
    int FilterEvent(wxEvent& event) override
    {
        if (!wxTheApp)
            return Event_Skip;
        const wxEventType type = event.GetEventType();
        if (type == wxEVT_SHOW)
        {
            if (auto* tlw = dynamic_cast<wxTopLevelWindow*>(event.GetEventObject()))
                if (!tlw->IsBeingDeleted())
                    applyModernStyle(tlw, false);
        }
        else if (type == wxEVT_DESTROY)
        {
            if (auto* tlw = dynamic_cast<wxTopLevelWindow*>(event.GetEventObject()))
                getStyledWindowsSet().erase(tlw);
        }
        else if (type == wxEVT_SYS_COLOUR_CHANGED)
        {
            if (ext::ui_modernizer::getThemeMode() == ext::ui_modernizer::ThemeMode::system)
                ext::ui_modernizer::refreshTheme();
        }
        return Event_Skip;
    }
};

struct FilterLifecycleGuard
{
    std::unique_ptr<FluentUiEventFilter> filter;
    ~FilterLifecycleGuard()
    {
        if (filter)
            wxEvtHandler::RemoveFilter(filter.get());
    }
};

FilterLifecycleGuard& getFilterGuard()
{
    static FilterLifecycleGuard guard;
    return guard;
}
} // namespace

void ext::ui_modernizer::install(wxApp& /*app*/, const wxString& /*appDisplayName*/)
{
#ifdef _WIN32
    if (ext::isPortableMode())
    {
        if (const Zstring portableDir = ext::getPortableConfigDirPath(); !portableDir.empty())
            ext::win32::installCrashHandler(portableDir);
    }
#endif
    auto& guard = getFilterGuard();
    if (!guard.filter)
    {
        guard.filter = std::make_unique<FluentUiEventFilter>();
        wxEvtHandler::AddFilter(guard.filter.get());
    }
}

void ext::ui_modernizer::refreshTheme()
{
    for (wxWindow* w : wxTopLevelWindows)
    {
        if (auto* tlw = dynamic_cast<wxTopLevelWindow*>(w))
            applyModernStyle(tlw, true);
    }
}

bool ext::ui_modernizer::isDarkTheme()
{
    return computeIsDark();
}

ext::ui_modernizer::ThemeMode ext::ui_modernizer::getThemeMode()
{
    return static_cast<ThemeMode>(getThemeModeStorage().load(std::memory_order_relaxed));
}

void ext::ui_modernizer::setThemeMode(ThemeMode mode)
{
    getThemeModeStorage().store(static_cast<int>(mode), std::memory_order_relaxed);
    refreshTheme();
}

void ext::ui_modernizer::toggleThemeMode()
{
    const bool currentlyDark = computeIsDark();
    setThemeMode(currentlyDark ? ThemeMode::light : ThemeMode::dark);
}

wxColour ext::ui_modernizer::getSurfaceCanvas()   { return getActivePalette().canvas; }
wxColour ext::ui_modernizer::getSurfaceElevated() { return getActivePalette().surface; }
wxColour ext::ui_modernizer::getSurfaceSubtle()   { return getActivePalette().surfaceSubtle; }
wxColour ext::ui_modernizer::getBorderColor()     { return getActivePalette().border; }
wxColour ext::ui_modernizer::getTextPrimary()     { return getActivePalette().textPrimary; }
wxColour ext::ui_modernizer::getTextMuted()       { return getActivePalette().textMuted; }
wxColour ext::ui_modernizer::getAccentColor()     { return getActivePalette().accent; }

wxColour ext::ui_modernizer::getActionAccentColor(ActionBadgeKind kind)
{
    const bool dark = computeIsDark();
    switch (kind)
    {
        case ActionBadgeKind::createRight:
        case ActionBadgeKind::createLeft:  return dark ? wxColour{0x2e, 0x9e, 0x61} : wxColour{0x18, 0x7e, 0x48}; // emerald
        case ActionBadgeKind::updateRight:
        case ActionBadgeKind::updateLeft:  return dark ? wxColour{0x3b, 0x82, 0xf6} : wxColour{0x19, 0x62, 0xc2}; // cobalt blue
        case ActionBadgeKind::remove:      return dark ? wxColour{0xe0, 0x55, 0x61} : wxColour{0xc4, 0x2b, 0x39}; // crimson
        case ActionBadgeKind::conflict:    return dark ? wxColour{0xd9, 0x9b, 0x26} : wxColour{0xb8, 0x78, 0x08}; // amber
        case ActionBadgeKind::equal:
        case ActionBadgeKind::none:        return getTextMuted();
    }
    return getTextMuted();
}

std::wstring ext::ui_modernizer::formatCompactIsoTime(std::time_t utcTime)
{
    if (const zen::TimeComp loc = zen::getLocalTime(utcTime); loc != zen::TimeComp())
    {
        const std::wstring iso = zen::utfTo<std::wstring>(zen::formatTime(Zstr("%Y-%m-%d %H:%M:%S"), loc));
        if (!iso.empty())
            return iso;
    }
    return zen::formatUtcToLocalTime(utcTime);
}

void ext::ui_modernizer::drawCompactActionBadge(wxDC& dc, const wxRect& rect, ActionBadgeKind kind, bool active, bool enabled, int alignment)
{
    const bool dark = computeIsDark();

    wxString glyph;
    wxColour borderCol;
    wxColour fillCol;
    wxColour glyphCol;
    bool drawPill = true;

    switch (kind)
    {
        case ActionBadgeKind::createRight:
        case ActionBadgeKind::createLeft:
            glyph     = kind == ActionBadgeKind::createRight ? wxT("\u2192") : wxT("\u2190");
            borderCol = getActionAccentColor(kind);
            fillCol   = dark ? wxColour{0x15, 0x3b, 0x27} : wxColour{0xd9, 0xf5, 0xe4};
            glyphCol  = dark ? wxColour{0x5e, 0xe2, 0x98} : wxColour{0x0f, 0x63, 0x37};
            break;

        case ActionBadgeKind::updateRight:
        case ActionBadgeKind::updateLeft:
            glyph     = kind == ActionBadgeKind::updateRight ? wxT("\u2192") : wxT("\u2190");
            borderCol = getActionAccentColor(kind);
            fillCol   = dark ? wxColour{0x17, 0x2e, 0x52} : wxColour{0xdc, 0xeb, 0xff};
            glyphCol  = dark ? wxColour{0x7b, 0xb2, 0xff} : wxColour{0x12, 0x4c, 0x9c};
            break;

        case ActionBadgeKind::remove:
            glyph     = wxT("\u2212");
            borderCol = getActionAccentColor(kind);
            fillCol   = dark ? wxColour{0x42, 0x1a, 0x20} : wxColour{0xfd, 0xde, 0xe1};
            glyphCol  = dark ? wxColour{0xff, 0x85, 0x8f} : wxColour{0xa6, 0x1e, 0x2a};
            break;

        case ActionBadgeKind::conflict:
            glyph     = wxT("\u26a0");
            borderCol = getActionAccentColor(kind);
            fillCol   = dark ? wxColour{0x3f, 0x2f, 0x11} : wxColour{0xfe, 0xf1, 0xc7};
            glyphCol  = dark ? wxColour{0xf6, 0xc3, 0x44} : wxColour{0x8f, 0x5b, 0x00};
            break;

        case ActionBadgeKind::equal:
            glyph    = wxT("=");
            glyphCol = getTextMuted();
            drawPill = false;
            break;

        case ActionBadgeKind::none:
            glyph    = wxT("\u2014");
            glyphCol = getTextMuted();
            drawPill = false;
            break;
    }

    if (!active || !enabled)
    {
        const wxColour muted = getTextMuted();
        borderCol = muted;
        fillCol   = getSurfaceSubtle();
        glyphCol  = muted;
    }

    const int pillW = std::min(rect.width - zen::dipToWxsize(4), zen::dipToWxsize(26));
    const int pillH = std::min(rect.height - zen::dipToWxsize(4), zen::dipToWxsize(18));
    if (pillW <= 4 || pillH <= 4)
        return;

    int px = rect.x + (rect.width - pillW) / 2;
    if ((alignment & wxALIGN_LEFT) && !(alignment & wxALIGN_CENTER_HORIZONTAL))
        px = rect.x + zen::dipToWxsize(2);
    else if ((alignment & wxALIGN_RIGHT) && !(alignment & wxALIGN_CENTER_HORIZONTAL))
        px = rect.x + rect.width - pillW - zen::dipToWxsize(2);
    const int py = rect.y + (rect.height - pillH) / 2;

    if (drawPill)
    {
        wxDCPenChanger   pen(dc, wxPen(borderCol, zen::dipToWxsize(1)));
        wxDCBrushChanger brush(dc, wxBrush(fillCol));
        dc.DrawRoundedRectangle(px, py, pillW, pillH, zen::dipToWxsize(4));
    }

    wxDCFontChanger       font(dc, dc.GetFont().Bold());
    wxDCTextColourChanger txtCol(dc, glyphCol);
    const wxSize ext = dc.GetTextExtent(glyph);
    dc.DrawText(glyph, px + (pillW - ext.x) / 2, py + (pillH - ext.y) / 2);
}

wxImage ext::ui_modernizer::generateFilterPillImage(const wxString& label, int itemCount, const wxFont& baseFont, const wxColour& accentCol, bool pressed)
{
    const bool dark = computeIsDark();
    const wxColour fillCol   = pressed ? accentCol : getSurfaceSubtle();
    const wxColour borderCol = pressed ? accentCol : getBorderColor();
    const wxColour textCol   = pressed
        ? (zen::relativeLuminance(fillCol) < 0.45 ? wxColour{0xff, 0xff, 0xff} : wxColour{0x12, 0x16, 0x1f})
        : getTextMuted();

    const wxColour chipBg = pressed
        ? (dark ? wxColour{0x0f, 0x13, 0x1a} : wxColour{0xff, 0xff, 0xff})
        : getSurfaceCanvas();
    const wxColour chipFg = pressed
        ? (dark ? wxColour{0xf0, 0xf4, 0xfc} : wxColour{0x16, 0x1b, 0x26})
        : getTextMuted();

    wxImage imgLabel = zen::createImageFromText(label, pressed ? baseFont.Bold() : baseFont, textCol);
    wxImage imgCount = zen::createImageFromText(zen::formatNumber(itemCount), baseFont.Bold(), chipFg);
    if (!imgLabel.IsOk() || !imgCount.IsOk())
        return zen::rectangleImage({zen::dipToScreen(48), zen::dipToScreen(22)}, fillCol, borderCol, zen::dipToScreen(1));

    const wxSize chipSz = imgCount.GetSize() + wxSize(zen::dipToScreen(10), zen::dipToScreen(4));
    wxImage imgChip = zen::layOver(zen::rectangleImage(chipSz, chipBg), imgCount, wxALIGN_CENTER);

    wxImage imgContent = zen::stackImages(imgLabel, imgChip, zen::ImageStackLayout::horizontal, zen::ImageStackAlignment::center, zen::dipToScreen(6));
    const wxSize pillSz(imgContent.GetWidth() + zen::dipToScreen(16),
                        std::max(imgContent.GetHeight() + zen::dipToScreen(8), zen::dipToScreen(24)));

    wxImage imgPill = zen::rectangleImage(pillSz, fillCol, borderCol, zen::dipToScreen(1));
    return zen::layOver(imgPill, imgContent, wxALIGN_CENTER);
}
