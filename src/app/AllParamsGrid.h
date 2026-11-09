// List of every preset parameter with raw value editing. Uses a native list view and a
// labelled edit field (rather than a custom-drawn grid) so it works with screen readers.
#pragma once

#include <wx/wx.h>

#include <vector>

#include "ParamControls.h"

class TableView;

class AllParamsGrid : public wxPanel {
public:
    AllParamsGrid(wxWindow* parent, ParamModel& model);
    void refreshAll();
    void refreshParam(int id);

private:
    void applyFilter();
    void onSelect();
    void apply();
    const vy::ParamDef* selected() const;
    wxString cellText(long row, long col) const;

    ParamModel& model_;
    std::vector<const vy::ParamDef*> all_;
    std::vector<const vy::ParamDef*> rows_;  // filtered
    wxTextCtrl* filter_ = nullptr;
    TableView* list_ = nullptr;
    wxStaticText* selName_ = nullptr;
    wxTextCtrl* value_ = nullptr;
    wxButton* apply_ = nullptr;
};
