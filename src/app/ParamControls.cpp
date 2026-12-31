#include "ParamControls.h"

#include <wx/spinctrl.h>
#include <wx/wrapsizer.h>

#include <algorithm>

#include "Accessibility.h"
#include "ContextHelp.h"
#include "EnvelopeView.h"

using vy::Format;
using vy::ParamDef;

namespace {

wxString U8(const std::string& s) { return wxString::FromUTF8(s); }

void label(wxWindow* w, const wxString& name, const ParamDef& d) {
    a11y::setName(w, name);
    a11y::setDescription(w, describeParam(d));
    w->SetToolTip(name + "\n" + describeParam(d));
}

class ToggleWidget : public ParamWidget {
public:
    ToggleWidget(wxWindow* parent, wxSizer* sizer, const ParamDef& d, ParamModel& m, const wxString& name)
        : ParamWidget(d, m) {
        cb_ = new wxCheckBox(parent, wxID_ANY, "");
        label(cb_, name, d);
        sizer->Add(cb_, 0, wxALIGN_CENTER_VERTICAL);
        cb_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) { commit(e.IsChecked() ? 1 : 0); });
    }
    void refresh() override { cb_->SetValue(model_.getValue(def_) != 0); }
    wxWindow* window() const override { return cb_; }

private:
    wxCheckBox* cb_;
};

class ChoiceWidget : public ParamWidget {
public:
    ChoiceWidget(wxWindow* parent, wxSizer* sizer, const ParamDef& d, ParamModel& m, const wxString& name)
        : ParamWidget(d, m) {
        wxArrayString items;
        for (int i = d.min; i <= d.max; ++i) items.Add(U8(vy::formatValue(d, i)));
        ch_ = new wxChoice(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, items);
        ch_->SetMinSize(wxSize(parent->FromDIP(170), -1));
        label(ch_, name, d);
        sizer->Add(ch_, 0, wxALIGN_CENTER_VERTICAL);
        ch_->Bind(wxEVT_CHOICE, [this](wxCommandEvent& e) { commit(def_.min + e.GetSelection()); });
    }
    void refresh() override {
        int idx = model_.getValue(def_) - def_.min;
        ch_->SetSelection(idx >= 0 && idx < static_cast<int>(ch_->GetCount()) ? idx : wxNOT_FOUND);
    }
    wxWindow* window() const override { return ch_; }

private:
    wxChoice* ch_;
};

// Number boxes, so screen readers read the actual value. 16-bit front-panel controls are edited
// in the Voyager's display steps (0-255, or -128 to +127 for bipolar controls); other numbers in
// their own units.
class NumberWidget : public ParamWidget {
public:
    NumberWidget(wxWindow* parent, wxSizer* sizer, const ParamDef& d, ParamModel& m, const wxString& name)
        : ParamWidget(d, m), lo_(d.min), hi_(d.max) {
        if (d.format == Format::Knob) lo_ = 0, hi_ = 255;
        if (d.format == Format::Bipolar) lo_ = -128, hi_ = 127;
        sp_ = new wxSpinCtrl(parent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(parent->FromDIP(90), -1),
                             wxSP_ARROW_KEYS, lo_, hi_, toShown(d.defaultValue));
        label(sp_, name, d);
        sp_->SetToolTip(name + "\n" + describeParam(d) + "\nCtrl+Delete resets it to the default.");
        sizer->Add(sp_, 0, wxALIGN_CENTER_VERTICAL);
        sp_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent& e) { commit(fromShown(e.GetPosition())); });
        // Up and Down change it by 1 (native). Page Up / Page Down take larger steps; Ctrl+Home,
        // Ctrl+End and Ctrl+Delete go to the minimum, maximum and default. Home, End and Delete
        // without Ctrl keep their usual meaning in the text box, and Ctrl+Page Up / Page Down
        // switch pages. A char hook, because a native spin control's text box does not pass these
        // keys on as key-down events.
        sp_->Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
            const int step = std::max(1, (hi_ - lo_) / 16);
            const int v = sp_->GetValue();
            const bool plain = !e.HasAnyModifiers();
            const bool ctrl = e.ControlDown() && !e.AltDown();
            switch (e.GetKeyCode()) {
                case WXK_PAGEUP: plain ? setAndSay(v + step) : e.Skip(); break;
                case WXK_PAGEDOWN: plain ? setAndSay(v - step) : e.Skip(); break;
                case WXK_HOME: ctrl ? setAndSay(lo_) : e.Skip(); break;
                case WXK_END: ctrl ? setAndSay(hi_) : e.Skip(); break;
                case WXK_DELETE:
                    if (ctrl) reset(), say();
                    else e.Skip();
                    break;
                // A typed value counts when Enter is pressed or the focus leaves the box, not at
                // every digit, so that a Live edit does not jump through 1 and 12 on the way to 128.
                case WXK_RETURN:
                case WXK_NUMPAD_ENTER: plain ? set(v) : e.Skip(); break;
                default: e.Skip();
            }
        });
    }
    void refresh() override {
        // Setting an unchanged value would move the caret while the user types.
        const int v = toShown(model_.getValue(def_));
        if (sp_->GetValue() != v) sp_->SetValue(v);
    }
    wxWindow* window() const override { return sp_; }

