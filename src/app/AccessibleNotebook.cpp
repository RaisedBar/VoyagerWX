#include "AccessibleNotebook.h"

#include <wx/toplevel.h>

#include "Accessibility.h"

AccessibleNotebook::AccessibleNotebook(wxWindow* parent, wxWindowID id) : wxNotebook(parent, id), focusTimer_(this) {
    // The top-level window sees keys before any control, so Ctrl+Tab is handled
    // the same wherever focus is.
    top_ = wxGetTopLevelParent(parent);
    if (top_) top_->Bind(wxEVT_CHAR_HOOK, &AccessibleNotebook::onCharHook, this);
    Bind(wxEVT_CHILD_FOCUS, &AccessibleNotebook::onChildFocus, this);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
        const int page = pendingPage_;
        pendingPage_ = wxNOT_FOUND;
        if (page != wxNOT_FOUND) switchNow(static_cast<std::size_t>(page));
    });
}

AccessibleNotebook::~AccessibleNotebook() {
    focusTimer_.Stop();
    if (top_) top_->Unbind(wxEVT_CHAR_HOOK, &AccessibleNotebook::onCharHook, this);
}

bool AccessibleNotebook::ownsCtrlTab() const {
    if (!IsShownOnScreen()) return false;
    // The innermost AccessibleNotebook around the focus (the focus may be on the tabs themselves).
    for (wxWindow* w = wxWindow::FindFocus(); w; w = w->GetParent()) {
        if (auto* book = dynamic_cast<AccessibleNotebook*>(w)) return book == this;
        if (w->IsTopLevel()) break;
    }
    // The focus is outside every notebook (or in a dialog): the outermost notebook takes it.
    for (wxWindow* w = GetParent(); w && !w->IsTopLevel(); w = w->GetParent())
        if (dynamic_cast<AccessibleNotebook*>(w)) return false;
    return wxGetTopLevelParent(wxWindow::FindFocus()) == top_ || !wxWindow::FindFocus();
}

void AccessibleNotebook::onCharHook(wxKeyEvent& event) {
    const int key = event.GetKeyCode();
    const bool pageDown = key == WXK_PAGEDOWN || key == WXK_NUMPAD_PAGEDOWN;
    const bool pageUp = key == WXK_PAGEUP || key == WXK_NUMPAD_PAGEUP;
    if ((key == WXK_TAB || pageDown || pageUp) && event.ControlDown() && !event.AltDown() && GetPageCount() > 1 &&
        ownsCtrlTab()) {
        const int count = static_cast<int>(GetPageCount());
        int current = pendingPage_ != wxNOT_FOUND ? pendingPage_ : GetSelection();
        if (current == wxNOT_FOUND) current = 0;
        const int next = (current + (pageUp || (key == WXK_TAB && event.ShiftDown()) ? count - 1 : 1)) % count;
        showPage(static_cast<std::size_t>(next));
        return;
    }
    event.Skip();
}

wxWindow* AccessibleNotebook::pageOf(wxWindow* window) const {
    for (wxWindow* w = window; w; w = w->GetParent()) {
        if (w->GetParent() == this) return w;
        if (w == this || w->IsTopLevel()) return nullptr;
    }
    return nullptr;
}

void AccessibleNotebook::onChildFocus(wxChildFocusEvent& event) {
    if (!switching_) rememberFocus();
    event.Skip();
}

// The first control in tab order that can take focus, searching inside
// containers such as panels and group boxes.
wxWindow* AccessibleNotebook::firstFocusable(wxWindow* parent) {
    for (wxWindow* child : parent->GetChildren()) {
        if (!child->IsShown() || !child->IsEnabled() || child->IsTopLevel()) continue;
        if (wxWindow* inner = firstFocusable(child)) return inner;
        if (child->CanAcceptFocus()) return child;
    }
    return nullptr;
}

void AccessibleNotebook::rememberFocus() {
    if (wxWindow* focused = wxWindow::FindFocus())
        if (wxWindow* page = pageOf(focused)) lastFocus_[page] = focused;
}

wxWindow* AccessibleNotebook::focusTarget(std::size_t index) const {
    if (index >= GetPageCount()) return nullptr;
    wxWindow* page = GetPage(index);
    if (auto it = lastFocus_.find(page); it != lastFocus_.end())
        if (wxWindow* w = it->second.get(); w && w->IsEnabled() && w->IsShownOnScreen()) return w;
    return firstFocusable(page);
}

void AccessibleNotebook::setInitialFocus(wxWindow* page, wxWindow* control) {
    if (page && control && !lastFocus_.count(page)) lastFocus_[page] = control;
}

void AccessibleNotebook::showPage(std::size_t index, bool announce) {
    if (index >= GetPageCount()) return;
    focusTimer_.Stop();
    pendingPage_ = wxNOT_FOUND;
    pendingControl_ = nullptr;
    if (!announce) {
        switchNow(index);
        return;
    }
    a11y::announce(this, GetPageText(index) + " page");
    pendingPage_ = static_cast<int>(index);
    focusTimer_.StartOnce(kFocusDelayMs);
}

void AccessibleNotebook::showControl(std::size_t index, wxWindow* control) {
    showPage(index);
    pendingControl_ = control;
}

void AccessibleNotebook::switchNow(std::size_t index) {
    rememberFocus();
    wxWindow* page = GetPage(index);
    // Look up the remembered control before changing the page: Windows moves the focus into
    // the new page while showing it.
    wxWindow* target = nullptr;
    if (auto it = lastFocus_.find(page); it != lastFocus_.end()) target = it->second.get();
    switching_ = true;
    // A notebook inside another notebook's page: show that page first.
    wxWindow* child = this;
    for (wxWindow* p = GetParent(); p && !child->IsTopLevel(); child = p, p = p->GetParent())
        if (auto* book = wxDynamicCast(p, wxBookCtrlBase)) {
            const int i = book->FindPage(child);
            if (i != wxNOT_FOUND && book->GetSelection() != i) book->SetSelection(static_cast<std::size_t>(i));
        }
    if (GetSelection() != static_cast<int>(index)) SetSelection(index);
    switching_ = false;
    if (chooseFocus)
        if (wxWindow* chosen = chooseFocus(page)) target = chosen;
    if (pendingControl_) target = pendingControl_.get();
    pendingControl_ = nullptr;
    if (!target || !target->IsEnabled() || !target->IsShownOnScreen()) target = firstFocusable(page);
    if (!target) target = this;
    target->SetFocus();
}
