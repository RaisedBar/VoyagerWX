// A notebook (tabbed pages) that tells screen reader users where they are.
//
// Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+Page Down, Ctrl+Page Up and showPage() first announce the page's name, such
// as "Settings page", then move focus into the page, so the screen reader goes
// on to read the focused control. Each page remembers the control that last had
// focus in it. Moving between tabs with the arrow keys on the tab control itself
// keeps the native behaviour.
//
// Notebooks can be nested (a page holding another AccessibleNotebook). Ctrl+Tab
// then switches the innermost notebook that contains the focus; with the focus
// outside every notebook, the outermost one. showPage() on a nested notebook
// also brings its page into view in the notebooks around it.
//
// Pages are changed with SetSelection(), so the usual page-changing and
// page-changed events are sent (for example to build a page when it is first
// shown).
#pragma once

#include <wx/notebook.h>
#include <wx/timer.h>
#include <wx/weakref.h>

#include <cstddef>
#include <functional>
#include <map>

class AccessibleNotebook : public wxNotebook {
public:
    explicit AccessibleNotebook(wxWindow* parent, wxWindowID id = wxID_ANY);
    ~AccessibleNotebook() override;

    // Shows a page. With announce, says its name first; either way, focus moves
    // to the control last used on it, or its first control.
    void showPage(std::size_t index, bool announce = true);

    // As showPage with announce, but focus moves to 'control' (on that page; nullptr for the
    // usual choice).
    void showControl(std::size_t index, wxWindow* control);

    // The control to focus the first time 'page' is shown, instead of its first control.
    void setInitialFocus(wxWindow* page, wxWindow* control);

    // The control showPage would focus on page 'index': the one last used there, or its first.
    wxWindow* focusTarget(std::size_t index) const;
    // Optional: chooses the control to focus when showPage has shown 'page' (nullptr for the
    // usual choice). 
    std::function<wxWindow*(wxWindow* page)> chooseFocus;

    // Time between the page name and the page change, so the name is not cut
    // off by the screen reader reading the focused control. The page changes
    // after the name, not before, because Windows moves focus into a page as
    // soon as it is shown.
    static constexpr int kFocusDelayMs = 300;

private:
    void onCharHook(wxKeyEvent& event);
    void onChildFocus(wxChildFocusEvent& event);
    // True if Ctrl+Tab with the current focus belongs to this notebook.
    bool ownsCtrlTab() const;
    wxWindow* pageOf(wxWindow* window) const;
    static wxWindow* firstFocusable(wxWindow* parent);
    void rememberFocus();
    void switchNow(std::size_t index);

    wxWindow* top_ = nullptr;
    std::map<wxWindow*, wxWeakRef<wxWindow>> lastFocus_;  // page -> control
    int pendingPage_ = wxNOT_FOUND;  // announced, shown when the timer fires
    wxWeakRef<wxWindow> pendingControl_;  // for showControl
    bool switching_ = false;         // ignore the focus moves made while changing the page
    wxTimer focusTimer_;
};
