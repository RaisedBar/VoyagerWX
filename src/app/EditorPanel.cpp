#include "EditorPanel.h"

#include <algorithm>

#include "Accessibility.h"
#include "AllParamsGrid.h"
#include "AppContext.h"
#include "ContextHelp.h"

using vy::ParamDef;
using vy::ParamTable;

namespace {
wxString U8(const std::string& s) { return wxString::FromUTF8(s); }
// Wait this long after the last edit of a parameter without a CC before sending the panel.
constexpr int kPanelDumpDelayMs = 400;
// After a program change from the synth, wait this long before asking for the new panel.
constexpr int kFollowDelayMs = 300;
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
    live_->SetValue(true);
    live_->SetToolTip("Front-panel controls are sent at once as MIDI CCs. Settings without a CC (Edit Mode "
                      "settings, the name) are sent as a panel dump when you pause.\nThe Voyager needs "
                      "MIDI IN on and RECEIVE PRESETS enabled.");
    follow_ = new wxCheckBox(this, wxID_ANY, "&Follow preset changes");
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
        preset_.setName(name_->GetValue().utf8_string());
        dirty_ = true;
        if (live_->GetValue()) schedulePanelDump();
        updateTitle();
    });

    book_ = new wxNotebook(this, wxID_ANY);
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
              "Voyager needs MIDI in on and receive presets enabled.");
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

void EditorPanel::takeFocus() { book_->SetFocus(); }

int EditorPanel::pageCount() const { return static_cast<int>(book_->GetPageCount()); }

bool EditorPanel::showPage(int index) {
    if (index < 0 || index >= pageCount()) return false;
    book_->SetSelection(static_cast<size_t>(index));
    buildVisiblePages();
    book_->SetFocus();  // the section tabs, so the screen reader says where we are
    return true;
}

void EditorPanel::updateTitle() { originText_->SetLabel(origin_ + (dirty_ ? "  (modified)" : "")); }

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
    settingName_ = true;
    name_->ChangeValue(U8(preset_.name()));
    settingName_ = false;
    pendingCc_.clear();
    panelDumpDue_ = 0;
    Freeze();
    refreshAll();
    Thaw();
    updateTitle();
    if (sendToSynth) sendPanel();
}

void EditorPanel::userChanged(const ParamDef& def, int value) {
    preset_.set(def, value);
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
        panelDumpDue_ = 0;
        sendPanel();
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
        preset_.set(*r.def, r.value);
        refreshParam(r.def->id);
    }
    announceCc(r.def, r.value, r.cc, r.ccValue);
}

void EditorPanel::announceCc(const ParamDef* d, int value, int cc, int ccValue) {
    if (d) {
        wxString text = U8(d->group) + ", " + U8(d->name) + ", " + U8(vy::formatValue(*d, value));
        // A group name that already says it all ("Glide, Glide rate"): drop the repetition.
        if (U8(d->name).Lower().StartsWith(U8(d->group).Lower())) text = U8(d->name) + ", " + U8(vy::formatValue(*d, value));
        ctx_.postAnnouncement(wxString::Format("param:%d", d->id), text);
        return;
    }
    // Performance controllers (mod wheel, MOD 1, MOD 2) move while playing: not announced.
    if (cc == 1 || cc == 2 || cc == 4 || cc == 33 || cc == 34 || cc == 36) return;
    if (cc >= 32 && cc < 64) return;  // an LSB without its MSB
    const std::string name = vy::performanceCcName(cc);
    ctx_.postAnnouncement(wxString::Format("cc:%d", cc), name.empty() ? wxString::Format("CC %d, %d", cc, ccValue)
                                                                      : U8(name) + wxString::Format(", %d", ccValue));
}
