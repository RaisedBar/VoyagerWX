// Saves the MIDI connection that last worked with the Voyager to an XML file, so it can be
// restored the next time the application starts. The file also holds a few options.
//
// Location: <user data dir>/settings.xml
//   Windows: %APPDATA%\VoyagerEditor\settings.xml
//   macOS:   ~/Library/Application Support/VoyagerEditor/settings.xml
#pragma once

#include <wx/datetime.h>
#include <wx/string.h>

struct SavedConnection {
    wxString inputPort;    // MIDI port identifiers (RtMidi port names)
    wxString outputPort;
    int channel = 0;       // 0-15
    int deviceId = 0;      // SysEx device ID 0-127
    wxDateTime savedAt;

    // Same connection settings (ignores the timestamp).
    bool sameAs(const SavedConnection& o) const {
        return inputPort == o.inputPort && outputPort == o.outputPort && channel == o.channel &&
               deviceId == o.deviceId;
    }
};

// Options kept in the same file, which users may edit by hand.
struct AppOptions {
    // Seconds to wait after the last parameter message from the synth before announcing it.
    double announceDebounceSeconds = 0.05;
    static constexpr double kMaxDebounceSeconds = 5.0;
    // Seconds between connection checks while connected; 0 = no routine checks.
    int heartbeatSeconds = 30;
    static constexpr int kMaxHeartbeatSeconds = 3600;
};

class ConnectionStore {
public:
    static wxString filePath();
    // Returns false (with 'error' empty) if the file does not exist yet.
    static bool load(SavedConnection& out, wxString& error);
    // Reads the options; missing or invalid values keep their defaults. Returns true if
    // the file has every options entry.
    static bool loadOptions(AppOptions& out);
    static bool save(const SavedConnection& in, const AppOptions& options, wxString& error);
};
