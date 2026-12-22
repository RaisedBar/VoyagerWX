// Thin wrapper over RtMidi input/output ports.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "SysEx.h"

class RtMidiIn;
class RtMidiOut;

namespace vy {

class MidiIO {
public:
    // Called on RtMidi's thread with each complete incoming message.
    using ReceiveFn = std::function<void(Bytes)>;
    // Called on RtMidi's thread when part of a long SysEx message has arrived.
    using ProgressFn = std::function<void()>;

    MidiIO();
    ~MidiIO();
    MidiIO(const MidiIO&) = delete;
    MidiIO& operator=(const MidiIO&) = delete;

    static std::vector<std::string> inputPorts();
    static std::vector<std::string> outputPorts();

    bool openInput(const std::string& portName, std::string& error);
    bool openOutput(const std::string& portName, std::string& error);
    void closeInput();
    void closeOutput();

    bool inputOpen() const;
    bool outputOpen() const;
    const std::string& inputName() const { return inName_; }
    const std::string& outputName() const { return outName_; }

    void setReceiveCallback(ReceiveFn fn);
    void setProgressCallback(ProgressFn fn);
    bool send(const Bytes& msg);
    const std::string& lastError() const { return lastError_; }

private:
    static void rtCallback(double, std::vector<unsigned char>* msg, void* user);

    std::unique_ptr<RtMidiIn> in_;
    std::unique_ptr<RtMidiOut> out_;
    std::string inName_, outName_;
    std::mutex cbMutex_;
    ReceiveFn receive_;
    ProgressFn progress_;
    sysex::Assembler assembler_;
    std::mutex outMutex_;
    std::string lastError_;
};

}  // namespace vy
