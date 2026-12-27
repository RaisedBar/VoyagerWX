#include "LibrarianPanel.h"

#include <wx/filename.h>
#include <wx/textdlg.h>

#include <algorithm>
#include <map>
#include <memory>

#include "Accessibility.h"
#include "AppContext.h"
#include "ContextHelp.h"
#include "EditorPanel.h"
#include "TableView.h"

namespace {
wxString U8(const std::string& s) { return wxString::FromUTF8(s); }
enum { ColSlot, ColName, ColCategory, ColStatus };

wxString bankName(int bank) { return wxString::Format("bank %c", vy::Library::bankLetter(bank)); }

// The settings that make up the sound and are stored in a preset: compared after a write.
// Panel-only fields (front-panel state) and unused bits may not be stored by the Voyager.
bool sameSound(const vy::Preset& a, const vy::Preset& b) {
    for (const auto& d : vy::ParamTable::instance().all())
        if (!d.hidden && (d.dumps & vy::InPreset) && a.get(d) != b.get(d)) return false;
    return a.name() == b.name();
}
}  // namespace

LibrarianPanel::LibrarianPanel(wxWindow* parent, AppContext& ctx, EditorPanel& editor)
    : wxPanel(parent), ctx_(ctx), editor_(editor), progressTimer_(this) {
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new wxStaticText(this, wxID_ANY, "Sh&ow:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    wxArrayString banks;
    banks.Add("All banks");
    for (int b = 0; b < vy::kNumBanks; ++b) banks.Add(wxString::Format("Bank %c", vy::Library::bankLetter(b)));
    bankFilter_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, banks);
    bankFilter_->SetSelection(1);
    a11y::setName(bankFilter_, "Show bank");
    top->Add(bankFilter_, 0, wxRIGHT, FromDIP(12));
    top->Add(new wxStaticText(this, wxID_ANY, "Fin&d:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    search_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(180), -1), wxTE_PROCESS_ENTER);
    a11y::setName(search_, "Find");
    top->Add(search_, 0, wxRIGHT, FromDIP(12));
    top->Add(new wxStaticText(this, wxID_ANY, "Sort b&y:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    wxArrayString sorts;  // in the order of vy::SlotSort
    sorts.Add("Location");
    sorts.Add("Name");
    sorts.Add("Category");
    sort_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, sorts);
    sort_->SetSelection(0);
    a11y::setName(sort_, "Sort by");
    top->Add(sort_, 0, wxRIGHT, FromDIP(12));
    favouritesOnly_ = new wxCheckBox(this, wxID_ANY, "Favourites on&ly");
    top->Add(favouritesOnly_, 0, wxALIGN_CENTER_VERTICAL);
    favouritesOnly_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { refreshList(); });
    auto* options = new wxBoxSizer(wxHORIZONTAL);
    selectBank_ = new wxCheckBox(this, wxID_ANY, "Select the &bank on the Voyager before transfers");
    selectBank_->SetValue(true);
    selectBank_->SetToolTip("The Voyager reads and writes single presets in its current bank only. With this on, "
                            "the editor first sends Bank Select and a Program Change (this changes the preset the "
                            "Voyager is playing). Needs MIDI PRG CHANGE enabled on the Voyager.");
    options->Add(selectBank_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    verify_ = new wxCheckBox(this, wxID_ANY, "Ve&rify writes");
    verify_->SetValue(true);
    verify_->SetToolTip("Read every preset back after writing it and compare. The Voyager does not acknowledge "
                        "writes, so this is the only way to know a write arrived.");
    options->Add(verify_, 0, wxALIGN_CENTER_VERTICAL);
    bankFilter_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { refreshList(); });
    sort_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { refreshList(); });
    search_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { refreshList(); });
    // Enter or Down in the Find box moves to the list.
    search_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { moveToList(); });
    search_->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
        if (e.GetKeyCode() == WXK_DOWN && !e.HasAnyModifiers()) moveToList();
        else e.Skip();
    });

    list_ = new TableView(
        this, {{"Location", 80}, {"Name", 260}, {"Category", 130}, {"Status", 160}}, true,
        [this](long row, int col) -> wxString {
            if (row < 0 || row >= static_cast<long>(rows_.size())) return {};
            const int slot = rows_[static_cast<size_t>(row)];
            const vy::Slot& s = lib_.slot(slot);
            switch (col) {
                case ColSlot: return U8(vy::Library::slotLabel(slot));
                case ColName: return U8(s.name);
                case ColCategory: return U8(vy::categoryName(s));
                default: return statusText(slot);
            }
        },
        "Preset slots", "Enter: edit. Ctrl+C copy, Ctrl+V paste, Delete clear, F2 rename.");

    // Command buttons.
    auto* buttons = new wxBoxSizer(wxVERTICAL);
    auto add = [&](const wxString& label, const wxString& tip, auto fn) {
        auto* b = new wxButton(this, wxID_ANY, label);
        b->SetToolTip(tip);
        b->Bind(wxEVT_BUTTON, [fn](wxCommandEvent&) { fn(); });
        buttons->Add(b, 0, wxEXPAND | wxBOTTOM, FromDIP(3));
    };
    auto heading = [&](const wxString& s) {
        auto* st = new wxStaticText(this, wxID_ANY, s);
        st->SetFont(st->GetFont().Bold());
        buttons->Add(st, 0, wxTOP | wxBOTTOM, FromDIP(5));
    };
    heading("From synth");
    add("Fetch selected", "Read the selected presets from the Voyager, one at a time",
        [this] { fetchPresets(selectedSlots()); });
    add("Fetch shown", "Read every shown preset from the Voyager, one at a time",
        [this] {
            if (rows_.empty())
                ctx_.announceStatus("The list is empty, so there is nothing to fetch. Clear the Find box and uncheck Favourites only."
                                    "", true);
            else
                fetchPresets(rows_);
        });
    add("Fetch bank dump", "Ask the Voyager for all 128 presets of the shown bank in one message",
        [this] { fetchBankDump(); });
    heading("To synth");
    add("Send selected...", "Write the selected presets into the same locations on the Voyager (overwrites!)",
        [this] { sendPresets(selectedSlots()); });
    add("Audition", "Send the selected preset to the Voyager's panel (not saved)", [this] { audition(); });
    add("Recall on synth", "Select this preset on the Voyager with Bank Select and Program Change",
        [this] { recallOnSynth(); });
    heading("Editor");
    add("Edit", "Load the selected preset into the editor (and the Voyager's panel)", [this] { loadIntoEditor(); });
    add("Store editor here", "Copy the sound in the editor into the selected slot", [this] { storeFromEditor(); });
    heading("Slots");
    add("Rename...", "Rename the selected slot", [this] { rename(); });
    add("Toggle favourite", "Make the selected presets favourites, or stop (Ctrl+D)", [this] { toggleFavourite(); });
    add("Copy", "Copy selected slots", [this] { copy(); });
    add("Paste", "Paste copied slots starting at the selected slot", [this] { paste(); });
    add("Clear", "Empty the selected slots (local only)", [this] { clearSlots(); });

    auto* middle = new wxBoxSizer(wxHORIZONTAL);
    middle->Add(list_, 1, wxEXPAND | wxRIGHT, FromDIP(6));
    middle->Add(buttons, 0, wxEXPAND);

    auto* bottom = new wxBoxSizer(wxHORIZONTAL);
    gauge_ = new wxGauge(this, wxID_ANY, 100, wxDefaultPosition, wxSize(FromDIP(220), FromDIP(16)));
    a11y::setName(gauge_, "Transfer progress");
    progressText_ = new wxStaticText(this, wxID_ANY, "Idle");
    cancel_ = new wxButton(this, wxID_ANY, "Cancel transfer");
    cancel_->Disable();
    cancel_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { cancelTransfers(); });
    bottom->Add(gauge_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    bottom->Add(progressText_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    bottom->Add(cancel_, 0);

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(top, 0, wxEXPAND | wxALL, FromDIP(6));
    sizer->Add(options, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));
    sizer->Add(middle, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(6));
    sizer->Add(bottom, 0, wxEXPAND | wxALL, FromDIP(6));
    SetSizer(sizer);

    help::set(this, "Librarian tab",
              "A library of the Voyager's 896 presets: 7 banks (A to G) of 128. Presets are read from and written to "
              "the Voyager one at a time, or a whole bank at once with a bank dump, and kept in a library file on this "
              "computer (File menu).");
    help::set(bankFilter_, "Show", "Chooses which bank the list shows, or all banks.");
    help::set(search_, "Find",
              "Shows only the presets that contain every word you type, in their name, sound category or location "
              "(such as B015). Case does not matter, and empty slots are left out. It looks in the bank chosen in "
              "Show: choose All banks to search the whole library. The list's name says how many were found.\n\n"
              "- Enter or Down: move to the list\n"
              "- Ctrl+F: come back here from anywhere on the Librarian tab\n\n"
              "Empty the box to see every slot again. Fetch shown reads only the presets in the list.");
    help::set(sort_, "Sort by",
              "The order of the list: by location, by name from A to Z, or by sound category and then name. Empty "
              "slots come last when sorting by name or category. Only the list changes: the presets keep their "
              "locations.");
    help::set(favouritesOnly_, "Favourites only",
              "Shows only the presets marked as favourites, in the bank chosen in Show. Ctrl+D in the list, or the "
              "Toggle favourite button, marks the selected presets or takes the mark away. Favourites are saved in "
              "the library file; the Voyager does not know about them.");
    help::set(selectBank_, "Select the bank on the Voyager before transfers",
              "The Voyager reads and writes single presets in its current bank only. With this on, the editor first "
              "sends Bank Select and a Program Change, which changes the preset the Voyager is playing. The Voyager "
              "needs MIDI program change enabled in Master Mode.");
    help::set(verify_, "Verify writes",
              "Reads every preset back after writing it and compares it. The Voyager does not acknowledge writes, so "
              "this is the only way to know a write arrived.");
    help::set(list_->control(), "Preset slots",
              "The library's presets: location, name, sound category and status. Select several with Shift or Ctrl. "
              "Find and Sort by, above the list, choose which presets it shows and in what order.\n\n"
              "- Enter: edit the selected preset\n"
              "- Ctrl+C and Ctrl+V: copy and paste (into the locations from the selected one on, whatever the "
              "order of the list)\n"
              "- Delete: clear (in the library only)\n"
              "- F2: rename\n"
              "- Ctrl+D: make the preset a favourite, or stop");
    help::set(gauge_, "Transfer progress", "How far the current transfers have got.");
    help::set(cancel_, "Cancel transfer", "Stops the transfers still waiting (also Esc, MIDI > Cancel Transfers).");
    list_->onActivated = [this] { loadIntoEditor(); };
    // (ControlDown() is the Command key on macOS.)
    list_->onKey = [this](const wxKeyEvent& e) {
        if (e.ControlDown() && e.GetKeyCode() == 'C') copy();
        else if (e.ControlDown() && e.GetKeyCode() == 'V') paste();
        else if (e.GetKeyCode() == WXK_DELETE || e.GetKeyCode() == WXK_BACK) clearSlots();
        else if (e.GetKeyCode() == WXK_F2) rename();
        else if (e.GetModifiers() == wxMOD_CONTROL && e.GetKeyCode() == 'D') toggleFavourite();
        // Windows looks for Alt keys only inside the panel holding the focus (the list's own).
        else if (e.GetModifiers() == wxMOD_ALT && e.GetKeyCode() < 128 && wxIsalpha(e.GetKeyCode()))
            return activateMnemonic(this, list_, static_cast<wxChar>(wxToupper(e.GetKeyCode())));
        else return false;
        return true;
    };
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { updateProgress(); }, progressTimer_.GetId());
    refreshList();
}

