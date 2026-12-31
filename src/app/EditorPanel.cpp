#include "EditorPanel.h"

#include <algorithm>

#include "Accessibility.h"
#include "AllParamsGrid.h"
#include "AppContext.h"
#include "ContextHelp.h"
#include "SoundTools.h"
#include "TableView.h"

using vy::ParamDef;
using vy::ParamTable;

namespace {
wxString U8(const std::string& s) { return wxString::FromUTF8(s); }
// Wait this long after the last edit of a parameter without a CC before sending the panel.
constexpr int kPanelDumpDelayMs = 400;
// After a program change from the synth, wait this long before asking for the new panel.
constexpr int kFollowDelayMs = 300;

// Undo steps: quick changes with the same key are one step.
constexpr uint32_t kNameKey = 3u << 24;
constexpr uint32_t kToolKey = 4u << 24;
uint32_t userKey(int id) { return (1u << 24) | static_cast<uint32_t>(id); }
uint32_t synthKey(int id) { return (2u << 24) | static_cast<uint32_t>(id); }

// "Filter, Cutoff", or "Glide rate" where the group is only a repetition ("Glide, Glide rate").
wxString paramLabel(const ParamDef& d) {
    if (d.hidden) return "Panel state, " + U8(d.name);
    if (U8(d.name).Lower().StartsWith(U8(d.group).Lower())) return U8(d.name);
    return U8(d.group) + ", " + U8(d.name);
}
}  // namespace

