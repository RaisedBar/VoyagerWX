// Undo and redo for the preset editor, and the differences between two sounds (for describing
// undo steps and for comparing the edited sound with the original).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Preset.h"

namespace vy {

struct Differences {
    std::vector<const ParamDef*> params;  // in table order
    bool name = false;
    int count() const { return static_cast<int>(params.size()) + (name ? 1 : 0); }
};
Differences differences(const Preset& a, const Preset& b);

// A list of undo steps. A sound is small (125 bytes), so each step keeps the whole sound before
// and after it, which brings everything back exactly. Changes recorded in quick succession with
// the same key (holding an arrow key, turning a knob) are merged into one step.
class EditHistory {
public:
    static constexpr std::size_t kMaxSteps = 500;
    static constexpr int64_t kMergeMs = 1500;

    struct Step {
        Preset before, after;
        uint32_t key = 0;
        int64_t time = 0;
    };

    // Records a change made at 'nowMs'. It joins the last step if that step has the same key,
    // its last change was less than kMergeMs ago, and nothing was undone or redone since. A step
    // that ends where it started is dropped. Recording clears the redo list.
    void record(const Preset& before, const Preset& after, uint32_t key, int64_t nowMs);

    // The step the next undo or redo would revert or apply again (nullptr if none).
    const Step* nextUndo() const { return undo_.empty() ? nullptr : &undo_.back(); }
    const Step* nextRedo() const { return redo_.empty() ? nullptr : &redo_.back(); }
    // Move the step to the other list. The caller then uses its 'before' (undo) or 'after' (redo).
    void undo();
    void redo();
    void clear();

private:
    std::vector<Step> undo_, redo_;
    bool mergeable_ = false;
};

}  // namespace vy