wxWindow* LibrarianPanel::listControl() const { return list_->control(); }

int LibrarianPanel::shownBank() const { return bankFilter_->GetSelection() - 1; }

int LibrarianPanel::targetBank() const {
    if (shownBank() >= 0) return shownBank();
    auto sel = selectedSlots();
    return sel.empty() ? 0 : vy::Library::bankOf(sel.front());
}

void LibrarianPanel::focusSearch() {
    search_->SetFocus();
    search_->SelectAll();
}

void LibrarianPanel::moveToList() {
    if (rows_.empty()) {
        a11y::announce(this, listName_ + (favouritesOnly_->GetValue() ? ". Uncheck Favourites only, or change the words in Find."
                                                                    : ". Change the words in Find."));
        return;
    }
    if (list_->selectedRow() < 0) list_->selectRow(0);
    list_->control()->SetFocus();
}

void LibrarianPanel::refreshList() {
    std::vector<int> rows = vy::findSlots(lib_, shownBank(), search_->GetValue().utf8_string(),
                                          static_cast<vy::SlotSort>(sort_->GetSelection()), favouritesOnly_->GetValue());
    if (rows == rows_) {
        list_->refreshAll();
    } else {
        // The list selects rows, not slots: move the selection with its slots, and drop it for slots
        // no longer shown, so that Send or Clear never act on another preset.
        const std::vector<int> selected = selectedSlots();
        rows_ = std::move(rows);
        list_->setRowCount(static_cast<long>(rows_.size()));
        std::vector<long> keep;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (std::find(selected.begin(), selected.end(), rows_[i]) != selected.end())
                keep.push_back(static_cast<long>(i));
        list_->selectRows(keep);
    }
    updateListName();
}

