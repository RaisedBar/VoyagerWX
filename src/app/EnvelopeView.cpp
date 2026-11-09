#include "EnvelopeView.h"

#include <wx/dcbuffer.h>
#include <wx/settings.h>

#include "Accessibility.h"

EnvelopeView::EnvelopeView(wxWindow* parent, Getter get, std::array<vy::P, 4> stages, const wxString& accessibleName)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, parent->FromDIP(wxSize(260, 90)),
              wxBORDER_THEME | wxFULL_REPAINT_ON_RESIZE),
      get_(std::move(get)),
      stages_(stages),
      accName_(accessibleName) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(240, 90)));
    Bind(wxEVT_PAINT, &EnvelopeView::onPaint, this);
    updateView();
}

wxString EnvelopeView::summary() const {
    return wxString::Format("attack %d, decay %d, sustain %d, release %d", vy::knobDisplay(get_(stages_[0])),
                            vy::knobDisplay(get_(stages_[1])), vy::knobDisplay(get_(stages_[2])),
                            vy::knobDisplay(get_(stages_[3])));
}

void EnvelopeView::updateView() {
    a11y::setGraphic(this, accName_, summary());
    SetToolTip(accName_ + ": " + summary());
    Refresh();
}

void EnvelopeView::onPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    const bool dark = wxSystemSettings::GetAppearance().IsDark();
    dc.SetBackground(wxBrush(dark ? wxColour(30, 32, 36) : wxColour(250, 250, 252)));
    dc.Clear();
    wxRect r = GetClientRect().Deflate(FromDIP(6));
    dc.SetPen(wxPen(dark ? wxColour(60, 64, 70) : wxColour(225, 225, 230)));
    dc.DrawLine(r.GetLeft(), r.GetBottom(), r.GetRight(), r.GetBottom());

    // Stage widths are proportional to the 0-255 settings (+ a minimum), not to real times.
    double a = vy::knobDisplay(get_(stages_[0])), d = vy::knobDisplay(get_(stages_[1]));
    double s = get_(stages_[2]) / 65535.0, rl = vy::knobDisplay(get_(stages_[3]));
    const double hold = 80;  // sustain segment width (arbitrary)
    double total = a + d + hold + rl + 3;
    auto x = [&](double t) { return r.GetLeft() + static_cast<int>(t / total * r.GetWidth()); };
    auto y = [&](double lvl) { return r.GetBottom() - static_cast<int>(lvl * r.GetHeight()); };
    double t1 = a + 1, t2 = t1 + d + 1, t3 = t2 + hold, t4 = t3 + rl + 1;
    wxPoint pts[] = {{x(0), y(0)}, {x(t1), y(1)}, {x(t2), y(s)}, {x(t3), y(s)}, {x(t4), y(0)}};
    wxColour line = dark ? wxColour(110, 180, 255) : wxColour(30, 110, 210);
    dc.SetPen(wxPen(line, FromDIP(2)));
    dc.DrawLines(5, pts);
    dc.SetPen(wxPen(line.ChangeLightness(dark ? 60 : 150), 1, wxPENSTYLE_DOT));
    dc.DrawLine(x(t3), r.GetTop(), x(t3), r.GetBottom());
}
