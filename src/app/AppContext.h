// Shared services used by the editor, librarian and main frame.
#pragma once

#include <wx/string.h>
#include <wx/time.h>

#include <functional>
#include <string>

#include "MidiIO.h"
#include "SysEx.h"
#include "TransferQueue.h"

struct AppContext {
    vy::MidiIO midi;
    vy::TransferQueue queue{[this](const vy::Bytes& b) { return sendRaw(b); }};

    int channel = 0;      // MIDI channel 0-15 used for CCs / program change
    uint8_t deviceId = 0;  // SysEx device ID 0-127
    bool logChannelMessages = false;
    bool quietConnectionCheck = false;  // don't log routine connection checks (panel dump requests / replies)

    static bool isPanelRequest(const vy::Bytes& b) {
        return b.size() == 6 && b[0] == vy::sysex::kStart && b[1] == vy::sysex::kMoog && b[2] == vy::sysex::kVoyager &&
               b[4] == vy::sysex::RequestPanel;
    }

    std::function<void(const wxString&)> log;  // append to the MIDI log
    // Announce a change received from the synth (debounced; a newer text for the same key
    // replaces the waiting one).
    std::function<void(const wxString& key, const wxString& text)> announceChange;

    // Speak a message and show it in the status bar and log ('problem' marks it in the log).
    std::function<void(const wxString&, bool problem)> status;
    void announceStatus(const wxString& message, bool problem) const {
        if (status) status(message, problem);
    }

    void postAnnouncement(const wxString& key, const wxString& text) const {
        if (announceChange) announceChange(key, text);
    }

    static int64_t now() { return wxGetLocalTimeMillis().GetValue(); }

    void logLine(const wxString& s) const {
        if (log) log(s);
    }

    // Any message (SysEx or channel) queued through the transfer queue.
    bool sendRaw(const vy::Bytes& b) {
        if (!midi.outputOpen()) {
            logLine("! MIDI output not open");
            return false;
        }
        const bool sysex = !b.empty() && b[0] == vy::sysex::kStart;
        const bool quiet = (quietConnectionCheck && isPanelRequest(b)) || (!sysex && !logChannelMessages);
        if (!quiet) logLine("> " + wxString::FromUTF8(vy::sysex::toHex(b)));
        bool ok = midi.send(b);
        if (!ok) logLine("! send failed: " + wxString::FromUTF8(midi.lastError()));
        return ok;
    }

    // Channel messages sent at once (live CC edits, program change).
    bool sendChannel(const vy::Bytes& b) {
        if (!midi.outputOpen()) return false;
        if (logChannelMessages) logLine("> " + wxString::FromUTF8(vy::sysex::toHex(b)));
        return midi.send(b);
    }

    // Bank Select (0-6 = A-G). The Voyager needs both controllers, with the bank in CC 32, and changes
    // bank when the program change arrives. With only one of them it stays in its bank.
    vy::Bytes bankSelectMessage(int bank) const {
        const uint8_t st = static_cast<uint8_t>(0xB0 | (channel & 0x0F));
        return {st, 0, 0, st, 32, static_cast<uint8_t>(bank & 0x7F)};
    }
    vy::Bytes programChangeMessage(int program) const {
        return {static_cast<uint8_t>(0xC0 | (channel & 0x0F)), static_cast<uint8_t>(program & 0x7F)};
    }
};
