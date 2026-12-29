#include "ContextHelp.h"

#include <wx/app.h>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/webview.h>

#include <unordered_map>
#include <vector>

#include "Accessibility.h"


namespace help {

namespace {


struct Entry {
    wxString title;
    Provider text;
};

std::unordered_map<wxWindow*, Entry>& registry() {
    static std::unordered_map<wxWindow*, Entry> r;
    return r;
}

}  // namespace

// ---- Registry ------------------------------------------------------------------------------
void set(wxWindow* w, const wxString& title, Provider text) {
    if (!w) return;
    const bool fresh = registry().find(w) == registry().end();
    registry()[w] = {title, std::move(text)};
    if (fresh)
        w->Bind(wxEVT_DESTROY, [w](wxWindowDestroyEvent& e) {
            if (e.GetEventObject() == w) registry().erase(w);
            e.Skip();
        });
}

void set(wxWindow* w, const wxString& title, const wxString& text) {
    set(w, title, Provider([text] { return text; }));
}

namespace {

// One part of the help: the focused item, then the pages that contain it.
struct Part {
    wxString title;
    wxString text;
};

std::vector<Part> collect(wxWindow* focus) {
    std::vector<Part> parts;
    for (wxWindow* w = focus; w; w = w->GetParent()) {
        auto it = registry().find(w);
        if (it == registry().end()) {
            // A control without its own help: its tool tip says what it does.
            if (parts.empty() && w == focus) {
                wxString tip = w->GetToolTipText();
                // (A text box's label is what is typed in it, so that isn't used.)
                wxString label = wxDynamicCast(w, wxTextCtrl) ? wxString() : w->GetLabel();
                label.Replace("&", "");
                if (!tip.empty() || !label.empty())
                    parts.push_back({label.empty() ? tip.BeforeFirst('\n') : label, tip.empty() ? label : tip});
            }
            if (w->IsTopLevel()) break;
            continue;
        }
        parts.push_back({it->second.title, it->second.text ? it->second.text() : wxString()});
        if (parts.size() == 3 || w->IsTopLevel()) break;  // the item and at most two enclosing pages
    }
    if (parts.empty()) parts.push_back({"Voyager Editor", "No help is available for this item."});
    return parts;
}

const char* kFooter = "Press Escape to close this help. Shift+F1 lists the keyboard shortcuts.";

wxString escapeHtml(const wxString& s) {
    wxString out;
    for (wxUniChar c : s) {
        switch (c.GetValue()) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
        }
    }
    return out;
}

// Blank lines separate paragraphs, and lines starting with "- " are list items.
wxString bodyHtml(const wxString& text) {
    wxString html;
    bool inList = false;
    for (const wxString& raw : wxSplit(text, '\n', '\0')) {
        wxString line = raw;
        line.Trim();
        if (line.StartsWith("- ")) {
            if (!inList) html += "<ul>\n";
            inList = true;
            html += "<li>" + escapeHtml(line.Mid(2)) + "</li>\n";
            continue;
        }
        if (inList) html += "</ul>\n";
        inList = false;
        if (!line.empty()) html += "<p>" + escapeHtml(line) + "</p>\n";
    }
    if (inList) html += "</ul>\n";
    return html;
}

// The help page. Keys pressed inside the web view do not reach the dialog, so Escape and
// Shift+F1 are handled by the page, which "navigates" to apphelp:close / apphelp:shortcuts.
// The page's own title is an invisible character: the window is called "Help" and the heading says the topic, and a
// screen reader would read any other title once for the page and again for each window around it.
wxString pageHtml(const std::vector<Part>& parts) {
    wxString html =
        "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n<title>&#8203;</title>\n<style>\n"
        ":root { color-scheme: light dark; }\n"
        "body { font: 11pt \"Segoe UI\", system-ui, sans-serif; margin: 12px 18px; line-height: 1.45; }\n"
        "h1 { font-size: 1.35em; margin: 0 0 .6em; }\n"
        "h1:focus { outline: none; }\n"
        "h2 { font-size: 1.1em; margin: 1.4em 0 .4em; padding-top: .8em; border-top: 1px solid rgba(128,128,128,.5); }\n"
        "p { margin: .4em 0; }\n"
        "ul { margin: .3em 0; padding-left: 1.4em; }\n"
        "footer { margin-top: 1.6em; padding-top: .6em; border-top: 1px solid rgba(128,128,128,.5); opacity: .8; }\n"
        "</style></head>\n<body>\n<main>\n<h1 id=\"top\" tabindex=\"-1\">" +
        escapeHtml(parts.front().title) + "</h1>\n" + bodyHtml(parts.front().text);
    for (size_t i = 1; i < parts.size(); ++i)
        html += "<section>\n<h2>About " + escapeHtml(parts[i].title) + "</h2>\n" + bodyHtml(parts[i].text) +
                "</section>\n";
    html += wxString("</main>\n<footer><p>") + kFooter +
            "</p></footer>\n"
            "<script>\n"
            "document.addEventListener('keydown', function (e) {\n"
            "  if (e.key === 'Escape') { e.preventDefault(); location.href = 'apphelp:close'; }\n"
            "  else if (e.key === 'F1') { e.preventDefault(); if (e.shiftKey) location.href = 'apphelp:shortcuts'; }\n"
            "});\n"
            // The heading gets the focus at once, and again a moment after the page has the keyboard: a screen
            // reader that is still loading the page misses the first one. A key or click in between cancels it.
            "var heading = document.getElementById('top'), again = 0;\n"
            "heading.focus();\n"
            "function cancel() { clearTimeout(again); again = -1; }\n"
            "function focusAgain() {\n"
            "  if (again) return;\n"
            "  again = setTimeout(function () {\n"
            "    var fresh = heading.cloneNode(true);\n"  // a new element, so that the focus is reported again
            "    heading.replaceWith(fresh);\n"
            "    fresh.focus();\n"
            "  }, 500);\n"
            "}\n"
            "document.addEventListener('keydown', cancel);\n"
            "document.addEventListener('mousedown', cancel);\n"
            "window.addEventListener('focus', focusAgain);\n"
            "if (document.hasFocus()) focusAgain();\n"
            "</script>\n</body></html>\n";
    return html;
}

// Closes the help dialog, but not before its web view has finished starting. wxWidgets' Edge
// web view (3.3.1, 3.3.3) uses itself when that is done, some 100 ms after it was made: if F1 and Escape were pressed
// quickly, the dialog and the web view were gone by then, and the program crashed.
class Closer {
public:
    explicit Closer(wxDialog& dlg) : dlg_(dlg) {
        // In case the web view never starts.
        timer_.Bind(wxEVT_TIMER, [this](wxTimerEvent&) { ready(); });
    }
    void waitForWebView() {
        waiting_ = true;
        timer_.StartOnce(5000);
    }
    void ready() {
        timer_.Stop();
        waiting_ = false;
        if (result_ != wxID_NONE) close(result_);
    }
    void close(int result) {
        result_ = result;
        if (!waiting_ && dlg_.IsModal()) dlg_.EndModal(result);
    }

private:
    wxDialog& dlg_;
    wxTimer timer_;
    bool waiting_ = false;
    int result_ = wxID_NONE;
};

// Shows 'html' in a web view inside 'dlg'. Returns false if no web view backend is available
// (e.g. the WebView2 runtime is not installed), so the caller can use a text box instead.
bool addWebView(wxDialog& dlg, Closer& closer, wxSizer* sizer, const wxString& html, bool shortcuts) {
#if wxUSE_WEBVIEW
    wxString backend = wxWebViewBackendDefault;
#if defined(__WXMSW__) && wxUSE_WEBVIEW_EDGE
    if (wxWebView::IsBackendAvailable(wxWebViewBackendEdge)) backend = wxWebViewBackendEdge;
#endif
    if (!wxWebView::IsBackendAvailable(backend)) return false;
    wxWebViewConfiguration config = wxWebView::NewConfiguration(backend);
#ifdef __WXMSW__
    // Edge keeps a cache, by default in the user's profile. The program is portable, so it goes
    // with the temporary files.
    config.SetDataPath(wxFileName(wxStandardPaths::Get().GetTempDir(), wxTheApp->GetAppName() + " help").GetFullPath());
#endif
    wxWebView* web = wxWebView::New(config);
    if (!web) return false;
#ifdef __WXMSW__
    web->Bind(wxEVT_WEBVIEW_CREATED, [&closer](wxWebViewEvent& e) {
        closer.ready();
        e.Skip();
    });
    closer.waitForWebView();
#endif
    if (!web->Create(&dlg, wxID_ANY, wxString(), wxDefaultPosition, dlg.FromDIP(wxSize(660, 460)))) {
        web->Destroy();
        closer.ready();
        return false;
    }
    web->EnableContextMenu(false);
    web->EnableAccessToDevTools(false);
    web->Bind(wxEVT_WEBVIEW_NAVIGATING, [&closer, shortcuts](wxWebViewEvent& e) {
        const wxString url = e.GetURL();
        if (!url.StartsWith("apphelp:")) return;  // the page itself
        e.Veto();
        if (url == "apphelp:close")
            closer.close(wxID_OK);
        else if (url == "apphelp:shortcuts" && shortcuts)
            closer.close(wxID_MORE);
    });
    // Put the keyboard (and the screen reader) in the page once it is shown.
    web->SetLabel(wxString());  // otherwise screen readers say "wxWebView"
    web->Bind(wxEVT_WEBVIEW_LOADED, [web](wxWebViewEvent&) {
#ifdef __WXMSW__
        // The dialog has usually focused the web view's outer window before the page was there.
        // SetFocus would then do nothing, and the page would never get the focus (or be read):
        // wxWebView only passes the focus on to the page when it receives this event.
        if (wxWindow::FindFocus() == web) {
            wxFocusEvent e(wxEVT_SET_FOCUS, web->GetId());
            e.SetEventObject(web);
            web->ProcessWindowEvent(e);
            return;
        }
#endif
        web->SetFocus();
    });
    web->SetPage(html, wxString());
    sizer->Add(web, 1, wxEXPAND | wxALL, dlg.FromDIP(8));
    return true;
#else
    (void)dlg;
    (void)closer;
    (void)sizer;
    (void)html;
    (void)shortcuts;
    return false;
#endif
}

}  // namespace

