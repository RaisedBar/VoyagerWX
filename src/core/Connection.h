// Tracks whether a Voyager is connected.
//
// The Voyager does not document a Universal Device Inquiry reply, so the check is a Panel
// Dump Request (F0 04 01 dd 05 F7): a Voyager with SysEx reception enabled answers with a
// panel dump.
//
// - When the MIDI ports change, a check is requested immediately.
// - While connected, a "heartbeat" check is sent after a period without any contact. Any
//   Voyager SysEx message counts as contact, so busy transfers do not trigger checks.
//   The heartbeat can be switched off (heartbeatMs = 0): each check makes the Voyager send
//   its panel, which may briefly show a SysEx message on its display.
// - A missing reply turns a connection into "lost"; checks continue (more often) so a
//   returning synth is reported as reconnected.
//
// The class has no timers or I/O: the caller asks checkDue(), sends the request, and
// reports the reply / timeout. Each report returns an Event describing what changed.
#pragma once

#include <cstdint>

namespace vy {

class ConnectionMonitor {
public:
    enum class State {
        NoPorts,    // input and output are not both open: cannot check
        Checking,   // a check after a port change is pending / in flight
        Connected,
        NotFound,   // no reply after a port change (and not connected before)
        Lost,       // was connected, now no reply
    };
    enum class Event {
        None,
        Connected,    // the Voyager answered after a port change / manual check
        Reconnected,  // answered again after being lost
        NotFound,     // nothing answered after a port change
        Lost,         // an existing connection stopped answering
    };

    int heartbeatMs = 30000;  // check this long after the last contact while connected (0 = never)
    int retryMs = 5000;       // re-check interval while lost / not found

    // Ports were (re)opened. canCheck = both MIDI input and output are open.
    void portsChanged(bool canCheck);
    // Request an immediate check (e.g. MIDI > Check Connection).
    void requestCheck();

    // Should a check be sent now? queueBusy: other transfers are running (heartbeats wait).
    bool checkDue(int64_t nowMs, bool queueBusy) const;
    // True if the next/current check is a routine heartbeat (not a port-change check).
    bool isHeartbeat() const { return !checkRequested_ && state_ != State::Checking; }
    void checkSent(int64_t nowMs);

    Event onReply(int64_t nowMs);
    Event onNoReply(int64_t nowMs);
    // Any message from the synth (keeps the connection alive / triggers a re-check if lost).
    void onTraffic(int64_t nowMs);

    State state() const { return state_; }
    bool connected() const { return state_ == State::Connected; }
    bool everConnected() const { return everConnected_; }
    int64_t lastSent() const { return lastSent_; }

private:
    State state_ = State::NoPorts;
    bool canCheck_ = false;
    bool checkRequested_ = false;
    bool inFlight_ = false;
    bool wasConnected_ = false;  // connected before the current port-change check
    bool everConnected_ = false;
    int64_t lastContact_ = 0;
    int64_t lastSent_ = 0;
};

}  // namespace vy
