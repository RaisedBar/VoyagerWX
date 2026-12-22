#include "EditHistory.h"

#include <utility>

namespace vy {

Differences differences(const Preset& a, const Preset& b) {
    Differences out;
    for (const ParamDef& d : ParamTable::instance().all())
        if (a.get(d) != b.get(d)) out.params.push_back(&d);
    out.name = a.name() != b.name();
    return out;
}

void EditHistory::record(const Preset& before, const Preset& after, uint32_t key, int64_t nowMs) {
    if (before == after) return;
    redo_.clear();
    if (mergeable_ && !undo_.empty() && undo_.back().key == key && nowMs - undo_.back().time < kMergeMs) {
        Step& step = undo_.back();
        step.after = after;
        step.time = nowMs;
        if (step.before == step.after) {
            undo_.pop_back();
            mergeable_ = false;
        }
        return;
    }
    undo_.push_back(Step{before, after, key, nowMs});
    if (undo_.size() > kMaxSteps) undo_.erase(undo_.begin());
    mergeable_ = true;
}

void EditHistory::undo() {
    if (undo_.empty()) return;
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
    mergeable_ = false;
}

void EditHistory::redo() {
    if (redo_.empty()) return;
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
    mergeable_ = false;
}

void EditHistory::clear() {
    undo_.clear();
    redo_.clear();
    mergeable_ = false;
}

}  // namespace vy
