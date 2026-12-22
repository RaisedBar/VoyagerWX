// Help texts for the Voyager Editor, following the Minimoog Voyager User's Manual (the panel
// sections, Edit Mode and the MIDI CC chart).
#include "ContextHelp.h"

#include <map>
#include <regex>

namespace help {

namespace {

wxString U8(const std::string& s) { return wxString::FromUTF8(s); }

// ---- Pages ----------------------------------------------------------------------------------
const std::map<std::string, const char*> kPages = {
    {"Oscillators",
     "The Voyager's three analog oscillators (VCOs), and glide. Oscillator 1 is the reference to which "
     "oscillators 2 and 3 are tuned with their Frequency controls. Each oscillator has an Octave switch and a "
     "continuously variable Wave control. Oscillator 3 can also run at sub-audio rates (3 frequency low) and be "
     "freed from the keyboard, to act as a second LFO."},
    {"Mixer",
     "The Mixer combines the Voyager's five sound sources: the external audio input, the three oscillators and "
     "noise. Each has an on/off switch and a level. High oscillator levels gently overdrive the filter, part of "
     "the Minimoog's \"fat\" sound. The Mixer's output goes to the filters."},
    {"Filter and envelopes",
     "The Voyager has two filters, used as two lowpass filters (one to each output, for a stereo effect) or as a "
     "highpass and a lowpass filter in series (a bandpass filter). Cutoff moves both; Spacing sets the distance "
     "between them.\n\n"
     "Two ADSR envelopes shape the sound over time: the filter envelope moves the cutoff (by the Amount to "
     "filter), and the volume envelope controls the output level. Attack, decay and release each run from 1 ms "
     "to 10 seconds."},
    {"Modulation",
     "The LFO and the two modulation busses. Each bus takes a source (LFO triangle or square, oscillator 3, "
     "sample and hold, MOD 2 or a programmable source), passes it through a shaping control (filter envelope, "
     "velocity, pressure or programmable shaping) and sends it to a destination, up to the bus's Amount.\n\n"
     "The Mod wheel bus is faded in with the modulation wheel (CC 1). The Pedal / on bus is controlled by the "
     "MOD 1 input; with nothing plugged in it is fully on, so its Amount sets the modulation directly."},
    {"Performance",
     "Settings for playing the sound: the pitch bend ranges, keyboard priority and envelope triggering, the "
     "output volumes and the preset's sound category."},
    {"Touch surface",
     "The touch surface produces four control signals: X (left to right position), Y (up and down position), A "
     "(the area of the fingertip, so pressing harder gives more) and a gate while it is touched. Each can be sent "
     "to a destination with an amount and direction, and send a MIDI controller. On the Rack Mount Edition the "
     "same settings apply to the TOUCH inputs of the VX-352 CV expander (Edit Mode 5)."},
    {"Pot mapping",
     "Up to four extra modulation routings, independent of the modulation busses (Edit Mode 5.4). Each map "
     "connects a source to a destination with a direction and an amount. Sources and destinations are "
     "performance controls (such as pitch bend, velocity or MOD 1) or front-panel controls (such as LFO rate)."},
};

// ---- Groups ---------------------------------------------------------------------------------
const std::map<std::string, const char*> kGroups = {
    {"Oscillator 1",
     "Oscillator 1 is the master oscillator to which oscillators 2 and 3 are tuned, so it has no Frequency "
     "control."},
    {"Oscillator 2",
     "Oscillator 2: Frequency tunes it up to 7 semitones above or below oscillator 1. 1-2 sync synchronises it to "
     "oscillator 1."},
    {"Oscillator 3",
     "Oscillator 3: like oscillator 2, plus 3-1 FM (it frequency-modulates oscillator 1), keyboard control and a "
     "low frequency range for use as a second LFO."},
    {"Glide",
     "Glide slides the pitch between notes (a glissando). Glide rate sets how long the slide takes; the Glide "
     "switch (CC 65) turns it on and off."},
    {"External audio",
     "The external audio input: an instrument or line level signal into the Mixer. When the external switch is "
     "off, the EXTERNAL knob scrolls through presets on the Voyager instead."},
    {"Noise",
     "The noise source, a white / pink hybrid. Useful for wind and surf sounds, explosions or to add a little "
     "colour. It is also the input of the sample and hold."},
    {"Filter",
     "The two filters. Cutoff is the main control; Spacing sets the difference between the two filters' cutoff "
     "frequencies (in octaves); Resonance emphasises the cutoff frequency and makes the filter self-oscillate "
     "from about 8 on the dial; Keyboard control amount makes the cutoff follow the keys played."},
    {"Filter envelope",
     "The envelope that moves the filter cutoff. Attack is the time from zero to full, Decay the time down to "
     "the Sustain level, which holds while the gate is on (a key is held), and Release the time back to zero "
     "after the gate ends. Amount to filter adds the envelope to the cutoff (positive) or subtracts it "
     "(negative)."},
    {"Volume envelope",
     "The envelope that controls the volume of the outputs: Attack, Decay, Sustain level and Release, as for the "
     "filter envelope."},
    {"Envelope gates",
     "What starts the envelopes. With the envelope gate on Keyboard, notes trigger them. On On / external, each "
     "envelope uses its programmable gate source (Edit Mode 4.3 and 4.4), by default the envelope gate input, "
     "which is on when nothing is plugged in: the envelopes then sustain without a key, for drones or for "
     "processing external audio."},
    {"LFO",
     "The LFO produces a triangle and a square wave from 0.2 to 50 Hz; both can be used as modulation sources. "
     "Its square wave also clocks the sample and hold, which samples the noise source, so the sample and hold "
     "changes at the LFO rate."},
    {"Mod wheel bus",
     "The modulation bus controlled by the modulation wheel (CC 1 on the Rack Mount Edition). With the wheel all "
     "the way up, the modulation reaches the bus's Amount; with the wheel down there is none."},
    {"Pedal / on bus",
     "The modulation bus controlled by the MOD 1 input (an expression pedal or CV, or CC 2). With nothing "
     "plugged into MOD 1 the bus is fully on at its Amount."},
    {"Programmable shaping 1",
     "One of the two programmable shaping sources (Edit Mode 3.1). Both are added together and used by any "
     "modulation bus whose Shaping is set to on / programmable: the higher the shaping value, the more of the "
     "source reaches the destination. A fixed value can be added as an offset."},
    {"Programmable shaping 2",
     "The second programmable shaping source (Edit Mode 3.2); it is added to the first, and works the same way."},
    {"Pitch bend",
     "Separate up and down ranges for the pitch bend wheel (Edit Mode 1.4), from off to 2 octaves and a fifth, or "
     "a preset value of your own."},
    {"Keyboard", "Which note sounds when several keys are held, and how the envelopes are triggered then."},
    {"Output", "The Voyager's output levels."},
    {"Preset", "Information stored with the preset."},
    {"Touch surface X", "The touch surface's left-to-right position."},
    {"Touch surface Y", "The touch surface's up-and-down position."},
    {"Touch surface A",
     "The area of the fingertip on the touch surface: a light touch covers less of it, pressing harder more."},
    {"Touch surface gate",
     "The gate the touch surface gives while it is touched. It can switch one of the panel switches, restart the "
     "LFO, and send a MIDI controller."},
    {"Touch surface memory",
     "Whether the touch surface's last X and Y values are kept after you lift your finger (Edit Mode 5.2 and 5.3)."},
};

// ---- Parameters (by key; "*" stands for a digit or axis letter) -------------------------------
const std::map<std::string, const char*> kParams = {
    {"osc*.octave",
     "Selects the oscillator's frequency range, in organ stop lengths from 32 foot (lowest) to 1 foot. Each step "
     "is one octave. On 16 foot, MIDI note 93 is A 440 Hz."},
    {"osc*.wave",
     "Morphs the waveform gradually from triangle through sawtooth and square to an ever narrower rectangle. "
     "Modulating it between square and narrow pulse gives pulse width modulation; modulation from the busses "
     "applies to all three oscillators' waves at once."},
    {"osc*.freq",
     "Tunes the oscillator relative to oscillator 1, up to 7 semitones up or down; in the centre it is in unison "
     "(with the octave switches the same). Slightly detuned oscillators give the classic beating chorus sound. "
     "The control has no calibration, so unison may be a little either side of the centre."},
    {"osc.sync12",
     "Synchronises oscillator 2 to oscillator 1: oscillator 2's waveform restarts with each cycle of oscillator 1. "
     "You hear oscillator 1's pitch, with harmonics that move as oscillator 2's frequency is changed; the effect "
     "is strongest with oscillator 2 an octave or more higher."},
    {"osc.fm31",
     "Oscillator 3 frequency-modulates oscillator 1 directly (linear FM, as in classic FM synths), from vibrato and "
     "trills to clangorous or rich tones."},
    {"osc3.kbctrl",
     "When off, oscillator 3 no longer follows the keyboard, for use as a drone or as a modulation source whose "
     "frequency does not change with the key; its Frequency control then has a wider range."},
    {"osc3.lofreq",
     "On (LO): oscillator 3 runs at sub-audio frequencies, as clicks or as a modulation source (a second LFO). "
     "Off (HI): it has the same range as oscillator 2."},
    {"glide.rate", "How long the glide from one note to the next takes, from very fast to very slow."},
    {"glide.on", "Turns glide on or off (also CC 65: 0 to 63 off, 64 to 127 on)."},
    {"glide.mode",
     "When glide is heard while the Glide switch is on (firmware 3.5). Legato means playing a key while another is "
     "held.\n\n"
     "- 1: always.\n"
     "- 2: only when you play legato.\n"
     "- 3: on the second and later notes of a legato phrase, but not when returning to its first held note.\n"
     "- 4: only when returning to the first held note of a legato phrase.\n"
     "- 5: only when you do not play legato.\n"
     "- 6: modes 4 and 5 combined.\n"
     "- 7: always, except when returning to the first held note of a legato phrase.\n"
     "- 8: when playing legato, on for two notes, then off for two notes."},
    {"mixer.ext",
     "The level of the external audio input. Its LED lights as the input overdrives the mixer: faint is gentle "
     "soft clipping, bright is strong overdrive."},
    {"mixer.ext.on", "Switches the external audio input into the mixer."},
    {"mixer.osc*", "The oscillator's level in the mixer. High levels overdrive the filter for a fatter sound."},
    {"mixer.osc*.on", "Switches the oscillator into the mixer."},
    {"mixer.noise", "The level of the noise source in the mixer."},
    {"mixer.noise.on", "Switches the noise source into the mixer."},
    {"filter.cutoff",
     "The cutoff frequency of both filters. In dual lowpass mode, turning it up lets more high frequencies "
     "through and makes the sound brighter; in highpass / lowpass mode it moves the centre of the passband."},
    {"filter.spacing",
     "The difference between the two filters' cutoff frequencies, in octaves. Centred, they are the same, like a "
     "classic Moog filter. In dual lowpass mode, +1 puts the left filter an octave above the right one, giving two "
     "resonant peaks. In highpass / lowpass mode it moves the highpass filter, setting the width of the passband."},
    {"filter.res",
     "Feedback that emphasises the frequencies around the cutoff, giving a vocal quality. It affects the lowpass "
     "filters only. From about 8 on the dial the filter self-oscillates, producing a sine wave at the cutoff "
     "frequency."},
    {"filter.kbamt",
     "How much the cutoff follows the key played: higher keys open the filter more, so the sound keeps its "
     "brightness higher up the keyboard."},
    {"filter.mode",
     "Dual lowpass: two lowpass filters, one to each output, for a stereo effect. Highpass / lowpass: a highpass "
     "and a lowpass filter in series, forming a bandpass filter, on both outputs; Resonance then affects only the "
     "lowpass filter."},
    {"filter.apoles",
     "The slope of filter A (Edit Mode 4.1), which follows the Cutoff control only. In dual lowpass mode it feeds "
     "the right output; in highpass / lowpass mode it is the lowpass filter. Each pole adds 6 dB per octave: 1 pole "
     "sounds very bright, 4 poles (24 dB per octave, the classic Moog filter) smooth and dark."},
    {"filter.bpoles",
     "The slope of filter B (Edit Mode 4.2), which follows Cutoff and Spacing. In dual lowpass mode it feeds the "
     "left output; in highpass / lowpass mode it is the highpass filter. Each pole adds 6 dB per octave."},
    {"fenv.attack", "The time the filter envelope takes to rise from zero to full, from 1 ms to 10 seconds."},
    {"fenv.decay", "The time the filter envelope takes to fall from full to the sustain level, from 1 ms to 10 seconds."},
    {"fenv.sustain", "The level the filter envelope holds while the gate is on (a key is held)."},
    {"fenv.release",
     "The time the filter envelope takes to fall from the sustain level to zero after the gate ends, from 1 ms to "
     "10 seconds (when the Release switch is on)."},
    {"fenv.amount",
     "How much the filter envelope moves the cutoff. Positive values add the envelope to the Cutoff setting, "
     "negative values subtract it."},
    {"venv.attack", "The time the volume envelope takes to rise from zero to full, from 1 ms to 10 seconds."},
    {"venv.decay", "The time the volume envelope takes to fall from full to the sustain level, from 1 ms to 10 seconds."},
    {"venv.sustain", "The volume held while the gate is on (a key is held)."},
    {"venv.release",
     "The time the volume envelope takes to fall to zero after the gate ends, from 1 ms to 10 seconds (when the "
     "Release switch is on)."},
    {"env.gate",
     "What triggers the envelopes: Keyboard (notes), or On / external, where each envelope uses its programmable "
     "gate source. With the default source, the envelope gate input, they then sustain without a key."},
    {"env.release.on",
     "When off, the release stages are much shorter (the switch divides the release times, so with a long "
     "Release setting the end is still not completely abrupt). Also CC 64."},
    {"env.fgate",
     "The gate source of the filter envelope when the envelope gate switch is on On / external (Edit Mode 4.3)."},
    {"env.agate",
     "The gate source of the volume envelope when the envelope gate switch is on On / external (Edit Mode 4.4)."},
    {"lfo.rate", "The LFO's speed, from 0.2 to 50 Hz. It also sets the speed of the sample and hold."},
    {"lfo.sync",
     "What restarts the LFO's cycle: Off (free running, unless the LFO SYNC input is used), MIDI (the divided MIDI "
     "clock), Keyboard (each note on) or Envelope gate. MIDI restarts the analog LFO rather than locking it to the "
     "clock; the Rate control still applies."},
    {"lfo.clockdiv",
     "Divides the incoming MIDI clock to restart the LFO (when LFO sync is MIDI) or to trigger the envelopes (with "
     "MIDI clock as their gate source). There are 48 counts per beat: 96 is a half note, 72 a dotted quarter, 48 a "
     "quarter, 36 a dotted eighth, 24 an eighth, 16 an eighth note triplet and 12 a sixteenth."},
    {"*.source",
     "The modulation source of the bus: the LFO's triangle or square wave, oscillator 3, sample and hold, on / MOD "
     "2 (on when nothing is plugged into MOD 2, also CC 4) or noise / programmable (noise by default, or the "
     "programmable source below)."},
    {"*.dest",
     "Where the bus sends the modulation: the pitch of all oscillators, oscillator 2 or oscillator 3, the filter "
     "cutoff, the oscillators' wave, or LFO rate / programmable (LFO rate by default, or the programmable "
     "destination below)."},
    {"*.shaping",
     "What shapes the amount of modulation before the wheel or MOD 1: the filter envelope, velocity, pressure "
     "(aftertouch) or on / programmable (fully on, or the programmable shaping sources on this page)."},
    {"*.amount",
     "The most modulation the bus sends: at 0 none passes; at the top the full amount reaches the destination when "
     "the wheel (or MOD 1) is all the way up."},
    {"*.pgmsource",
     "The source used when the bus's Source is noise / programmable (Edit Mode 2.1 and 2.3): noise, the filter or "
     "volume envelope, smoothed sample and hold, oscillator 1 or 2, or touch surface X or Y."},
    {"*.pgmdest",
     "The destination used when the bus's Destination is LFO rate / programmable (Edit Mode 2.2 and 2.4)."},
    {"shaping*.source",
     "The source of this programmable shaper: one of 43 sources, including front-panel controls, the wheels, "
     "velocity, pressure, keyboard CV, the touch surface and MOD 1 and 2. For example, keyboard CV makes higher "
     "notes get more modulation; filter cutoff makes the modulation follow the cutoff knob. Fixed value uses only "
     "the fixed value below."},
    {"shaping*.fixedhigh",
     "The coarse part of the fixed value, an offset added to the shaping source (-64 to +64; with the fine part, a "
     "total range of plus or minus 2.5 V)."},
    {"shaping*.fixedlow", "The fine part of the fixed value added to the shaping source (-64 to +64)."},
    {"bend.up",
     "How far the pitch bend wheel bends up: off, 2 semitones, a minor or major third, a fourth (the default), a "
     "fifth, 1 octave, 1 octave and a fifth, 2 octaves, 2 octaves and a fifth, or the preset value."},
    {"bend.down", "How far the pitch bend wheel bends down; the same choices as bend up."},
    {"bend.uppre",
     "The amount used when Bend up amount is preset value. On the Voyager it is set with the EXTERNAL knob while "
     "the wheel is pushed forward."},
    {"bend.downpre", "The amount used when Bend down amount is preset value."},
    {"kb.mode",
     "Which note sounds when more than one key is held (Edit Mode 3.3): the lowest, the highest, the most recent, "
     "or only the first key pressed."},
    {"kb.trigger",
     "How the envelopes are triggered when more than one key is held (Edit Mode 3.4): single trigger (legato: not "
     "retriggered until all keys are released) or multi trigger (each new note retriggers them)."},
    {"out.master", "The main output volume: all the way down silences the Voyager."},
    {"out.headphone", "The volume of the headphone output."},
    {"preset.category",
     "The sound category the preset is assigned to (Edit Mode 6.2)."},
    {"ts.*.dest",
     "What this touch surface signal controls, one of 32 destinations (Edit Mode 5.1). The signal is only "
     "produced while the surface is touched; when the touch surface gate goes on, the front-panel controls of the "
     "destinations are turned off and the X, Y and A voltages set their values."},
    {"ts.*.amount",
     "How much of the destination's range the touch surface covers: off, 25%, 50% or 100%. For example, with "
     "filter cutoff at 50% and the Cutoff knob fully down, touching the far right of the surface opens the filter "
     "as far as turning the knob to the middle."},
    {"ts.*.dir",
     "Normal: as the signal rises (from -5 to +5 V for X and Y, 0 to +5 V for A), the destination's value "
     "increases. Inverted: it decreases."},
    {"ts.*.cc",
     "The MIDI controller this touch surface signal also sends (CC 1 to 31), or off. With a sequencer, use the CC "
     "of the destination; to control other MIDI devices, use the CCs they respond to."},
    {"ts.*.lfosh",
     "Samples this touch surface signal at the rate of the sample and hold gate (normally the LFO square wave). The "
     "sample is taken on both edges of the square wave, so twice per LFO cycle."},
    {"ts.gate.dest",
     "Which panel switch the touch surface gate operates (one of 14, default no switch), for example the external "
     "audio, envelope gate, 1-2 sync or oscillator 3 keyboard control switch."},
    {"ts.gate.dir",
     "Normal: touching the surface turns the switch on, and it is off when the surface is not touched (for "
     "oscillator 3 keyboard control, normal turns it off). Inverted: touching turns the switch off, and it is on "
     "otherwise."},
    {"ts.gate.cc", "The MIDI controller the gate sends, CC 64 to 127, with the value 0 for off and 64 for on."},
    {"ts.gate.ccoff", "When on, the gate sends no MIDI controller."},
    {"ts.gate.lforestart",
     "When on, the gate restarts the LFO, taking a new sample of the X, Y and A voltages. For this to work, LFO "
     "sync must be set to MIDI."},
    {"ts.mem.modbus",
     "Keeps the last X and Y values after you lift your finger, for X and Y used as programmable sources of the "
     "modulation busses. When off, they return to zero (Edit Mode 5.2)."},
    {"ts.mem.global",
     "Keeps the last X and Y values for their direct destinations until the surface is touched again (Edit Mode "
     "5.3)."},
    {"potmap*.source",
     "The source of this map: a performance control (pitch bend, modulation wheel, pressure, velocity, MOD 1, "
     "MOD 2, key pitch) or a front-panel control."},
    {"potmap*.dest", "The destination of this map: a performance control or a front-panel control."},
    {"potmap*.dir",
     "Normal: as the source increases, the destination increases. Inverted: as the source increases, the "
     "destination decreases. For example, key pitch to volume decay, inverted, makes higher notes decay faster."},
    {"potmap*.amount",
     "How much of the destination's range the source covers: off (none), 25% (a quarter), 50% (half) or 100% (all "
     "of it)."},
};

// The key with axis letters and numbers replaced by "*", e.g. "potmap3.dest" -> "potmap*.dest".
std::string genericKey(const std::string& key) {
    static const std::regex digits("[0-9]");
    static const std::regex axis(R"(^ts\.[xya]\.)");
    static const std::regex bus(R"(^(wheel|pedal)\.)");
    std::string k = std::regex_replace(key, digits, "*");
    k = std::regex_replace(k, axis, "ts.*.");
    return std::regex_replace(k, bus, "*.");
}

const char* paramDescription(const vy::ParamDef& d) {
    for (const std::string& k : {d.key, genericKey(d.key)}) {
        auto it = kParams.find(k);
        if (it != kParams.end()) return it->second;
    }
    return nullptr;
}

wxString value(const vy::ParamDef& d, int v) { return U8(vy::formatValue(d, v)); }

}  // namespace

wxString pageText(const std::string& page) {
    auto it = kPages.find(page);
    return it == kPages.end() ? wxString() : U8(it->second);
}

wxString groupText(const std::string& group) {
    auto it = kGroups.find(group);
    return it == kGroups.end() ? wxString() : U8(it->second);
}

wxString paramTitle(const vy::ParamDef& d) {
    if (d.group.empty() || d.name.find(d.group) != std::string::npos) return U8(d.name);
    return U8(d.group + ", " + d.name);
}

wxString paramText(const vy::ParamDef& d, int v) {
    wxString s;
    s << paramTitle(d) << ": " << value(d, v) << ".\n\n";
    if (const char* t = paramDescription(d))
        s << U8(t) << "\n\n";
    else
        s << "No description is available for this setting.\n\n";
    if (!d.note.empty()) s << U8(d.note) << "\n\n";

    if (d.format == vy::Format::Choice) {
        const int count = d.max - d.min + 1;
        if (count <= 45) {
            s << "The choices are:\n";
            for (int i = d.min; i <= d.max; ++i) {
                s << "- " << value(d, i);
                if (i == d.defaultValue) s << " (default)";
                s << "\n";
            }
            s << "\n";
        } else {
            s << "There are " << count << " choices.\n\n";
        }
    } else if (d.format == vy::Format::Toggle) {
        s << "The default is " << value(d, d.defaultValue) << ".\n\n";
    } else {
        s << "Range " << value(d, d.min) << " to " << value(d, d.max) << "; the default (from Appendix C of the "
          << "manual) is " << value(d, d.defaultValue) << ".";
        if (d.isKnob()) s << " Values are shown in the Voyager's display steps.";
        s << "\n\n";
    }

    // How it reaches the Voyager.
    switch (d.ccKind) {
        case vy::CcKind::Pair:
            s << "Sent as CC " << d.cc << " and " << d.cc + 32 << " (14 bit) when Live is on.";
            break;
        case vy::CcKind::Switch:
        case vy::CcKind::Selector: s << "Sent as CC " << d.cc << " when Live is on."; break;
        default:
            s << "An Edit Mode setting without a MIDI controller: with Live on it is sent with a panel dump shortly "
                 "after the change.";
            break;
    }
    s << "\n\n";

    switch (d.format) {
        case vy::Format::Toggle: s << "Press Space to turn it on or off."; break;
        case vy::Format::Choice: s << "Use Up and Down to choose, or type the first letters of a choice."; break;
        default:
            s << "Type a value and press Enter or Tab, or use Up and Down to change it by 1 and Page Up and Page Down for larger steps. "
                 "Ctrl+Home and Ctrl+End set the minimum and maximum, and Ctrl+Delete resets it to the default.";
            break;
    }
    return s;
}

}  // namespace help
