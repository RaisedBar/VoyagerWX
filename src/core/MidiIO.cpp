#include "MidiIO.h"

#include <rtmidi/RtMidi.h>

#include <cstdlib>

namespace vy {

namespace {
// The automatic tests set EDITOR_NO_MIDI, so that the copies of the program they start and change never reach a real
// instrument: there are no ports then, and none can be opened.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)  // getenv
#endif
bool midiTurnedOff() { return std::getenv("EDITOR_NO_MIDI") != nullptr; }
#ifdef _MSC_VER
#pragma warning(pop)
#endif
constexpr const char* kTurnedOff = "MIDI is turned off, because the environment variable EDITOR_NO_MIDI is set.";

template <class Port>
std::vector<std::string> listPorts() {
    std::vector<std::string> names;
    if (midiTurnedOff()) return names;
    try {
        Port p;
        unsigned n = p.getPortCount();
        for (unsigned i = 0; i < n; ++i) names.push_back(p.getPortName(i));
    } catch (const RtMidiError&) {
    }
    return names;
}

template <class Port>
int findPort(Port& p, const std::string& name) {
    unsigned n = p.getPortCount();
    for (unsigned i = 0; i < n; ++i)
        if (p.getPortName(i) == name) return static_cast<int>(i);
    return -1;
}
}  // namespace

MidiIO::MidiIO() = default;

MidiIO::~MidiIO() {
    closeInput();
    closeOutput();
}

std::vector<std::string> MidiIO::inputPorts() { return listPorts<RtMidiIn>(); }
std::vector<std::string> MidiIO::outputPorts() { return listPorts<RtMidiOut>(); }

bool MidiIO::openInput(const std::string& portName, std::string& error) {
    closeInput();
    if (portName.empty()) return true;
    if (midiTurnedOff()) {
        error = kTurnedOff;
        return false;
    }
    try {
        auto in = std::make_unique<RtMidiIn>(RtMidi::UNSPECIFIED, "Voyager Editor In", 1000);
        int idx = findPort(*in, portName);
        if (idx < 0) {
            error = "MIDI input port not found: " + portName;
            return false;
        }
        // Small buffers: on Windows each full buffer is passed on as a piece, and each piece
        // restarts the transfer timeout, so a bank dump (one message of about 18.7 KB, 6 seconds
        // over 5-pin MIDI) is seen to be arriving. 256 KB in all.
        in->setBufferSize(4096, 64);
        in->ignoreTypes(false, true, true);  // receive SysEx, ignore timing and active sense
        in->setCallback(&MidiIO::rtCallback, this);
        in->openPort(static_cast<unsigned>(idx), "Voyager Editor In");
        in_ = std::move(in);
        inName_ = portName;
        return true;
    } catch (const RtMidiError& e) {
        error = e.getMessage();
        return false;
    }
}

bool MidiIO::openOutput(const std::string& portName, std::string& error) {
    closeOutput();
    if (portName.empty()) return true;
    if (midiTurnedOff()) {
        error = kTurnedOff;
        return false;
    }
    try {
        auto out = std::make_unique<RtMidiOut>(RtMidi::UNSPECIFIED, "Voyager Editor Out");
        int idx = findPort(*out, portName);
        if (idx < 0) {
            error = "MIDI output port not found: " + portName;
            return false;
        }
        out->openPort(static_cast<unsigned>(idx), "Voyager Editor Out");
        std::lock_guard<std::mutex> lock(outMutex_);
        out_ = std::move(out);
        outName_ = portName;
        return true;
    } catch (const RtMidiError& e) {
        error = e.getMessage();
        return false;
    }
}

void MidiIO::closeInput() {
    if (in_) {
        try {
            in_->cancelCallback();
            in_->closePort();
            in_.reset();
        } catch (const RtMidiError&) {
            // RtMidi 6.0.0 on Windows: when the device has gone (unplugged or switched off),
            // closePort frees a SysEx buffer, fails and leaves the port marked open; deleting
            // the object would run closePort again and free the buffer twice, corrupting the
            // heap. Leave the object alive instead: a small leak, once per lost device.
            (void)in_.release();
        }
    }
    inName_.clear();
    std::lock_guard<std::mutex> lock(cbMutex_);
    assembler_.reset();
}

void MidiIO::closeOutput() {
    std::lock_guard<std::mutex> lock(outMutex_);
    if (out_) {
        try {
            out_->closePort();
        } catch (const RtMidiError&) {
        }
        out_.reset();
    }
    outName_.clear();
}

bool MidiIO::inputOpen() const { return in_ && in_->isPortOpen(); }
bool MidiIO::outputOpen() const { return out_ && out_->isPortOpen(); }

void MidiIO::setReceiveCallback(ReceiveFn fn) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    receive_ = std::move(fn);
}

bool MidiIO::send(const Bytes& msg) {
    std::lock_guard<std::mutex> lock(outMutex_);
    if (!out_ || msg.empty()) {
        lastError_ = "MIDI output not open";
        return false;
    }
    try {
        // Channel messages may be concatenated (e.g. NRPN = 4 CCs); send them one by one.
        if (msg[0] != sysex::kStart && msg.size() > 3 && msg.size() % 3 == 0) {
            for (size_t i = 0; i < msg.size(); i += 3) out_->sendMessage(&msg[i], 3);
        } else {
            out_->sendMessage(msg.data(), msg.size());
        }
        return true;
    } catch (const RtMidiError& e) {
        lastError_ = e.getMessage();
        return false;
    }
}

void MidiIO::rtCallback(double, std::vector<unsigned char>* msg, void* user) {
    auto* self = static_cast<MidiIO*>(user);
    if (!msg || msg->empty()) return;
    std::lock_guard<std::mutex> lock(self->cbMutex_);
    for (Bytes& m : self->assembler_.feed(Bytes(msg->begin(), msg->end())))
        if (self->receive_) self->receive_(std::move(m));
    if (self->assembler_.assembling() && self->progress_) self->progress_();
}

void MidiIO::setProgressCallback(ProgressFn fn) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    progress_ = std::move(fn);
}

}  // namespace vy
