#include "SoundTools.h"

#include <algorithm>
#include <set>

namespace vy {

namespace {
const ParamDef* inGroup(const std::string& group, const std::string& name) {
    for (const ParamDef& d : ParamTable::instance().all())
        if (!d.hidden && d.group == group && d.name == name) return &d;
    return nullptr;
}

const std::set<P>& leftAlone() {
    static const std::set<P> s = {
        P::GlideMode, P::AGlideMulti, P::AGlideLegato,                    // depend on the firmware
        P::ExtLevel, P::ExtOn,                                            // external audio
        P::EnvGate, P::FilterGateSource, P::VolumeGateSource,             // could drone or be silent
        P::LfoSync, P::ClockDivider,                                      // could stop the LFO
        P::TsXCc, P::TsYCc, P::TsACc, P::TsGateCc, P::TsGateCcOff,        // MIDI set-up
        P::TsMemoryModBus, P::TsMemoryGlobal, P::TsGateDest, P::TsGateDir,
        P::TsGateLfoRestart,
    };
    return s;
}

// The random values a setting may get, narrower where the rest would often be silent or piercing.
std::pair<int, int> randomRange(const ParamDef& d) {
    switch (static_cast<P>(d.id)) {
        case P::FilterCutoff: return {knobRaw(48), d.max};
        case P::FilterResonance: return {d.min, knobRaw(200)};
        case P::VolumeAttack: return {d.min, knobRaw(160)};
        case P::VolumeSustain: return {knobRaw(64), d.max};
        default: return {d.min, d.max};
    }
}

bool isLoudness(const ParamDef& d, int value) {
    const std::string text = formatValue(d, value);
    return text == "master volume" || text == "headphone volume";
}

struct Source {
    P on, level;
};
constexpr Source kSources[] = {{P::Osc1On, P::Osc1Level}, {P::Osc2On, P::Osc2Level},
                               {P::Osc3On, P::Osc3Level}, {P::NoiseOn, P::NoiseLevel}};
bool audible(const Preset& p, const Source& s) { return p.get(s.on) && p.get(s.level) >= knobRaw(64); }
}  // namespace

const std::vector<std::vector<std::string>>& copyGroups() {
    static const std::vector<std::vector<std::string>> g = {
        {"Pot map 1", "Pot map 2", "Pot map 3", "Pot map 4"},
        {"Touch surface X", "Touch surface Y", "Touch surface A"}};
    return g;
}

bool copyGroup(Preset& p, const std::string& from, const std::string& to) {
    const Preset source = p;
    return copyGroup(p, source, from, to);
}

bool copyGroup(Preset& p, const Preset& source, const std::string& from, const std::string& to) {
    const auto has = [](const std::vector<std::string>& kind, const std::string& g) {
        return std::find(kind.begin(), kind.end(), g) != kind.end();
    };
    const auto& kinds = copyGroups();
    if (std::none_of(kinds.begin(), kinds.end(), [&](const auto& k) { return has(k, from) && has(k, to); }))
        return false;
    for (const ParamDef& d : ParamTable::instance().all())
        if (!d.hidden && d.group == from)
            if (const ParamDef* target = inGroup(to, d.name)) p.set(*target, source.get(d));
    return true;
}

std::string groupSummary(const Preset& p, const std::string& group) {
    std::string text = group + ":";
    const auto value = [&](const char* name) {
        const ParamDef* d = inGroup(group, name);
        return d ? formatValue(*d, p.get(*d)) : std::string();
    };
    const std::string source = value("Source");
    if (!source.empty()) text += " " + source + " to";
    return text + " " + value("Destination") + ", " + value("Amount");
}

const std::vector<std::string>& randomPages() {
    static const std::vector<std::string> pages = {"Oscillators", "Mixer", "Filter and envelopes",
                                                   "Modulation", "Touch surface", "Pot mapping"};
    return pages;
}

bool canRandomise(const ParamDef& d) {
    const auto& pages = randomPages();
    return !d.hidden && std::find(pages.begin(), pages.end(), d.page) != pages.end() &&
           !leftAlone().count(static_cast<P>(d.id));
}

void randomise(Preset& p, const std::vector<std::string>& pages, int percent, std::mt19937& rng) {
    percent = std::clamp(percent, 1, 100);
    const auto pick = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const Preset before = p;
    for (const ParamDef& d : ParamTable::instance().all()) {
        if (!canRandomise(d) || std::find(pages.begin(), pages.end(), d.page) == pages.end()) continue;
        const int now = p.get(d);
        const auto [lo, hi] = randomRange(d);
        if (d.isKnob() || d.format == Format::Number) {
            const int64_t step = static_cast<int64_t>(pick(lo, hi) - now) * percent / 100;
            p.set(d, now + static_cast<int>(step));
        } else if (pick(1, 100) <= percent) {
            int value = pick(lo, hi);
            while (isLoudness(d, value)) value = pick(lo, hi);
            p.set(d, value);
        }
    }
    // A map or axis still pointed at a volume (pot map 1 is by default, with its amount off) stays
    // as it was, so that its amount is not turned up.
    for (const auto& kind : copyGroups())
        for (const auto& group : kind) {
            const ParamDef* dest = inGroup(group, "Destination");
            if (!dest || !isLoudness(*dest, p.get(*dest))) continue;
            for (const ParamDef& d : ParamTable::instance().all())
                if (d.group == group) p.set(d, before.get(d));
        }
    // Keep something to hear: put back the first source that was audible.
    const auto heard = [](const Preset& s) {
        return std::find_if(std::begin(kSources), std::end(kSources), [&](const Source& x) { return audible(s, x); });
    };
    if (const auto* s = heard(before); s != std::end(kSources) && heard(p) == std::end(kSources)) {
        p.set(s->on, before.get(s->on));
        p.set(s->level, before.get(s->level));
    }
}

}  // namespace vy
