#include "AllParamsGrid.h"

#include "Accessibility.h"
#include "ContextHelp.h"
#include "TableView.h"

namespace {
wxString U8(const std::string& s) { return wxString::FromUTF8(s); }
enum Col { ColName, ColSection, ColField, ColCc, ColRange, ColRaw, ColMeaning, ColCount };

wxString fieldText(const vy::ParamDef& d) {
    auto one = [](const vy::BitField& f) {
        return f.width == 1 ? wxString::Format("byte %d bit %d", f.pos / 8, f.pos % 8)
                            : wxString::Format("byte %d bits %d-%d", f.pos / 8, f.pos % 8, f.pos % 8 + f.width - 1);
    };
    if (d.width() == 16 && d.lo.pos % 8 == 0) return wxString::Format("bytes %d-%d", d.lo.pos / 8, d.lo.pos / 8 + 1);
    if (d.lo.pos % 8 + d.lo.width > 8)  // crosses a byte boundary
        return wxString::Format("byte %d bit %d, %d bits", d.lo.pos / 8, d.lo.pos % 8, d.lo.width);
    wxString s = one(d.lo);
    if (d.hi.width) s += " (low), " + one(d.hi) + " (high)";
    return s;
}

wxString ccText(const vy::ParamDef& d) {
    switch (d.ccKind) {
        case vy::CcKind::Pair: return wxString::Format("%d / %d", d.cc, d.cc + 32);
        case vy::CcKind::Switch:
        case vy::CcKind::Selector: return wxString::Format("%d", d.cc);
        default: return "none";
    }
}
}  // namespace

AllParamsGrid::AllParamsGrid(wxWindow* parent, ParamModel& model) : wxPanel(parent), model_(model) {
    for (const auto& d : vy::ParamTable::instance().all()) all_.push_back(&d);

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(new wxStaticText(this, wxID_ANY,
                                "Every field of the preset with its raw value (16-bit for front-panel controls) "
                                "and where it is stored in the 125-byte sound. Select a row, edit the value "
                                "below and press Apply (or Enter)."),
               0, wxALL, FromDIP(6));

    auto* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new wxStaticText(this, wxID_ANY, "&Filter:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    filter_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(260), -1));
    a11y::setName(filter_, "Filter parameters by name, section or CC number");
    top->Add(filter_, 0);
    sizer->Add(top, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));

    list_ = new TableView(this,
                          {{"Name", 200}, {"Section", 240}, {"Stored in", 170}, {"CC", 60}, {"Range", 90},
                           {"Raw value", 80}, {"Meaning", 200}},
                          false, [this](long row, int col) { return cellText(row, col); }, "Preset parameters",
                          "Select a parameter, then edit its value below");
    sizer->Add(list_, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(6));

    auto* edit = new wxStaticBoxSizer(wxVERTICAL, this, "Selected parameter");
    wxWindow* box = edit->GetStaticBox();
    selName_ = new wxStaticText(box, wxID_ANY, "(none selected)");
    edit->Add(selName_, 0, wxALL, FromDIP(4));
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(new wxStaticText(box, wxID_ANY, "&Value:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    value_ = new wxTextCtrl(box, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(90), -1), wxTE_PROCESS_ENTER);
    a11y::setName(value_, "Raw value");
    value_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { apply(); });
    row->Add(value_, 0, wxRIGHT, FromDIP(12));
    apply_ = new wxButton(box, wxID_ANY, "&Apply");
    apply_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { apply(); });
    row->Add(apply_, 0);
    edit->Add(row, 0, wxALL, FromDIP(4));
    sizer->Add(edit, 0, wxEXPAND | wxALL, FromDIP(6));
    SetSizer(sizer);

    auto selectedHelp = [this] {
        const vy::ParamDef* d = selected();
        return d ? "\n\nSelected parameter:\n\n" + help::paramText(*d, model_.getValue(*d)) : wxString();
    };
    help::set(this, "All parameters section",
              "Every field of the preset with its raw value (16-bit for front-panel controls) and where it is stored "
              "in the Voyager's 125-byte sound, including the panel state not shown in the other sections.");
    help::set(filter_, "Filter",
              "Type part of a parameter's name, section, key or CC number to show only matching parameters.");
    help::set(list_->control(), "Preset parameters", [selectedHelp] {
        return "The preset's parameters: name, section, where the value is stored, its CC, range, raw value and "
               "meaning. Press Enter to edit the selected parameter's raw value." +
               selectedHelp();
    });
    help::set(value_, "Raw value", [selectedHelp] {
        return "The selected parameter's raw value as stored in the sound. Type a value and press Enter (or Apply)." +
               selectedHelp();
    });
    help::set(apply_, "Apply", "Applies the value typed in the Raw value field to the selected parameter.");
    filter_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { applyFilter(); });
    list_->onSelectionChanged = [this] { onSelect(); };
    list_->onActivated = [this] {
        if (value_->IsEnabled()) {
            value_->SetFocus();
            value_->SelectAll();
        }
    };
    applyFilter();
}