wxString compose(wxWindow* focus, wxString* titleOut) {
    const std::vector<Part> parts = collect(focus);
    wxString out = parts.front().title + "\n\n" + parts.front().text + "\n";
    for (size_t i = 1; i < parts.size(); ++i)
        out << "\n----------\nAbout " << parts[i].title << "\n\n" << parts[i].text << "\n";
    out << "\n----------\n" << kFooter;
    if (titleOut) *titleOut = parts.front().title;
    return out;
}

void show(wxWindow* focus, wxWindow* parent, std::function<void()> shortcuts) {
    const std::vector<Part> parts = collect(focus);
    const wxString title = parts.front().title;
    wxDialog dlg(parent, wxID_ANY, "Help", wxDefaultPosition, wxDefaultSize,
                 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    Closer closer(dlg);
    auto* s = new wxBoxSizer(wxVERTICAL);
    wxTextCtrl* text = nullptr;
    if (!addWebView(dlg, closer, s, pageHtml(parts), static_cast<bool>(shortcuts))) {
        // Fallback: the same help as plain text in a read-only text box.
        wxString plain = compose(focus);
        plain.Replace("\n", "\r\n");
        text = new wxTextCtrl(&dlg, wxID_ANY, plain, wxDefaultPosition, dlg.FromDIP(wxSize(620, 380)),
                              wxTE_MULTILINE | wxTE_READONLY);
        a11y::setName(text, "Help: " + title);
        s->Add(text, 1, wxEXPAND | wxALL, dlg.FromDIP(8));
    }
    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    if (shortcuts) {
        auto* keys = new wxButton(&dlg, wxID_ANY, "&Keyboard shortcuts");
        keys->Bind(wxEVT_BUTTON, [&closer](wxCommandEvent&) { closer.close(wxID_MORE); });
        buttons->Add(keys, 0, wxRIGHT, dlg.FromDIP(8));
    }
    auto* close = new wxButton(&dlg, wxID_OK, "Close");
    close->SetDefault();
    // Also what Escape and the window's close button press (see SetEscapeId).
    close->Bind(wxEVT_BUTTON, [&closer](wxCommandEvent&) { closer.close(wxID_OK); });
    buttons->Add(close);
    dlg.SetEscapeId(wxID_OK);
    s->Add(buttons, 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(8));
    dlg.SetSizerAndFit(s);
    dlg.CentreOnParent();
    // Shift+F1 on the dialog's own controls moves on to the shortcut list.
    dlg.Bind(wxEVT_CHAR_HOOK, [&closer, shortcuts](wxKeyEvent& e) {
        if (shortcuts && e.GetKeyCode() == WXK_F1 && e.ShiftDown())
            closer.close(wxID_MORE);
        else
            e.Skip();
    });
    if (text) {
        text->SetFocus();
        text->SetInsertionPoint(0);
    }
    const int r = dlg.ShowModal();
    if (r == wxID_MORE && shortcuts) shortcuts();
}

void enableF1(wxWindow* dialog) {
    dialog->Bind(wxEVT_CHAR_HOOK, [dialog](wxKeyEvent& e) {
        if (e.GetKeyCode() == WXK_F1 && !e.ShiftDown() && !e.ControlDown() && !e.AltDown())
            show(wxWindow::FindFocus() ? wxWindow::FindFocus() : dialog, dialog);
        else
            e.Skip();
    });
}

}  // namespace help