EditorPanel::EditorPanel(wxWindow* parent, AppContext& ctx)
    : wxPanel(parent), ctx_(ctx), preset_(vy::Preset::makeInit()) {
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new wxStaticText(this, wxID_ANY, "&Name:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    name_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(220), -1));
    name_->SetMaxLength(vy::kNameLength);
    a11y::setName(name_, "Preset name");
    a11y::setDescription(name_, "Up to 24 characters, shown by the Voyager on two lines of 12");
    top->Add(name_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    originText_ = new wxStaticText(this, wxID_ANY, "");
    originText_->SetName("Preset origin");
    top->Add(originText_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));

    auto* get = new wxButton(this, wxID_ANY, "&Get panel");
    get->SetToolTip("Request the Voyager's current sound (panel dump)");
    auto* send = new wxButton(this, wxID_ANY, "&Send panel");
    send->SetToolTip("Send this sound to the Voyager's current preset buffer (not saved to memory)");
    auto* init = new wxButton(this, wxID_ANY, "&Init");
    init->SetToolTip("Start from the Voyager's initialization parameters (Appendix C of the manual)");
    live_ = new wxCheckBox(this, wxID_ANY, "&Live");
    a11y::setName(live_, "Live: send changes to the synth immediately");
    live_->SetValue(false);  // set from the settings: see setLive
    live_->SetToolTip("Front-panel controls are sent at once as MIDI CCs. Settings without a CC (Edit Mode "
                      "settings, the name) are sent as a panel dump when you pause.\nThe Voyager needs "
                      "MIDI IN on and RECEIVE PRESETS enabled.");
    follow_ = new wxCheckBox(this, wxID_ANY, "Foll&ow preset changes");
    a11y::setName(follow_, "Follow preset changes on the synth");
    follow_->SetValue(true);
    follow_->SetToolTip("When the Voyager changes preset (it sends a program change), fetch the new sound into "
                        "the editor, unless the editor has unsaved changes.");
    top->Add(get, 0, wxRIGHT, FromDIP(4));
    top->Add(send, 0, wxRIGHT, FromDIP(4));
    top->Add(init, 0, wxRIGHT, FromDIP(8));
    top->Add(live_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    top->Add(follow_, 0, wxALIGN_CENTER_VERTICAL);

    get->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { requestPanel(); });
    send->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { sendPanel(); });
    init->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { initPreset(); });
    name_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) {
        if (settingName_) return;
        if (blockWhileComparing()) {
            CallAfter([this] { showName(); });  // put the name back
            return;
        }
        const vy::Preset before = preset_;
        preset_.setName(name_->GetValue().utf8_string());
        if (preset_ == before) return;
        history_.record(before, preset_, kNameKey, AppContext::now());
        dirty_ = true;
        if (live_->GetValue()) schedulePanelDump();
        updateTitle();
    });

    book_ = new AccessibleNotebook(this);
    a11y::setName(book_, "Editor sections");
    for (const auto& page : ParamTable::instance().pages()) {
        auto* pp = new ParamPage(book_, page, model_);
        if (pp->empty()) {
            pp->Destroy();
            continue;
        }
        pages_.push_back(pp);
        book_->AddPage(pp, U8(page));
    }
    allGrid_ = new AllParamsGrid(book_, model_);
    book_->AddPage(allGrid_, "All parameters");

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(top, 0, wxEXPAND | wxALL, FromDIP(6));
    sizer->Add(book_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(4));
    SetSizer(sizer);

    help::set(this, "Editor tab",
              "Edits one Voyager sound: the front-panel settings and the Edit Mode settings stored in a preset. Get "
              "panel reads the Voyager's current sound; Send panel sends this one to the Voyager's current preset "
              "buffer, which is not saved in the Voyager's memory. With Live on, front-panel controls are sent as "
              "MIDI controllers as you change them, and the other settings as a panel dump when you pause. The "
              "Voyager needs MIDI in on and receive presets enabled.\n\n"
              "Ctrl+Z undoes a change and Ctrl+Y redoes it, saying what changed back; changes made with the Voyager's "
              "own controls can be undone too, and with Live on the Voyager follows. F6 compares: it shows (and with "
              "Live on, plays) the original sound, as loaded or as last stored in the library, and F6 again goes back "
              "to your edited sound. Changes wait until you go back.\n\n"
              "Ctrl+F finds a setting by name and goes to it. Ctrl+Shift+P copies a pot map or touch surface axis onto "
              "another, and Ctrl+R changes settings at random.");
    help::set(name_, "Preset name", "The preset's name, up to 24 characters (two lines of 12 on the Voyager's display).");
    help::set(live_, "Live",
              "When on, changes are sent to the Voyager as you make them: front-panel controls as MIDI controllers, "
              "other settings and the name as a panel dump when you pause.");
    help::set(follow_, "Follow preset changes",
              "When on, and the Voyager changes preset (it sends a program change), the new sound is fetched into the "
              "editor, unless the editor has unsaved changes.");
    help::set(init, "Init", "Starts from the Voyager's initialization parameters (Appendix C of the manual).");
    help::set(book_, "Editor sections",
              "The editor's sections, one per part of the Voyager's panel and Edit Mode, and All parameters. Use Left "
              "and Right to choose a section, or Ctrl and the section's number from anywhere, and Tab to move into it.");
    loadPreset(preset_, "Init", false);

    // Alt+N, G, S, I, L and O for the top row, from the settings pages too: Windows looks for them only
    // inside the panel holding the focus.
    Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
        const int key = e.GetKeyCode();
        if (e.GetModifiers() == wxMOD_ALT && key < 128 && wxIsalpha(key) &&
            activateMnemonic(this, book_, static_cast<wxChar>(wxToupper(key))))
            return;
        e.Skip();
    });

    // Build parameter pages lazily, when they become visible.
    Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent& e) {
        buildVisiblePages();
        e.Skip();
    });
    CallAfter([this] { buildVisiblePages(); });
}

void EditorPanel::buildVisiblePages() {
    for (auto* p : pages_)
        if (p->IsShownOnScreen()) p->ensureBuilt();
}

int EditorPanel::pageCount() const { return static_cast<int>(book_->GetPageCount()); }

bool EditorPanel::showPage(int index) {
    if (index < 0 || index >= pageCount()) return false;
    book_->showPage(static_cast<size_t>(index));
    return true;
}

void EditorPanel::updateTitle() { originText_->SetLabel(origin_ + (dirty_ ? "  (modified)" : "") +
                                                               (comparing_ ? "  (comparing: the original is shown, F6 goes back)" : "")); }

void EditorPanel::refreshAll() {
    for (auto* p : pages_) p->refreshAll();
    if (allGrid_) allGrid_->refreshAll();
}

void EditorPanel::refreshParam(int id) {
    for (auto* p : pages_) p->refreshParam(id);
    if (allGrid_) allGrid_->refreshParam(id);
}

