// Changes to many settings of a sound at once: copying one pot map or touch surface axis onto
// another, and randomising.
#pragma once

#include <random>
#include <string>
#include <vector>

#include "Preset.h"

namespace vy {

// The groups that can be copied onto each other: the pot maps, and the touch surface axes. Each
// inner list is one kind; its groups have the same settings.
const std::vector<std::vector<std::string>>& copyGroups();

// Copies every setting of group 'from' to the setting of the same name in 'to' (group names as
// in ParamDef::group, both of one kind). Returns false, changing nothing, for other groups.
bool copyGroup(Preset& p, const std::string& from, const std::string& to);
// The same, from another sound ('from' and 'to' can then be the same group).
bool copyGroup(Preset& p, const Preset& source, const std::string& from, const std::string& to);

// What the group does, e.g. "Pot map 1: velocity attack to volume release, 50%".
std::string groupSummary(const Preset& p, const std::string& group);

// The editor pages whose settings can be randomised.
const std::vector<std::string>& randomPages();

// False for settings that randomise leaves alone: everything outside randomPages(), and those that
// could silence the sound, leave it droning, or change its MIDI set-up (external audio, envelope
// gates, clock sync, touch surface MIDI controllers and memory, glide modes).
bool canRandomise(const ParamDef& d);

// Moves the settings of 'pages' towards random values. 'percent' 1-100: how far each knob and number
// moves towards a random value, and how likely each switch and list is to change. New values are
// kept in ranges that can be heard, nothing is newly routed to the master or headphone volume, a pot
// map or axis that stays routed to one is not changed at all, and a sound with an audible source in the mixer keeps one.
void randomise(Preset& p, const std::vector<std::string>& pages, int percent, std::mt19937& rng);

}  // namespace vy
