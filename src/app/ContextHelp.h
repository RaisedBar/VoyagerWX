// Context-sensitive help (F1).
//
// Windows register a title and a text (or a function producing the text, for help that
// depends on the current value). F1 shows the help for the focused window and for the pages
// that contain it, as an HTML page in a web view (so screen readers can use browse mode), or in
// a read-only text box when no web view is available. A window without its own help falls back
// to its tool tip.
//
// Help texts are plain text: blank lines separate paragraphs, and lines starting with "- "
// are list items.
#pragma once

#include <wx/window.h>

#include <functional>
#include <string>

#include "Params.h"

namespace help {

using Provider = std::function<wxString()>;

void set(wxWindow* w, const wxString& title, Provider text);
void set(wxWindow* w, const wxString& title, const wxString& text);

// The help text for 'focus' and its enclosing pages ('title' receives the first title).
wxString compose(wxWindow* focus, wxString* title = nullptr);
// Shows the help for 'focus' in a dialog owned by 'parent'. 'shortcuts' (optional) opens the
// keyboard shortcut list.
void show(wxWindow* focus, wxWindow* parent, std::function<void()> shortcuts = {});
// F1 in a dialog shows help for its focused control.
void enableF1(wxWindow* dialog);

// ---- Voyager texts (HelpTexts.cpp), following the Minimoog Voyager User's Manual -----------
// An editor page (vy::ParamDef::page, e.g. "Oscillators"), or "" if none.
wxString pageText(const std::string& page);
// A group of settings (vy::ParamDef::group, e.g. "Filter envelope"), or "" if none.
wxString groupText(const std::string& group);
// Title of a parameter's help, e.g. "Filter envelope, Attack".
wxString paramTitle(const vy::ParamDef& d);
// Help for one parameter with its current value: what it does, what each choice means, its
// range, how it reaches the Voyager and how to change it.
wxString paramText(const vy::ParamDef& d, int value);

}  // namespace help