// While searching, the list's name says how many were found: "Preset slots, 3 found".
void LibrarianPanel::updateListName() {
    wxString name = "Preset slots";
    const bool searching = !search_->GetValue().Trim().empty(), only = favouritesOnly_->GetValue();
    if (searching || only) {
        if (!rows_.empty()) {
            name += searching ? wxString::Format(", %zu found", rows_.size())
                              : wxString::Format(", %zu %s", rows_.size(), rows_.size() == 1 ? "favourite" : "favourites");
        } else {
            const size_t all = shownBank() < 0 ? 0
                : vy::findSlots(lib_, -1, search_->GetValue().utf8_string(), vy::SlotSort::Location, only).size();
            name += all ? wxString::Format(", none found in this bank, %zu in all banks", all)
                        : wxString(", none found");
        }
    }
    if (name == listName_) return;
    listName_ = name;
    a11y::setName(list_->control(), name);
}

wxString LibrarianPanel::statusText(int slot) const {
    const vy::Slot& s = lib_.slot(slot);
    if (!s.hasData) return "";
    return wxString(s.favourite ? "favourite preset" : "preset") + (s.modified ? "  [modified]" : "");
}

std::vector<int> LibrarianPanel::selectedSlots() const {
    std::vector<int> v;
    for (long row : list_->selectedRows())
        if (row < static_cast<long>(rows_.size())) v.push_back(rows_[static_cast<size_t>(row)]);
    return v;
}

