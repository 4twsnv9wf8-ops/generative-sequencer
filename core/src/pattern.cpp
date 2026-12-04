#include "genseq/pattern.hpp"

namespace genseq {

StepValue readStep(const Pattern& p, LayerKind k, int i) {
    StepValue v;
    switch (k) {
        case LayerKind::Pitch: v.p = p.pitch.at(i); break;
        case LayerKind::Rhythm: v.r = p.rhythm.at(i); break;
        case LayerKind::Velocity: v.v = p.velocity.at(i); break;
        case LayerKind::Artic: v.a = p.artic.at(i); break;
        case LayerKind::Prob: v.pr = p.prob.at(i); break;
        default: break;
    }
    return v;
}
void writeStep(Pattern& p, LayerKind k, int i, const StepValue& v) {
    switch (k) {
        case LayerKind::Pitch: p.pitch.at(i) = v.p; break;
        case LayerKind::Rhythm: p.rhythm.at(i) = v.r; break;
        case LayerKind::Velocity: p.velocity.at(i) = v.v; break;
        case LayerKind::Artic: p.artic.at(i) = v.a; break;
        case LayerKind::Prob: p.prob.at(i) = v.pr; break;
        default: break;
    }
}
int layerLength(const Pattern& p, LayerKind k) {
    switch (k) {
        case LayerKind::Pitch: return p.pitch.length;
        case LayerKind::Rhythm: return p.rhythm.length;
        case LayerKind::Velocity: return p.velocity.length;
        case LayerKind::Artic: return p.artic.length;
        case LayerKind::Prob: return p.prob.length;
        default: return 0;
    }
}
void setLayerLength(Pattern& p, LayerKind k, int len) {
    auto l = static_cast<uint16_t>(clampv(len, 1, kMaxSteps));
    switch (k) {
        case LayerKind::Pitch: p.pitch.length = l; break;
        case LayerKind::Rhythm: p.rhythm.length = l; break;
        case LayerKind::Velocity: p.velocity.length = l; break;
        case LayerKind::Artic: p.artic.length = l; break;
        case LayerKind::Prob: p.prob.length = l; break;
        default: break;
    }
}
bool stepLocked(const Pattern& p, LayerKind k, int i) {
    switch (k) {
        case LayerKind::Pitch: return p.pitch.isLocked(i);
        case LayerKind::Rhythm: return p.rhythm.isLocked(i);
        case LayerKind::Velocity: return p.velocity.isLocked(i);
        case LayerKind::Artic: return p.artic.isLocked(i);
        case LayerKind::Prob: return p.prob.isLocked(i);
        default: return true;
    }
}

void PatternMemory::change(LayerKind k, int i, const StepValue& v) {
    DeltaEntry e;
    e.layer = k; e.step = static_cast<int16_t>(i);
    e.before = readStep(current_, k, i);
    e.after = v;
    if (e.before == e.after) return;
    if (!pending_.entries.push_back(e)) return;   // delta full: change dropped, never partial
    writeStep(current_, k, i, v);
}
void PatternMemory::changeLength(LayerKind k, int len) {
    DeltaEntry e;
    e.layer = k; e.step = -1;
    e.lenBefore = static_cast<uint16_t>(layerLength(current_, k));
    e.lenAfter = static_cast<uint16_t>(clampv(len, 1, kMaxSteps));
    if (e.lenBefore == e.lenAfter) return;
    if (!pending_.entries.push_back(e)) return;
    setLayerLength(current_, k, len);
}
bool PatternMemory::commit() {
    if (pending_.empty()) return false;
    history_.push(pending_);
    pending_.entries.clear();
    return true;
}
bool PatternMemory::undo() {
    Delta d;
    if (!history_.pop_back(d)) return false;
    for (std::size_t j = d.entries.size(); j-- > 0;) {
        const auto& e = d.entries[j];
        if (e.step < 0) setLayerLength(current_, e.layer, e.lenBefore);
        else writeStep(current_, e.layer, e.step, e.before);
    }
    return true;
}
void PatternMemory::restoreOriginal() {
    snapshots_.push(current_);          // never lose the evolved pattern
    current_ = original_;
    history_.clear();
}
bool PatternMemory::recall(std::size_t idxFromNewest) {
    if (idxFromNewest >= snapshots_.size()) return false;
    Pattern p = snapshots_[snapshots_.size() - 1 - idxFromNewest];
    snapshots_.push(current_);
    current_ = p;
    history_.clear();
    return true;
}

} // namespace genseq