wxString AllParamsGrid::cellText(long row, long col) const {
    if (row < 0 || row >= static_cast<long>(rows_.size())) return {};
    const auto& d = *rows_[static_cast<size_t>(row)];
    switch (col) {
        case ColName: return U8(d.name);
        case ColSection:
            return d.hidden ? wxString("Panel state (not shown elsewhere)") : U8(d.page + " / " + d.group);
        case ColField: return fieldText(d);
        case ColCc: return ccText(d);
        case ColRange: return wxString::Format("%d to %d", d.min, d.max);
        case ColRaw: return wxString::Format("%d", model_.getValue(d));
        case ColMeaning: return U8(vy::formatValue(d, model_.getValue(d)));
        default: return {};
    }
}

void AllParamsGrid::applyFilter() {
    wxString f = filter_->GetValue().Lower().Trim().Trim(false);
    rows_.clear();
    for (const auto* d : all_) {
        if (!f.empty()) {
            wxString hay = (U8(d->name + " " + d->page + " " + d->group + " " + d->key) + " " + ccText(*d)).Lower();
            if (!hay.Contains(f)) continue;
        }
        rows_.push_back(d);
    }
    list_->setRowCount(static_cast<long>(rows_.size()));
    onSelect();
}

const vy::ParamDef* AllParamsGrid::selected() const {
    long item = list_->selectedRow();
    if (item < 0 || item >= static_cast<long>(rows_.size())) return nullptr;
    return rows_[static_cast<size_t>(item)];
}

void AllParamsGrid::onSelect() {
    const vy::ParamDef* d = selected();
    if (!d) {
        selName_->SetLabel("(none selected)");
        value_->ChangeValue("");
        value_->Disable();
        apply_->Disable();
        Layout();
        return;
    }
    const wxString section = d->hidden ? wxString("Panel state") : U8(d->group);
    selName_->SetLabel(wxString::Format("%s, %s: %s (range %d to %d)", section, U8(d->name), fieldText(*d), d->min, d->max));
    value_->Enable();
    value_->ChangeValue(wxString::Format("%d", model_.getValue(*d)));
    a11y::setName(value_, section + ", " + U8(d->name) + ", raw value");
    a11y::setDescription(value_, wxString::Format("Range %d to %d. Press Enter to apply.", d->min, d->max));
    apply_->Enable();
    Layout();
}

void AllParamsGrid::apply() {
    const vy::ParamDef* d = selected();
    if (!d) return;
    long v = 0;
    if (!value_->GetValue().Trim().Trim(false).ToLong(&v)) {
        wxBell();
        value_->SetFocus();
        return;
    }
    if (v != model_.getValue(*d)) model_.setValue(*d, static_cast<int>(v));
    list_->refreshRow(list_->selectedRow());
    onSelect();  // show the clamped value
}

void AllParamsGrid::refreshAll() {
    list_->refreshAll();
    onSelect();
}

void AllParamsGrid::refreshParam(int id) {
    for (long r = 0; r < static_cast<long>(rows_.size()); ++r)
        if (rows_[static_cast<size_t>(r)]->id == id) {
            list_->refreshRow(r);
            break;
        }
    if (const vy::ParamDef* d = selected(); d && d->id == id) onSelect();
}