void LibrarianPanel::markDirty() {
    dirty_ = true;
    refreshList();
}

// ------------------------------------------------------------------------------------
bool LibrarianPanel::newLibrary() {
    lib_.clearAll();
    path_.clear();
    dirty_ = false;
    refreshList();
    return true;
}

bool LibrarianPanel::openLibrary(const wxString& path) {
    vy::Library lib;
    vy::SyxLoadResult r;
    std::string err;
    const int bank = targetBank();
    if (!lib.loadFile(path.utf8_string(), bank, r, err)) {
        wxMessageBox(U8(err), "Open library", wxOK | wxICON_ERROR, this);
        return false;
    }
    if (r.presets == 0 && r.panels > 0) {
        // A single-sound file: offer it to the editor instead.
        editor_.loadPreset(r.panelPresets.front(), wxFileName(path).GetFullName(), false);
        wxMessageBox("The file contains a panel sound; it was loaded into the editor.", "Open library",
                     wxOK | wxICON_INFORMATION, this);
        return true;
    }
    lib_ = lib;
    path_ = path;
    dirty_ = false;
    refreshList();
    ctx_.announceStatus(wxString::Format("Opened %s: %d %s.", wxFileName(path).GetFullName(), r.presets,
                                         r.presets == 1 ? "preset" : "presets"), false);
    if (!r.bankInfo.empty()) ctx_.logLine("Bank dump: " + U8(r.bankInfo));
    return true;
}

bool LibrarianPanel::saveLibrary(const wxString& path) {
    std::string err;
    if (!lib_.saveFile(path.utf8_string(), ctx_.deviceId, err)) {
        wxMessageBox(U8(err), "Save library", wxOK | wxICON_ERROR, this);
        return false;
    }
    for (int i = 0; i < vy::kNumSlots; ++i) lib_.slot(i).modified = false;
    path_ = path;
    dirty_ = false;
    refreshList();
    ctx_.announceStatus(wxString::Format("Saved %d %s to %s.", lib_.filledCount(),
                                         lib_.filledCount() == 1 ? "preset" : "presets", wxFileName(path).GetFullName()),
                        false);
    return true;
}

