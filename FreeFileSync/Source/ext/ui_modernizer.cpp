#include "ui_modernizer.h"
#include "portable_paths.h"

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
    wxColour canvas;        // Window / dialog background
    wxColour surface;       // Elevated card / input / list background
    wxColour surfaceSubtle; // Secondary panel / header strip
    wxColour border;        // Crisp 1px divider
    wxColour textPrimary;   // Main readable ink
    wxColour textMuted;     // Secondary metadata
    wxColour accent;        // Fluent Cobalt / Azure
    bool     isDark = false;
};

FluentPalette getActivePalette()
{
    const bool dark = wxSystemSettings::GetAppearance().AreAppsDark();
    if (dark)
    {
        return {
            wxColour(0x1B, 0x1E, 0x26), // #1B1E26 Deep Obsidian Canvas
            wxColour(0x23, 0x27, 0x32), // #232732 Elevated Slate Surface
            wxColour(0x2A, 0x2F, 0x3D), // #2A2F3D Subtle Surface
            wxColour(0x31, 0x37, 0x46), // #313746 Hairline Border
            wxColour(0xE8, 0xEC, 0xF4), // #E8ECF4 Primary Ink
            wxColour(0x98, 0xA2, 0xB5), // #98A2B5 Muted Metadata
            wxColour(0x4C, 0xA6, 0xFF), // #4CA6FF Fluent Azure
            true
        };
    }
    return {
        wxColour(0xF3, 0xF5, 0xF8), // #F3F5F8 Neutral Slate Canvas
        wxColour(0xFF, 0xFF, 0xFF), // #FFFFFF Elevated Card Surface
        wxColour(0xEE, 0xF1, 0xF6), // #EEF1F6 Subtle Surface
        wxColour(0xE2, 0xE7, 0xF0), // #E2E7F0 Crisp Border
        wxColour(0x18, 0x1C, 0x24), // #181C24 Primary Ink
        wxColour(0x5A, 0x64, 0x75), // #5A6475 Muted Metadata
        wxColour(0x0F, 0x6C, 0xBD), // #0F6CBD Fluent Cobalt
        false
    };
}

void styleWindowTree(wxWindow* win, const FluentPalette& pal)
{
    if (!win)
        return;

    // Preserve explicit custom-drawn grids/graphs while harmonizing standard containers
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
        // Only override default unstyled panels; leave intentionally tinted banners intact
        const wxColour curBg = win->GetBackgroundColour();
        if (!curBg.IsOk() || curBg == wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE) ||
            curBg == wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW))
        {
            win->SetBackgroundColour(pal.canvas);
        }
        win->SetForegroundColour(pal.textPrimary);
    }
    else if (auto* st = dynamic_cast<wxStaticText*>(win))
    {
        const wxColour curFg = st->GetForegroundColour();
        if (!curFg.IsOk() || curFg == wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT) ||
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
        styleWindowTree(child, pal);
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
    styleWindowTree(tlw, pal);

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
            for (wxWindow* w : wxTopLevelWindows)
            {
                if (auto* tlw = dynamic_cast<wxTopLevelWindow*>(w))
                    applyModernStyle(tlw, true);
            }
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
