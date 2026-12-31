#pragma once

#include <wx/wx.h>

#include "AppContext.h"

struct MidiSettings {
    wxString inPort, outPort;
    int channel = 0;   // 0-15
    int deviceId = 0;  // SysEx device ID 0-127
    bool logChannel = false;
    bool live = false;  // whether Live is on when the editor starts
};

class MidiSettingsDialog : public wxDialog {
public:
    MidiSettingsDialog(wxWindow* parent, const MidiSettings& s);
    MidiSettings settings() const;

private:
    void fillPorts(const wxString& in, const wxString& out);

    wxChoice* in_;
    wxChoice* out_;
    wxChoice* channel_;
    wxChoice* device_;
    wxCheckBox* logChannel_;
    wxCheckBox* live_;
};