private:
    int toShown(int v) const {
        if (def_.format == Format::Knob) return vy::knobDisplay(v);
        if (def_.format == Format::Bipolar) return vy::knobDisplay(v) - 128;
        return v;
    }
    int fromShown(int s) const {
        if (def_.format == Format::Knob) return vy::knobRaw(s);
        if (def_.format == Format::Bipolar) return s == 0 ? 32768 : vy::knobRaw(s + 128);
        return s;
    }
    void show(int shown) {
        sp_->SetValue(shown);
        sp_->SetSelection(-1, -1);  // select the new text, as the arrow keys do
    }
    void set(int shown) {
        shown = std::clamp(shown, lo_, hi_);
        show(shown);
        // Not a change: keep the stored value, which can be finer than the steps shown.
        if (shown == toShown(model_.getValue(def_))) return;
        commit(fromShown(shown));
    }
    // Screen readers read the new text after the arrow keys, but not after a change made by the program.
    void say() { a11y::announce(sp_, wxString::Format("%d", sp_->GetValue())); }
    void setAndSay(int shown) {
        set(shown);
        say();
    }
    void reset() {
        show(toShown(def_.defaultValue));
        commit(def_.defaultValue);
    }
    wxSpinCtrl* sp_;
    int lo_, hi_;  // range as shown
};

}  // namespace

wxString describeParam(const ParamDef& d) {
    wxString s;
    if (d.format == Format::Choice)
        s = wxString::Format("%d choices.", d.max - d.min + 1);
    else if (d.format != Format::Toggle)
        s = wxString::Format("Range %s to %s.", U8(vy::formatValue(d, d.min)), U8(vy::formatValue(d, d.max)));
    switch (d.ccKind) {
        case vy::CcKind::Pair: s += wxString::Format(" CC %d and %d.", d.cc, d.cc + 32); break;
        case vy::CcKind::Switch:
        case vy::CcKind::Selector: s += wxString::Format(" CC %d.", d.cc); break;
        default: s += " Sent with a panel dump."; break;
    }
    if (!d.note.empty()) s += " " + U8(d.note);
    return s.Trim(false);
}

void ParamWidget::commit(int value) {
    model_.setValue(def_, value);
    if (afterCommit_) afterCommit_();
}

std::unique_ptr<ParamWidget> ParamWidget::create(wxWindow* parent, wxSizer* sizer, const ParamDef& def,
                                                 ParamModel& model, const wxString& name) {
    switch (def.format) {
        case Format::Toggle: return std::make_unique<ToggleWidget>(parent, sizer, def, model, name);
        case Format::Choice: return std::make_unique<ChoiceWidget>(parent, sizer, def, model, name);
        default: return std::make_unique<NumberWidget>(parent, sizer, def, model, name);
    }
}

// ---------------------------------------------------------------------------------------
ParamPage::ParamPage(wxWindow* parent, const std::string& page, ParamModel& model)
    : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL), page_(page), model_(model) {
    SetScrollRate(0, FromDIP(16));
    ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_DEFAULT);

    if (const wxString text = help::pageText(page); !text.empty()) help::set(this, U8(page) + " page", text);
    // Groups, and the parameters in them, in the order in which the table defines them. The table itself is in the
    // order of the ids, which would put oscillator 1 after 2 and 3.
    std::vector<const ParamDef*> defs;
    for (const auto& d : vy::ParamTable::instance().all())
        if (d.page == page && !d.hidden) defs.push_back(&d);
    std::sort(defs.begin(), defs.end(), [](const ParamDef* a, const ParamDef* b) { return a->sortKey < b->sortKey; });
    for (const ParamDef* d : defs) {
        if (!byGroup_.count(d->group)) groups_.push_back(d->group);
        byGroup_[d->group].push_back(d);
    }

    // Controls are created the first time the page is shown, which keeps start-up fast.
    Bind(wxEVT_SHOW, [this](wxShowEvent& e) {
        if (e.IsShown() && IsShownOnScreen()) ensureBuilt();
        e.Skip();
    });
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
        if (built_) {
            Layout();
            FitInside();
        }
        e.Skip();
    });
}