void EditorPanel::loadPreset(const vy::Preset& p, const wxString& origin, bool sendToSynth) {
    preset_ = p;
    origin_ = origin;
    dirty_ = false;
    original_ = p;
    comparing_ = false;
    history_.clear();
    showName();
    pendingCc_.clear();
    panelDumpDue_ = 0;
    Freeze();
    refreshAll();
    Thaw();
    updateTitle();
    if (sendToSynth) sendPanel();
}

void EditorPanel::userChanged(const ParamDef& def, int value) {
    if (blockWhileComparing()) {
        CallAfter([this, id = def.id] { refreshParam(id); });  // put the control back
        return;
    }
    const vy::Preset before = preset_;
    preset_.set(def, value);
    if (preset_ == before) return;
    history_.record(before, preset_, userKey(def.id), AppContext::now());
    dirty_ = true;
    updateTitle();
    if (live_->GetValue()) {
        if (def.ccKind != vy::CcKind::None)
            pendingCc_[def.id] = preset_.get(def);
        else
            schedulePanelDump();
    }
    // Keep other views of the same parameter (the "All parameters" list) in sync.
    refreshParam(def.id);
}

void EditorPanel::showName() {
    settingName_ = true;
    name_->ChangeValue(U8(preset_.name()));
    settingName_ = false;
}

void EditorPanel::setClean() {
    leaveCompare("");
    original_ = preset_;
    dirty_ = false;
    updateTitle();
}

// ---- Undo, redo and compare ---------------------------------------------------------------
wxString EditorPanel::describeChange(const vy::Preset& from, const vy::Preset& to, bool withValue) {
    const vy::Differences diff = vy::differences(from, to);
    if (diff.count() != 1) return wxString::Format("%d changes", diff.count());
    if (diff.name) return withValue ? "Name, " + (to.name().empty() ? wxString("empty") : U8(to.name())) : wxString("Name");
    const ParamDef& d = *diff.params.front();
    return paramLabel(d) + (withValue ? ", " + U8(vy::formatValue(d, to.get(d))) : wxString());
}

void EditorPanel::showPreset(const vy::Preset& p) {
    const vy::Differences diff = vy::differences(preset_, p);
    preset_ = p;
    if (live_->GetValue()) {
        bool dump = diff.name;
        for (const ParamDef* d : diff.params) {
            if (d->ccKind != vy::CcKind::None)
                pendingCc_[d->id] = preset_.get(*d);
            else
                dump = true;
        }
        if (dump) schedulePanelDump();
    }
    Freeze();
    refreshAll();
    Thaw();
    showName();
    updateTitle();
}

bool EditorPanel::blockWhileComparing() {
    if (!comparing_) return false;
    a11y::announce(this, "Comparing: the original is shown. Press F6 to go back to your edited sound first.");
    return true;
}

void EditorPanel::undo() {
    if (blockWhileComparing()) return;
    if (!history_.nextUndo()) {
        a11y::announce(this, "Nothing to undo.");
        return;
    }
    const vy::EditHistory::Step step = *history_.nextUndo();
    history_.undo();
    dirty_ = step.before != original_;
    showPreset(step.before);
    a11y::announce(this, "Undo, " + describeChange(step.after, step.before, true));
}

void EditorPanel::redo() {
    if (blockWhileComparing()) return;
    if (!history_.nextRedo()) {
        a11y::announce(this, "Nothing to redo.");
        return;
    }
    const vy::EditHistory::Step step = *history_.nextRedo();
    history_.redo();
    dirty_ = step.after != original_;
    showPreset(step.after);
    a11y::announce(this, "Redo, " + describeChange(step.before, step.after, true));
}

wxString EditorPanel::undoLabel() const {
    const auto* s = history_.nextUndo();
    return s ? "Undo " + describeChange(s->after, s->before, false) : wxString("Undo");
}

wxString EditorPanel::redoLabel() const {
    const auto* s = history_.nextRedo();
    return s ? "Redo " + describeChange(s->before, s->after, false) : wxString("Redo");
}

