// Small graphical preview of an ADSR envelope.
#pragma once

#include <wx/wx.h>

#include <array>
#include <functional>

#include "Params.h"

class EnvelopeView : public wxPanel {
public:
    using Getter = std::function<int(vy::P)>;

    // 'stages': attack, decay, sustain, release (16-bit front-panel values).
    EnvelopeView(wxWindow* parent, Getter get, std::array<vy::P, 4> stages, const wxString& accessibleName);

    // Repaint and update the text summary given to screen readers.
    void updateView();

private:
    wxString summary() const;
    void onPaint(wxPaintEvent&);

    Getter get_;
    std::array<vy::P, 4> stages_;
    wxString accName_;
};