void ParamPage::ensureBuilt() {
    if (built_) return;
    built_ = true;
    Freeze();
    auto* wrap = new wxWrapSizer(wxHORIZONTAL, wxREMOVE_LEADING_SPACES);
    for (const auto& g : groups_) buildGroup(wrap, g, byGroup_[g]);
    SetSizer(wrap);
    refreshAll();
    Layout();
    FitInside();
    Thaw();
}

void ParamPage::addWidget(wxWindow* parent, wxSizer* sz, const ParamDef& def) {
    wxString visible = U8(def.name);
    auto* st = new wxStaticText(parent, wxID_ANY, visible);
    st->SetToolTip(describeParam(def));
    sz->Add(st, 0, wxALIGN_CENTER_VERTICAL);
    // The accessible name is just the parameter name: the control lives inside the group's
    // static box, which screen readers already announce ("Filter envelope grouping").
    const size_t before = parent->GetChildren().size();
    auto w = ParamWidget::create(parent, sz, def, model_, visible);
    w->afterCommit_ = [this] { updateViews(); };
    // F1 on the parameter's control(s): what it does, its value and choices, from the manual.
    ParamModel* model = &model_;
    const help::Provider text = [&def, model] { return help::paramText(def, model->getValue(def)); };
    const wxWindowList& children = parent->GetChildren();
    size_t i = 0;
    for (wxWindow* child : children)
        if (i++ >= before) help::set(child, help::paramTitle(def), text);
    byId_.emplace(def.id, w.get());
    widgets_.push_back(std::move(w));
}

void ParamPage::buildGroup(wxSizer* wrap, const std::string& group, std::vector<const ParamDef*>& defs) {
    auto* sb = new wxStaticBoxSizer(wxVERTICAL, this, U8(group));
    wxWindow* box = sb->GetStaticBox();
    if (const wxString text = help::groupText(group); !text.empty()) help::set(box, U8(group), text);

    // Graphical previews for the envelopes.
    auto getter = [this](vy::P p) { return model_.getValue(vy::ParamTable::instance().get(p)); };
    if (group == "Filter envelope" || group == "Volume envelope") {
        const bool f = group == "Filter envelope";
        std::array<vy::P, 4> ids = f ? std::array<vy::P, 4>{vy::P::FilterAttack, vy::P::FilterDecay,
                                                             vy::P::FilterSustain, vy::P::FilterRelease}
                                     : std::array<vy::P, 4>{vy::P::VolumeAttack, vy::P::VolumeDecay,
                                                             vy::P::VolumeSustain, vy::P::VolumeRelease};
        auto* v = new EnvelopeView(box, getter, ids, U8(group) + " graph");
        views_.push_back(v);
        sb->Add(v, 0, wxEXPAND | wxALL, FromDIP(4));
    }

    auto* grid = new wxFlexGridSizer(2, FromDIP(3), FromDIP(8));
    grid->AddGrowableCol(1, 1);
    for (const ParamDef* d : defs) addWidget(box, grid, *d);
    sb->Add(grid, 1, wxEXPAND | wxALL, FromDIP(4));
    wrap->Add(sb, 0, wxALL, FromDIP(4));
}

void ParamPage::updateViews() {
    for (auto* v : views_) v->updateView();
}

void ParamPage::refreshAll() {
    for (auto& w : widgets_) w->refresh();
    updateViews();
}

wxWindow* ParamPage::controlFor(int id) {
    ensureBuilt();
    const auto it = byId_.find(id);
    return it == byId_.end() ? nullptr : it->second->window();
}

void ParamPage::refreshParam(int id) {
    auto range = byId_.equal_range(id);
    if (range.first == range.second) return;
    for (auto it = range.first; it != range.second; ++it) it->second->refresh();
    updateViews();
}
