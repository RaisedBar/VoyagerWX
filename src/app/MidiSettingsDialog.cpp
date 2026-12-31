#include "MidiSettingsDialog.h"

#include <algorithm>

#include "Accessibility.h"
#include "ContextHelp.h"
#include "MidiIO.h"
#include "PortMatch.h"

MidiSettingsDialog::MidiSettingsDialog(wxWindow* parent, const MidiSettings& s)
    : wxDialog(parent, wxID_ANY, "MIDI Settings") {
    auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(10));
    grid->AddGrowableCol(1, 1);

    in_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(280), -1));
    out_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(280), -1));
    wxArrayString channels;
    for (int c = 1; c <= 16; ++c) channels.Add(wxString::Format("%d", c));
    channel_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, channels);
    channel_->SetSelection(s.channel);
    // The Voyager's menu shows the ID as 1-128; the SysEx byte is 0-127 (assumed to be the
    // menu number minus one).
    wxArrayString devs;
    for (int d = 0; d < 128; ++d) devs.Add(wxString::Format("%d (SysEx byte 0x%02X)", d + 1, d));
    device_ = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, devs);
    device_->SetSelection(std::clamp(s.deviceId, 0, 127));
    logChannel_ = new wxCheckBox(this, wxID_ANY, "Log channel messages (CC / program change) as well as SysEx");
    logChannel_->SetValue(s.logChannel);
    live_ = new wxCheckBox(this, wxID_ANY, "Send changes to the synth li&ve when the editor starts");
    live_->SetValue(s.live);
    a11y::setName(in_, "MIDI input port, from synth");
    a11y::setName(out_, "MIDI output port, to synth");
    a11y::setName(channel_, "MIDI channel");
    a11y::setName(device_, "SysEx device ID, as shown on the Voyager");

    // Each label must precede its control in tab order so its mnemonic (Alt+letter) and
    // screen-reader label association point at the right control.
    auto row = [&](const wxString& text, wxWindow* ctrl, int flags) {
        auto* st = new wxStaticText(this, wxID_ANY, text);
        ctrl->MoveAfterInTabOrder(st);
        grid->Add(st, 0, wxALIGN_CENTER_VERTICAL);
        grid->Add(ctrl, 1, flags);
    };
    row("MIDI &input (from synth):", in_, wxEXPAND);
    row("MIDI &output (to synth):", out_, wxEXPAND);
    row("MIDI &channel:", channel_, 0);
    row("SysEx &device ID:", device_, 0);
    logChannel_->MoveAfterInTabOrder(device_);
    grid->AddSpacer(1);
    grid->Add(logChannel_);
    live_->MoveAfterInTabOrder(logChannel_);
    grid->AddSpacer(1);
    grid->Add(live_);

    auto* refresh = new wxButton(this, wxID_ANY, "&Rescan ports");
    refresh->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { fillPorts(in_->GetStringSelection(), out_->GetStringSelection()); });

    auto* note = new wxStaticText(
        this, wxID_ANY,
        "On the Voyager, in Master Mode: set MIDI IN and OUT to on, set the MIDI channels to match, enable "
        "RECEIVE PRESETS (SysEx) and MIDI PRG CHANGE, and check the SYSEX DEVICE ID. Connect both MIDI IN and "
        "MIDI OUT: the editor asks the Voyager for its panel to check the connection.");
    note->Wrap(FromDIP(460));

    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(grid, 0, wxEXPAND | wxALL, FromDIP(12));
    sizer->Add(refresh, 0, wxLEFT | wxRIGHT, FromDIP(12));
    sizer->Add(note, 0, wxALL, FromDIP(12));
    sizer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, FromDIP(12));
    SetSizerAndFit(sizer);
    help::set(this, "MIDI Settings",
              "The MIDI ports, channel and SysEx device ID the editor uses to talk to the Voyager. On the Voyager, in "
              "Master Mode: set MIDI in and out on, set the MIDI channels to match, enable receive presets (SysEx) "
              "and MIDI program change, and check the SysEx device ID. Connect both MIDI in and MIDI out.");
    help::set(in_, "MIDI input", "The port the Voyager's messages arrive on (from its MIDI out).");
    help::set(out_, "MIDI output", "The port used to send to the Voyager (to its MIDI in).");
    help::set(channel_, "MIDI channel",
              "The channel for controllers and program changes; it must match the Voyager's MIDI channel in Master "
              "Mode.");
    help::set(device_, "SysEx device ID",
              "Must match the SysEx device ID in the Voyager's Master Mode, which shows it as 1 to 128.");
    help::set(live_, "Send changes live when the editor starts",
              "Sets whether the Live check box of the Editor tab is checked when the editor starts. With Live on, each change is sent to "
              "the synth as you make it. With Live off, changes stay in the editor until you send them. Changing this also "
              "changes Live now; after that, Live itself can be changed at any time.");
    help::set(logChannel_, "Log channel messages",
              "Also show controllers and program changes in the MIDI log, not just SysEx.");
    help::set(refresh, "Rescan ports", "Lists the MIDI ports again, for example after connecting an interface.");
    help::enableF1(this);
    fillPorts(s.inPort, s.outPort);
    in_->SetFocus();  // the first setting: CreateStdDialogButtonSizer has focused OK
    CentreOnParent();
}

void MidiSettingsDialog::fillPorts(const wxString& in, const wxString& out) {
    auto fill = [](wxChoice* c, const std::vector<std::string>& names, const wxString& sel) {
        c->Clear();
        c->Append("(none)");
        int idx = 0;
        for (size_t i = 0; i < names.size(); ++i) {
            wxString n = wxString::FromUTF8(names[i]);
            c->Append(n);
            if (n == sel) idx = static_cast<int>(i) + 1;
        }
        // Default to the first port that names the Voyager or Moog.
        if (idx == 0 && sel.empty())
            for (size_t i = 0; i < names.size(); ++i)
                if (vy::isVoyagerPortName(names[i])) {
                    idx = static_cast<int>(i) + 1;
                    break;
                }
        c->SetSelection(idx);
    };
    fill(in_, vy::MidiIO::inputPorts(), in);
    fill(out_, vy::MidiIO::outputPorts(), out);
}

MidiSettings MidiSettingsDialog::settings() const {
    MidiSettings s;
    s.inPort = in_->GetSelection() > 0 ? in_->GetStringSelection() : wxString();
    s.outPort = out_->GetSelection() > 0 ? out_->GetStringSelection() : wxString();
    s.channel = std::max(0, channel_->GetSelection());
    s.deviceId = std::max(0, device_->GetSelection());
    s.logChannel = logChannel_->GetValue();
    s.live = live_->GetValue();
    return s;
}