void EditorPanel::toggleCompare() {
    if (comparing_) {
        leaveCompare("Edited sound");
        return;
    }
    const int count = vy::differences(preset_, original_).count();
    if (count == 0) {
        a11y::announce(this, "Nothing to compare: the sound is the same as the original.");
        return;
    }
    edited_ = preset_;
    comparing_ = true;
    showPreset(original_);
    a11y::announce(this, wxString::Format("Original sound, %d %s", count, count == 1 ? "difference" : "differences"));
}

void EditorPanel::leaveCompare(const wxString& message) {
    if (!comparing_) return;
    comparing_ = false;
    showPreset(edited_);
    if (!message.empty()) a11y::announce(this, message);
}

// ---- Find Setting ---------------------------------------------------------------------------
void EditorPanel::findSettingDialog() {
    wxDialog dlg(this, wxID_ANY, "Find Setting");
    auto* searchLabel = new wxStaticText(&dlg, wxID_ANY, "&Search:");
    auto* search = new wxTextCtrl(&dlg, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(360), -1),
                                  wxTE_PROCESS_ENTER);
    a11y::setName(search, "Search");
    auto* resultsLabel = new wxStaticText(&dlg, wxID_ANY, "&Results:");
    auto* results = new wxListBox(&dlg, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(520), FromDIP(260)));
    a11y::setName(results, "Results");
    auto* buttons = dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
    auto* go = dynamic_cast<wxButton*>(dlg.FindWindow(wxID_OK));
    if (go) go->SetLabel("&Go to setting");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(searchLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(10));
    sizer->Add(search, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
    sizer->Add(resultsLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(10));
    sizer->Add(results, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
    sizer->Add(buttons, 0, wxEXPAND | wxALL, FromDIP(8));
    dlg.SetSizerAndFit(sizer);

    std::vector<const ParamDef*> found;
    auto update = [&] {
        found = vy::searchParams(search->GetValue().utf8_string());
        wxArrayString items;
        for (const ParamDef* d : found) {
            // "Cutoff, 127: Filter and envelopes, Filter"
            items.Add(U8(d->name) + ", " + U8(vy::formatValue(*d, preset_.get(*d))) + ": " + U8(d->page) + ", " +
                      U8(d->group));
        }
        results->Set(items);
        if (!found.empty()) results->SetSelection(0);
        const wxString count = search->GetValue().Trim().empty()
                                   ? wxString("type part of a setting's name")
                                   : found.empty() ? wxString("no settings found")
                                                   : wxString::Format("%zu %s", found.size(),
                                                                      found.size() == 1 ? "setting" : "settings");
        a11y::setName(results, "Results, " + count);
        resultsLabel->SetLabel("&Results (" + count + "):");
        if (go) go->Enable(!found.empty());
    };
    update();
    search->Bind(wxEVT_TEXT, [&](wxCommandEvent&) { update(); });
    // Enter in the search box goes to the selected (first) result; Down moves to the list.
    search->Bind(wxEVT_TEXT_ENTER, [&](wxCommandEvent&) {
        if (!found.empty()) dlg.EndModal(wxID_OK);
        else a11y::announce(&dlg, "No settings found. Try fewer or shorter words.");
    });
    search->Bind(wxEVT_KEY_DOWN, [&](wxKeyEvent& e) {
        if (e.GetKeyCode() == WXK_DOWN && !found.empty()) {
            results->SetFocus();
            return;
        }
        e.Skip();
    });
    results->Bind(wxEVT_LISTBOX_DCLICK, [&](wxCommandEvent&) { dlg.EndModal(wxID_OK); });
    help::set(&dlg, "Find Setting",
              "Finds a setting by name and goes to it. Type part of its name, or several words (\"attack volume\" "
              "finds the volume envelope's attack); the Results list shows each setting found, its value and "
              "the page and group it is on. Press Enter, or choose Go to setting, to go to the selected one: the "
              "page's name is said, then the focus moves to the setting. Escape closes without moving.");
    help::set(search, "Search", "Words to look for in the settings' names, groups and pages. Case does not matter.");
    help::set(results, "Results", "The settings found, best matches first. Enter goes to the selected one.");
    help::enableF1(&dlg);
    search->SetFocus();
    if (dlg.ShowModal() != wxID_OK || found.empty()) return;
    const int sel = results->GetSelection();
    const ParamDef& def = *found[static_cast<size_t>(sel >= 0 ? sel : 0)];
    for (ParamPage* page : pages_) {
        if (page->page() != def.page) continue;
        const int index = book_->FindPage(page);
        if (index != wxNOT_FOUND) book_->showControl(static_cast<size_t>(index), page->controlFor(def.id));
        return;
    }
}

// ---- Copy and randomise -------------------------------------------------------------------------
int EditorPanel::applyEdit(const vy::Preset& p) {
    const int count = vy::differences(preset_, p).count();
    if (count == 0) return 0;
    history_.record(preset_, p, kToolKey | (++toolKey_ & 0xFFFFFF), AppContext::now());
    dirty_ = p != original_;
    showPreset(p);
    return count;
}

void EditorPanel::copyGroupDialog() {
    if (blockWhileComparing()) return;
    std::vector<std::string> groups;
    for (const auto& kind : vy::copyGroups()) groups.insert(groups.end(), kind.begin(), kind.end());
    const auto summaries = [&](const vy::Preset& p) {
        wxArrayString a;
        for (const auto& g : groups) a.Add(U8(vy::groupSummary(p, g)));
        return a;
    };
    const wxArrayString items = summaries(preset_);
    // The sound to copy from: this one, or a preset in the library.
    wxArrayString presets;
    std::vector<int> slots{-1};
    presets.Add("This sound");
    if (library_)
        for (int i = 0; i < vy::kNumSlots; ++i)
            if (library_->slot(i).hasData) {
                slots.push_back(i);
                presets.Add(U8(vy::Library::slotLabel(i) + " " + library_->slot(i).name));
            }
    wxDialog dlg(this, wxID_ANY, "Copy Pot Map or Axis");
    auto* presetLabel = new wxStaticText(&dlg, wxID_ANY, "From &preset:");
    auto* preset = new wxChoice(&dlg, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(420), -1), presets);
    a11y::setName(preset, "From preset");
    preset->SetSelection(0);
    auto* fromLabel = new wxStaticText(&dlg, wxID_ANY, "Copy &from:");
    auto* from = new wxChoice(&dlg, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(420), -1), items);
    a11y::setName(from, "Copy from");
    auto* toLabel = new wxStaticText(&dlg, wxID_ANY, "Copy &to:");
    auto* to = new wxChoice(&dlg, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(420), -1));
    a11y::setName(to, "Copy to");
    auto* note = new wxStaticText(&dlg, wxID_ANY, "Every setting is copied. Ctrl+Z undoes the copy.");
    auto* buttons = dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
    if (auto* ok = dynamic_cast<wxButton*>(dlg.FindWindow(wxID_OK))) ok->SetLabel("&Copy");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(presetLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    sizer->Add(preset, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
    sizer->Add(fromLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    sizer->Add(from, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
    sizer->Add(toLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    sizer->Add(to, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
    sizer->Add(note, 0, wxALL, FromDIP(12));
    sizer->Add(buttons, 0, wxEXPAND | wxALL, FromDIP(8));
    dlg.SetSizerAndFit(sizer);

    const auto slot = [&] { return slots[static_cast<size_t>(std::max(0, preset->GetSelection()))]; };
    // "Copy to" offers the same kind only: the others, or all of them from another preset.
    std::vector<size_t> targets;
    auto update = [&] {
        const size_t source = static_cast<size_t>(std::max(0, from->GetSelection()));
        targets.clear();
        to->Clear();
        size_t first = 0;
        for (const auto& kind : vy::copyGroups()) {
            if (source >= first && source < first + kind.size())
                for (size_t i = first; i < first + kind.size(); ++i)
                    if (i != source || slot() >= 0) {
                        targets.push_back(i);
                        to->Append(items[i]);
                    }
            first += kind.size();
        }
        // From another preset, start with the same pot map or axis here.
        const auto same = std::find(targets.begin(), targets.end(), source);
        to->SetSelection(same == targets.end() ? 0 : static_cast<int>(same - targets.begin()));
    };
    // Start with the kind on the page shown.
    const int shown = book_->GetSelection();
    const bool axes = shown != wxNOT_FOUND && book_->GetPageText(static_cast<size_t>(shown)) == "Touch surface";
    from->SetSelection(axes ? static_cast<int>(vy::copyGroups().front().size()) : 0);
    update();
    from->Bind(wxEVT_CHOICE, [&](wxCommandEvent&) { update(); });
    preset->Bind(wxEVT_CHOICE, [&](wxCommandEvent&) {
        const int sel = from->GetSelection();
        from->Set(slot() >= 0 ? summaries(library_->slot(slot()).preset) : items);
        from->SetSelection(sel);
        update();
    });
    help::set(preset, "From preset",
              "The sound to copy from: the one in the editor, or a preset in the library. Type its location, such as "
              "B015, to move through the list. The preset copied from is not changed.");
    help::set(&dlg, "Copy Pot Map or Axis",
              "Copies every setting of one pot map onto another pot map, or of one touch surface axis (X, Y or A) onto "
              "another axis. The pot map or axis can also come from a preset in the library. For an axis that includes its MIDI control number, so both axes then send the same "
              "controller until you change one. With Live on, the Voyager changes too. Ctrl+Z undoes the whole copy.");
    help::set(from, "Copy from", "The pot map or axis to copy, with what it does now. It is not changed.");
    help::set(to, "Copy to",
              "The pot map or axis whose settings are replaced, with what it does now. Only the same kind is offered: "
              "pot maps for a pot map, axes for an axis.");
    help::enableF1(&dlg);
    from->SetFocus();
    if (dlg.ShowModal() != wxID_OK) return;
    const std::string source = groups[static_cast<size_t>(std::max(0, from->GetSelection()))];
    const std::string target = groups[targets[static_cast<size_t>(std::max(0, to->GetSelection()))]];
    if (blockWhileComparing()) return;
    vy::Preset p = preset_;
    const int other = slot();
    vy::copyGroup(p, other >= 0 ? library_->slot(other).preset : preset_, source, target);
    // "Pot map 1", or "Pot map 1 of B015 Fly Bass".
    const wxString what = U8(source) + (other >= 0 ? " of " + U8(vy::Library::slotLabel(other) + " " + library_->slot(other).name)
                                                   : wxString());
    const int count = applyEdit(p);
    if (count == 0)
        ctx_.announceStatus(U8(target) + " already has the same settings as " + what + ".", false);
    else
        ctx_.announceStatus(what + " copied to " + U8(target) +
                                wxString::Format(", %d %s changed.", count, count == 1 ? "setting" : "settings"),
                            false);
}

void EditorPanel::randomiseDialog() {
    if (blockWhileComparing()) return;
    static const int percents[] = {10, 25, 50, 100};
    wxArrayString amounts;
    amounts.Add("Slight variation, 10%");
    amounts.Add("Moderate variation, 25%");
    amounts.Add("Large variation, 50%");
    amounts.Add("Completely random, 100%");
    wxDialog dlg(this, wxID_ANY, "Randomise");
    auto* amountLabel = new wxStaticText(&dlg, wxID_ANY, "&Amount:");
    auto* amount = new wxChoice(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize, amounts);
    a11y::setName(amount, "Amount");
    amount->SetSelection(randomAmount_);
    auto* box = new wxStaticBoxSizer(wxVERTICAL, &dlg, "Sections to change");
    std::vector<wxCheckBox*> checks;
    for (const auto& page : vy::randomPages()) {
        auto* c = new wxCheckBox(box->GetStaticBox(), wxID_ANY, U8(page));
        c->SetValue(randomSections_.count(page) > 0);
        help::set(c, U8(page), "When checked, the settings on the " + U8(page) + " page are changed.");
        box->Add(c, 0, wxALL, FromDIP(4));
        checks.push_back(c);
    }
    auto* note = new wxStaticText(&dlg, wxID_ANY,
                                  "The volumes, the name and MIDI settings are not changed. Ctrl+Z undoes it.");
    auto* buttons = dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
    if (auto* ok = dynamic_cast<wxButton*>(dlg.FindWindow(wxID_OK))) ok->SetLabel("&Randomise");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(amountLabel, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    sizer->Add(amount, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
    sizer->Add(box, 0, wxEXPAND | wxALL, FromDIP(12));
    sizer->Add(note, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
    sizer->Add(buttons, 0, wxEXPAND | wxALL, FromDIP(8));
    dlg.SetSizerAndFit(sizer);
    help::set(&dlg, "Randomise",
              "Changes the settings of the checked sections at random, starting from the sound in the editor. Use a "
              "small amount for variations on a sound, or completely random for a new one. With Live on, the Voyager "
              "plays the result.\n\n"
              "These are never changed: the master and headphone volumes, the name and category, the Performance page, "
              "external audio, the envelope gates, LFO sync and clock divider, glide modes, and the touch surface's "
              "gate, memory and MIDI control numbers. The touch surface and pot maps are not newly pointed at the "
              "master or headphone volume, one already pointed there is left as it is, and at least one sound source stays on if one was. The level can still "
              "change with the filter, mixer and envelopes, so turn the volume down first.\n\n"
              "Ctrl+Z undoes it all in one step. For another try from the same sound, press Ctrl+Z, then Ctrl+R and "
              "Enter. Without Ctrl+Z, the next one starts from the last result.");
    help::set(amount, "Amount",
              "How far each knob moves towards a random value, and how likely each switch and list is to change.");
    help::enableF1(&dlg);
    dlg.Bind(wxEVT_BUTTON, [&](wxCommandEvent& e) {
        if (std::none_of(checks.begin(), checks.end(), [](wxCheckBox* c) { return c->GetValue(); })) {
            wxMessageBox("No sections are checked, so nothing would change. Check at least one section.", "Randomise",
                         wxOK | wxICON_WARNING, &dlg);
            checks.front()->SetFocus();
            return;
        }
        e.Skip();
    }, wxID_OK);
    amount->SetFocus();
    if (dlg.ShowModal() != wxID_OK) return;
    randomAmount_ = std::max(0, amount->GetSelection());
    randomSections_.clear();
    for (size_t i = 0; i < checks.size(); ++i)
        if (checks[i]->GetValue()) randomSections_.insert(vy::randomPages()[i]);
    if (blockWhileComparing()) return;
    vy::Preset p = preset_;
    vy::randomise(p, {randomSections_.begin(), randomSections_.end()}, percents[randomAmount_], rng_);
    const int count = applyEdit(p);
    ctx_.announceStatus(wxString::Format("Randomised, %d %s changed.", count, count == 1 ? "setting" : "settings"), false);
}

void EditorPanel::schedulePanelDump() { panelDumpDue_ = AppContext::now() + kPanelDumpDelayMs; }

void EditorPanel::flushLive() {
    const int64_t now = AppContext::now();
    if (followDue_ && now >= followDue_ && !ctx_.queue.busy()) {
        followDue_ = 0;
        requestPanel();
    }
    if (pendingCc_.empty() && !panelDumpDue_) return;
    if (!ctx_.midi.outputOpen()) {
        pendingCc_.clear();
        panelDumpDue_ = 0;
        return;
    }
    const uint8_t st = static_cast<uint8_t>(0xB0 | (ctx_.channel & 0x0F));
    for (const auto& [id, value] : pendingCc_) {
        const ParamDef& d = *ParamTable::instance().find(id);
        if (d.ccKind == vy::CcKind::Pair) {
            const int v14 = vy::knobToCc14(value);
            ctx_.sendChannel({st, static_cast<uint8_t>(d.cc), static_cast<uint8_t>(v14 >> 7), st,
                              static_cast<uint8_t>(d.cc + 32), static_cast<uint8_t>(v14 & 0x7F)});
        } else {
            ctx_.sendChannel({st, static_cast<uint8_t>(d.cc), static_cast<uint8_t>(vy::ccFromValue(d, value))});
        }
    }
    pendingCc_.clear();
    if (panelDumpDue_ && now >= panelDumpDue_ && !ctx_.queue.busy()) {
        queuePanelDump();
    }
}

void EditorPanel::requestPanel() {
    vy::TransferJob job;
    job.message = vy::sysex::requestPanel(ctx_.deviceId);
    job.expect = vy::sysex::Kind::PanelDump;
    job.description = "Request panel";
    job.timeoutMs = 3000;
    job.onDone = [this](const vy::sysex::Message* m) {
        if (!m) {
            ctx_.logLine("! No panel dump received (timeout)");
            return;
        }
        // Outside the queue's callback: replacing an edited sound asks first.
        CallAfter([this, p = vy::Preset::fromData(m->data)] { onPanelReceived(p, false); });
    };
    ctx_.queue.add(std::move(job));
}

void EditorPanel::sendPanel() {
    leaveCompare("Compare off: sending the edited sound.");
    queuePanelDump();
}

void EditorPanel::queuePanelDump() {
    panelDumpDue_ = 0;
    pendingCc_.clear();  // the dump carries every value
    vy::TransferJob job;
    job.message = vy::sysex::panelDump(ctx_.deviceId, preset_.data());
    job.description = "Send panel";
    job.gapMs = 100;  // the Voyager does not acknowledge the dump
    ctx_.queue.add(std::move(job));
}

void EditorPanel::initPreset() {
    if (dirty_ && wxMessageBox("Discard changes to the current sound?", "Init", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    loadPreset(vy::Preset::makeInit(), "Init", live_->GetValue() && ctx_.midi.outputOpen());
}

void EditorPanel::onPanelReceived(const vy::Preset& p, bool unsolicited) {
    if (dirty_) {
        const wxString q = unsolicited ? "The Voyager sent its panel sound. Replace the sound you are editing?"
                                       : "Replace the sound you are editing with the Voyager's panel?";
        if (wxMessageBox(q, "Panel received", wxYES_NO | wxICON_QUESTION, this) != wxYES) return;
    }
    loadPreset(p, "Voyager panel", false);
}

// ---- Messages from the synth ---------------------------------------------------------------
void EditorPanel::onChannelMessage(const vy::Bytes& msg) {
    if (msg.size() < 2 || (msg[0] & 0x0F) != ctx_.channel) return;
    if ((msg[0] & 0xF0) == 0xC0) {
        // Program change: the preset changed on the synth (the bank is not sent).
        wxString text = wxString::Format("Preset %d", (msg[1] & 0x7F) + 1);
        if (follow_->GetValue()) {
            if (dirty_)
                text += ". The editor has unsaved changes and was not updated";
            else
                followDue_ = AppContext::now() + kFollowDelayMs;
        }
        ctx_.postAnnouncement("program", text);
        return;
    }
    vy::CcParser::Result r;
    if (!parser_.feed(msg.data(), msg.size(), ctx_.channel, r)) return;
    if (r.def) {
        // Follow the synth's own knobs. This does not count as an unsaved edit in the editor:
        // the Voyager itself has the same change.
        // A knob value that is the same in the 14 bits of the CC pair is not a change (the sound
        // keeps 16 bits).
        const int now = preset_.get(*r.def);
        const bool same = r.def->ccKind == vy::CcKind::Pair ? vy::knobToCc14(now) == vy::knobToCc14(r.value)
                                                            : now == r.value;
        if (!same) {
            leaveCompare("Compare off: the synth sent a change.");
            const vy::Preset before = preset_;
            preset_.set(*r.def, r.value);
            history_.record(before, preset_, synthKey(r.def->id), AppContext::now());
            pendingCc_.erase(r.def->id);  // the synth's value is newer than one waiting to be sent
            refreshParam(r.def->id);
        }
    }
    announceCc(r.def, r.value, r.cc, r.ccValue);
}

void EditorPanel::announceCc(const ParamDef* d, int value, int cc, int ccValue) {
    if (d) {
        ctx_.postAnnouncement(wxString::Format("param:%d", d->id), paramLabel(*d) + ", " + U8(vy::formatValue(*d, value)));
        return;
    }
    // Performance controllers (mod wheel, MOD 1, MOD 2) move while playing: not announced.
    if (cc == 1 || cc == 2 || cc == 4 || cc == 33 || cc == 34 || cc == 36) return;
    if (cc >= 32 && cc < 64) return;  // an LSB without its MSB
    const std::string name = vy::performanceCcName(cc);
    ctx_.postAnnouncement(wxString::Format("cc:%d", cc), name.empty() ? wxString::Format("CC %d, %d", cc, ccValue)
                                                                      : U8(name) + wxString::Format(", %d", ccValue));
}