bool LibrarianPanel::importIntoBank(const wxString& path) {
    vy::Bytes data;
    std::string err;
    if (!vy::readFileBytes(path.utf8_string(), data, err)) {
        wxMessageBox(U8(err), "Import into bank", wxOK | wxICON_ERROR, this);
        return false;
    }
    // Load into a scratch library, then copy the presets into the target bank (whatever bank
    // markers the file has, its presets keep their numbers).
    vy::Library scratch;
    const int bank = targetBank();
    auto r = scratch.loadSyx(data, 0);
    std::vector<int> found;
    for (int i = 0; i < vy::kNumSlots; ++i)
        if (scratch.slot(i).hasData) found.push_back(i);
    if (found.empty()) {
        wxMessageBox(r.undecodedBanks ? U8(r.bankInfo) : wxString("No Voyager presets found in the file."),
                     "Import into bank", wxOK | wxICON_WARNING, this);
        return false;
    }
    int overwrite = 0;
    for (int i : found) overwrite += lib_.slot(vy::Library::slotIndex(bank, vy::Library::programOf(i))).hasData;
    if (overwrite && wxMessageBox(wxString::Format("Import %zu preset(s) into %s, replacing %d existing preset(s)?",
                                                   found.size(), bankName(bank), overwrite),
                                  "Import into bank", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return false;
    for (int i : found) lib_.setPreset(vy::Library::slotIndex(bank, vy::Library::programOf(i)), scratch.slot(i).preset, true);
    markDirty();
    ctx_.announceStatus(wxString::Format("Imported %zu %s into %s from %s.", found.size(),
                                         found.size() == 1 ? "preset" : "presets", bankName(bank),
                                         wxFileName(path).GetFullName()), false);
    return true;
}

bool LibrarianPanel::mergeLibrary(const wxString& path) {
    vy::Library other;
    vy::SyxLoadResult loaded;
    std::string err;
    if (!other.loadFile(path.utf8_string(), targetBank(), loaded, err)) {
        wxMessageBox(U8(err), "Merge library", wxOK | wxICON_ERROR, this);
        return false;
    }
    if (loaded.presets == 0) {
        wxMessageBox("The file has a panel sound but no presets, so nothing was merged. Use File, Import Preset into "
                     "Editor to load it.", "Merge library", wxOK | wxICON_INFORMATION, this);
        return false;
    }
    const vy::MergeResult r = vy::mergeLibrary(lib_, other);
    if (r.added || r.favourites) markDirty();
    wxString text = wxString::Format("Merged %s: %d %s added", wxFileName(path).GetFullName(), r.added,
                                     r.added == 1 ? "preset" : "presets");
    if (r.moved) text += wxString::Format(", %d of them in other slots because theirs were taken", r.moved);
    if (r.duplicates) text += wxString::Format(", %d already in the library", r.duplicates);
    if (r.noRoom) text += wxString::Format(", %d left out because the library is full", r.noRoom);
    ctx_.announceStatus(text + ".", r.noRoom > 0);
    return true;
}

bool LibrarianPanel::exportBank(const wxString& path) {
    const int bank = targetBank();
    if (lib_.filledCount(bank) == 0) {
        wxMessageBox(wxString::Format("%s has no presets to export.", bankName(bank)).Capitalize(), "Export bank",
                     wxOK | wxICON_INFORMATION, this);
        return false;
    }
    std::string err;
    if (!vy::writeFileBytes(path.utf8_string(), lib_.exportBank(ctx_.deviceId, bank), err)) {
        wxMessageBox(U8(err), "Export bank", wxOK | wxICON_ERROR, this);
        return false;
    }
    ctx_.announceStatus(wxString::Format("Exported %d %s of %s to %s.", lib_.filledCount(bank),
                                         lib_.filledCount(bank) == 1 ? "preset" : "presets", bankName(bank),
                                         wxFileName(path).GetFullName()), false);
    return true;
}

void LibrarianPanel::onPresetReceived(const vy::sysex::Message& msg) {
    if (msg.program < 0 || msg.program >= vy::kPresetsPerBank) return;
    // The dump does not say which bank the preset is in.
    const int slot = vy::Library::slotIndex(targetBank(), msg.program);
    lib_.setPreset(slot, vy::Preset::fromData(msg.data), false);
    markDirty();
    ctx_.logLine("Preset received into " + U8(vy::Library::slotLabel(slot)));
}

bool LibrarianPanel::fillBank(int bank, const std::vector<vy::Bytes>& presets, const wxString& what) {
    if (presets.size() != static_cast<size_t>(vy::kPresetsPerBank)) return false;
    if (lib_.filledCount(bank) > 0 &&
        wxMessageBox(wxString::Format("%s: replace the %d preset(s) in %s of the library?", what,
                                      lib_.filledCount(bank), bankName(bank)),
                     "Bank received", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return false;
    for (int p = 0; p < vy::kPresetsPerBank; ++p)
        lib_.setPreset(vy::Library::slotIndex(bank, p), vy::Preset::fromData(presets[static_cast<size_t>(p)]), false);
    markDirty();
    return true;
}

void LibrarianPanel::onBankReceived(const vy::sysex::Message& msg) {
    ctx_.logLine("Bank dump: " + U8(msg.bankInfo));
    if (!msg.bankDecoded) {
        a11y::announce(this, "A bank dump was received, but its layout was not recognised. See the MIDI log.");
        return;
    }
    const int bank = targetBank();
    if (fillBank(bank, msg.bankPresets, "The Voyager sent a bank"))
        a11y::announce(this, wxString::Format("128 presets received into %s.", bankName(bank)));
}

// ------------------------------------------------------------------------------------
bool LibrarianPanel::checkPorts(bool needInput) {
    const bool out = ctx_.midi.outputOpen(), in = ctx_.midi.inputOpen() || !needInput;
    if (out && in) return true;
    ctx_.announceStatus(wxString::Format("The MIDI %s not open, so nothing was sent. Choose the Voyager's ports in MIDI, "
                                         "Settings (Ctrl+M).",
                                         !out && !in ? "input and output are" : !out ? "output is" : "input is"),
                        true);
    return false;
}

// Called after the jobs are queued: with an empty queue, updateProgress() would finish at once.
void LibrarianPanel::startProgress() {
    cancel_->Enable();
    if (!progressTimer_.IsRunning()) progressTimer_.Start(100);
    updateProgress();
}

void LibrarianPanel::updateProgress() {
    auto& q = ctx_.queue;
    int total = q.total(), done = q.completed() + q.failed();
    gauge_->SetRange(std::max(1, total));
    gauge_->SetValue(std::min(done, std::max(1, total)));
    if (q.busy()) {
        progressText_->SetLabel(wxString::Format("%d / %d  %s", done, total, U8(q.currentDescription())));
    } else {
        progressTimer_.Stop();
        if (report_.active())
            progressText_->SetLabel(wxString::Format("Done: %d of %d", report_.done, report_.total));
        // A disabled button loses the focus: move it to the list first.
        if (cancel_->HasFocus()) list_->control()->SetFocus();
        cancel_->Disable();
        refreshList();
        const vy::TransferReport r = report_;
        report_ = {};
        // A bank dump that arrived is announced once it is in the library (fetchBankDump).
        if (r.active() && (r.kind != vy::TransferReport::Kind::BankDump || r.cancelled || r.problem()))
            ctx_.announceStatus(U8(r.text()), r.problem());
    }
}

bool LibrarianPanel::cancelTransfers() {
    if (!report_.active()) return false;
    // Set first: the jobs' callbacks then leave the presets not reached as they are. If the last
    // job has just finished, the normal result is reported.
    report_.cancelled = ctx_.queue.busy() && report_.done < report_.total;
    ctx_.queue.cancelAll();
    updateProgress();
    return true;
}

void LibrarianPanel::queueBankSelect(int bank, int program) {
    if (!selectBank_->GetValue()) return;
    ctx_.logLine(wxString::Format("Selecting %s, preset %d on the Voyager", bankName(bank), program + 1));
    vy::TransferJob b;
    b.message = ctx_.bankSelectMessage(bank);
    b.description = "Bank select " + wxString(vy::Library::bankLetter(bank)).utf8_string();
    b.gapMs = 50;
    ctx_.queue.add(std::move(b));
    vy::TransferJob p;
    p.message = ctx_.programChangeMessage(program);
    p.description = "Program change";
    p.gapMs = 400;  // let the Voyager load the preset before the next request
    ctx_.queue.add(std::move(p));
}

// Groups slots by bank (in order), so each bank is selected once.
static std::map<int, std::vector<int>> byBank(const std::vector<int>& slots) {
    std::map<int, std::vector<int>> m;
    for (int s : slots) m[vy::Library::bankOf(s)].push_back(s);
    return m;
}

void LibrarianPanel::fetchPresets(const std::vector<int>& slots) {
    if (slots.empty()) {
        ctx_.announceStatus("Select one or more presets in the list first.", true);
        return;
    }
    if (!checkPorts(true)) return;
    if (!ctx_.queue.busy()) ctx_.queue.resetCounters();
    report_.begin(vy::TransferReport::Kind::Fetch, static_cast<int>(slots.size()), ctx_.queue.busy());
    for (const auto& [bank, list] : byBank(slots)) {
        queueBankSelect(bank, vy::Library::programOf(list.front()));
        for (int slot : list) {
            vy::TransferJob j;
            const int prog = vy::Library::programOf(slot);
            j.message = vy::sysex::requestPreset(ctx_.deviceId, prog);
            j.expect = vy::sysex::Kind::PresetDump;
            j.program = prog;
            j.timeoutMs = 3000;
            j.description = "Fetch " + vy::Library::slotLabel(slot);
            j.onDone = [this, slot](const vy::sysex::Message* m) {
                if (!m) {
                    if (report_.cancelled) return;
                    report_.noReply.push_back(vy::Library::slotLabel(slot));
                    ctx_.logLine("! No reply for preset " + U8(vy::Library::slotLabel(slot)));
                    return;
                }
                lib_.setPreset(slot, vy::Preset::fromData(m->data), false);
                dirty_ = true;
                ++report_.done;
            };
            ctx_.queue.add(std::move(j));
        }
    }
    startProgress();
}

void LibrarianPanel::fetchBankDump() {
    const int bank = shownBank();
    if (bank < 0) {
        wxMessageBox("Show a single bank first: a bank dump fills the bank that is shown.", "Fetch bank dump",
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!checkPorts(true)) return;
    if (!ctx_.queue.busy()) ctx_.queue.resetCounters();
    report_.begin(vy::TransferReport::Kind::BankDump, 1, ctx_.queue.busy());
    queueBankSelect(bank, 0);
    vy::TransferJob j;
    j.message = vy::sysex::requestAllPresets(ctx_.deviceId);
    j.expect = vy::sysex::Kind::BankDump;
    j.timeoutMs = 20000;  // about 18.7 KB: 6 seconds over 5-pin MIDI (restarted by every piece)
    j.retries = 0;
    j.description = "Fetch " + bankName(bank).utf8_string() + " (bank dump)";
    j.onDone = [this, bank](const vy::sysex::Message* m) {
        if (!m) {
            if (!report_.cancelled) ctx_.logLine("! No bank dump received (timeout)");
            return;
        }
        ++report_.done;
        ctx_.logLine("Bank dump: " + U8(m->bankInfo));
        // Ask outside the transfer queue's callback (the queue keeps running during a dialog).
        if (!m->bankDecoded) {
            CallAfter([this, info = U8(m->bankInfo)] {
                wxMessageBox(info, "Fetch bank dump", wxOK | wxICON_WARNING, this);
            });
            return;
        }
        CallAfter([this, bank, presets = m->bankPresets] {
            if (fillBank(bank, presets, "Bank dump received"))
                ctx_.announceStatus(wxString::Format("Transfer complete: fetched 128 presets into %s.", bankName(bank)),
                                    false);
            else
                ctx_.announceStatus("The bank dump was not used; the library is unchanged.", false);
        });
    };
    ctx_.queue.add(std::move(j));
    startProgress();
}

void LibrarianPanel::sendPresets(const std::vector<int>& slots) {
    std::vector<int> filled;
    for (int s : slots)
        if (lib_.slot(s).hasData) filled.push_back(s);
    if (filled.empty()) {
        wxMessageBox("Select one or more slots that contain a preset.", "Send to synth", wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!checkPorts(verify_->GetValue())) return;
    wxString msg = wxString::Format(
        "Write %zu preset(s) into the Voyager's memory?\n\nThis overwrites the presets stored in the same "
        "locations on the Voyager (e.g. %s).",
        filled.size(), U8(vy::Library::slotLabel(filled.front())));
    if (!selectBank_->GetValue())
        msg += "\n\nThe Voyager writes into its current bank: select the right bank on the Voyager first.";
    if (wxMessageBox(msg, "Send to synth", wxYES_NO | wxICON_WARNING, this) != wxYES) return;
    const bool verify = verify_->GetValue();
    if (!ctx_.queue.busy()) ctx_.queue.resetCounters();
    report_.begin(verify ? vy::TransferReport::Kind::WriteVerified : vy::TransferReport::Kind::WriteUnverified,
                  static_cast<int>(filled.size()), ctx_.queue.busy());
    for (const auto& [bank, list] : byBank(filled)) {
        queueBankSelect(bank, vy::Library::programOf(list.front()));
        for (int slot : list) {
            const int prog = vy::Library::programOf(slot);
            vy::TransferJob w;
            w.message = vy::sysex::presetDump(ctx_.deviceId, prog, lib_.slot(slot).preset.data());
            w.description = "Write " + vy::Library::slotLabel(slot);
            w.gapMs = 300;  // no acknowledgement: give the Voyager time to store it
            if (!verify) {
                // onDone alone cannot tell a sent preset from a cancelled one.
                auto sent = std::make_shared<bool>(false);
                w.onSent = [this, slot, sent] {
                    *sent = true;
                    lib_.slot(slot).modified = false;
                    ++report_.done;
                };
                w.onDone = [this, slot, sent](const vy::sysex::Message*) {
                    if (!*sent && !report_.cancelled) report_.notSent.push_back(vy::Library::slotLabel(slot));
                };
            }
            ctx_.queue.add(std::move(w));
            if (!verify) continue;
            vy::TransferJob r;
            r.message = vy::sysex::requestPreset(ctx_.deviceId, prog);
            r.expect = vy::sysex::Kind::PresetDump;
            r.program = prog;
            r.timeoutMs = 3000;
            r.description = "Verify " + vy::Library::slotLabel(slot);
            r.onDone = [this, slot](const vy::sysex::Message* m) {
                const wxString label = U8(vy::Library::slotLabel(slot));
                if (!m) {
                    if (report_.cancelled) return;
                    report_.noReply.push_back(vy::Library::slotLabel(slot));
                    ctx_.logLine("! " + label + ": no reply when reading the preset back");
                } else if (!sameSound(vy::Preset::fromData(m->data), lib_.slot(slot).preset)) {
                    report_.different.push_back(vy::Library::slotLabel(slot));
                    ctx_.logLine("! " + label + ": the preset read back differs from the one written");
                } else {
                    lib_.slot(slot).modified = false;
                    ++report_.done;
                    ctx_.logLine(label + " written and verified");
                }
            };
            ctx_.queue.add(std::move(r));
        }
    }
    startProgress();
}

void LibrarianPanel::audition() {
    auto sel = selectedSlots();
    if (sel.empty() || !lib_.slot(sel.front()).hasData) {
        ctx_.announceStatus("Select a slot that contains a preset first.", true);
        return;
    }
    if (!checkPorts(false)) return;
    vy::TransferJob j;
    j.message = vy::sysex::panelDump(ctx_.deviceId, lib_.slot(sel.front()).preset.data());
    j.description = "Audition " + vy::Library::slotLabel(sel.front());
    j.gapMs = 100;
    j.onSent = [this, label = U8(vy::Library::slotLabel(sel.front()))] {
        ctx_.announceStatus(label + " sent to the Voyager's panel.", false);
    };
    ctx_.queue.add(std::move(j));
}

void LibrarianPanel::recallOnSynth() {
    auto sel = selectedSlots();
    if (sel.empty()) {
        ctx_.announceStatus("Select a preset in the list first.", true);
        return;
    }
    if (!checkPorts(false)) return;
    int slot = sel.front();
    ctx_.sendChannel(ctx_.bankSelectMessage(vy::Library::bankOf(slot)));
    ctx_.sendChannel(ctx_.programChangeMessage(vy::Library::programOf(slot)));
    ctx_.announceStatus("Bank select and program change sent for " + U8(vy::Library::slotLabel(slot)) + ".", false);
}

void LibrarianPanel::loadIntoEditor() {
    auto sel = selectedSlots();
    if (sel.empty()) return;
    int slot = sel.front();
    if (!lib_.slot(slot).hasData) {
        if (wxMessageBox("This slot is empty. Fetch it from the Voyager?", "Edit", wxYES_NO | wxICON_QUESTION, this) == wxYES)
            fetchPresets({slot});
        return;
    }
    if (editor_.dirty() && wxMessageBox("Discard changes to the sound in the editor?", "Edit",
                                        wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    editor_.loadPreset(lib_.slot(slot).preset, "Library " + U8(vy::Library::slotLabel(slot)), ctx_.midi.outputOpen());
}

void LibrarianPanel::storeFromEditor() {
    auto sel = selectedSlots();
    if (sel.empty()) return;
    int slot = sel.front();
    if (lib_.slot(slot).hasData &&
        wxMessageBox(wxString::Format("Replace %s \"%s\" with the sound in the editor?",
                                      U8(vy::Library::slotLabel(slot)), U8(lib_.slot(slot).name)),
                     "Store", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    lib_.setPreset(slot, editor_.preset(), true);
    editor_.setClean();
    markDirty();
}

void LibrarianPanel::rename() {
    auto sel = selectedSlots();
    if (sel.empty() || !lib_.slot(sel.front()).hasData) return;
    int slot = sel.front();
    wxTextEntryDialog dlg(this, "Preset name (up to 24 characters):", "Rename", U8(lib_.slot(slot).name));
    dlg.SetMaxLength(vy::kNameLength);
    help::set(&dlg, "Rename",
              "Changes the name of the selected preset in the library. Type up to 24 characters, then press "
              "Enter to rename it, or Escape to keep the old name. Only the library on this computer changes, "
              "not the synth.");
    help::enableF1(&dlg);
    if (dlg.ShowModal() != wxID_OK) return;
    lib_.setName(slot, dlg.GetValue().utf8_string());
    markDirty();
}

void LibrarianPanel::toggleFavourite() {
    std::vector<int> slots;
    for (int s : selectedSlots())
        if (lib_.slot(s).hasData) slots.push_back(s);
    if (slots.empty()) {
        ctx_.announceStatus("Select one or more slots that contain a preset first.", true);
        return;
    }
    // With a mixed selection, all become favourites.
    const bool on = std::any_of(slots.begin(), slots.end(), [this](int s) { return !lib_.slot(s).favourite; });
    for (int s : slots) lib_.slot(s).favourite = on;
    const wxString what = slots.size() == 1 ? U8(vy::Library::slotLabel(slots.front()) + " " + lib_.slot(slots.front()).name)
                                            : wxString::Format("%zu presets", slots.size());
    markDirty();
    ctx_.announceStatus(what + (on ? ", favourite." : ", not a favourite."), false);
}

void LibrarianPanel::clearSlots() {
    auto sel = selectedSlots();
    if (sel.empty()) return;
    if (wxMessageBox(wxString::Format("Clear %zu slot(s) in the library? (The Voyager is not changed.)", sel.size()),
                     "Clear", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    for (int s : sel) lib_.clear(s);
    markDirty();
}

void LibrarianPanel::copy() {
    clipboard_.clear();
    for (int s : selectedSlots()) clipboard_.push_back(lib_.slot(s));
    ctx_.logLine(wxString::Format("Copied %zu slot(s)", clipboard_.size()));
}

void LibrarianPanel::paste() {
    auto sel = selectedSlots();
    if (sel.empty() || clipboard_.empty()) return;
    int start = sel.front();
    int n = std::min<int>(static_cast<int>(clipboard_.size()), vy::kNumSlots - start);
    int overwrite = 0;
    for (int i = 0; i < n; ++i) overwrite += lib_.slot(start + i).hasData ? 1 : 0;
    // The locations are named, because a search or sort can put them out of sight.
    wxString where = U8(vy::Library::slotLabel(start));
    if (n > 1) where += " to " + U8(vy::Library::slotLabel(start + n - 1));
    if (overwrite &&
        wxMessageBox(wxString::Format("Paste %d slot(s) into %s, replacing %d existing preset(s)?", n, where, overwrite),
                     "Paste", wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;
    for (int i = 0; i < n; ++i) {
        lib_.slot(start + i) = clipboard_[static_cast<size_t>(i)];
        lib_.slot(start + i).modified = true;
    }
    markDirty();
    ctx_.announceStatus(wxString::Format("Pasted %d %s into %s.", n, n == 1 ? "slot" : "slots", where), false);
}
