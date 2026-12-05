// Variation, stage 1 (docs/VARIATION.md): operations and lanes, intensity, references, timing and replacement,
// history, slots, freeze, isolation, Stop then Play, the Turing register and its layer, the Euclidean rhythm.
#include <string>
#include <vector>
#include "genseq/engine.hpp"
#include "genseq/json.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
const char* kScene = R"({ "seed": 11, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
    { "id": "s", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "pitchLength": 8, "rhythmLength": 16, "density": 0.5 } },
    { "id": "t", "engine": "turing", "channel": 2, "step": "1/16", "turing": { "length": 16, "knob": 1000 } },
    { "id": "e", "engine": "euclidean", "channel": 3, "step": "1/16", "euclid": { "steps": 16, "pulses": 5 } } ] })";

SceneConfig scene() {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(kScene, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
OutBuffer& buf() { static OutBuffer b; return b; }
std::vector<OutEvent> renderTo(Engine& e, MusicalTime end) {
    std::vector<OutEvent> all;
    for (MusicalTime t = e.now(); t < end;) {
        t = std::min(end, t + noteValue(1, 96)); buf().clear(); e.render(t, buf());
        all.insert(all.end(), buf().begin(), buf().end());
    }
    return all;
}
void cmd(Engine& e, const Command& c) { buf().clear(); e.apply(c, buf()); }
void step(Engine& e) { renderTo(e, e.now() + noteValue(1, 8)); }
VarySpec spec(VaryOp op, uint8_t targets, VaryExtent x = VaryExtent::Few, int intensity = 500, VarySource src = VarySource::Reference) {
    VarySpec s; s.op = op; s.targets = targets; s.extent = x; s.intensity = intensity; s.source = src; return s;
}
void vary(Engine& e, int voice, const VarySpec& s) { cmd(e, cmdVary(voice, s, VaryWhen::Step)); step(e); }
void mem(Engine& e, int voice, VaryMemOp op, int b = 0) { cmd(e, cmdVaryMemory(voice, op, b, VaryWhen::Step)); step(e); }
template <class L> int diff(const L& a, const L& b) {
    int n = a.length != b.length ? 1000 : 0;
    for (int i = 0; i < std::min(a.length, b.length); ++i) n += !(a.at(i) == b.at(i));
    return n;
}
int notes(const Pattern& p) { int k = 0; for (int i = 0; i < p.rhythm.length; ++i) k += p.rhythm.at(i).type == RhythmStep::Type::Trigger; return k; }
std::vector<OutEvent> channel(const std::vector<OutEvent>& ev, int ch) {
    std::vector<OutEvent> o;
    for (const auto& x : ev) if ((x.status & 0x0F) == ch) o.push_back(x);
    return o;
}
constexpr MusicalTime kBar = kQuarter * 4;
} // namespace

TEST_CASE("variation: pitch varies alone, rhythm varies alone, each lane on its own") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern p0 = e.voice(0).mem.current();
    vary(e, 0, spec(VaryOp::Vary, VaryPitch, VaryExtent::Half, 700));
    const Pattern p1 = e.voice(0).mem.current();
    CHECK(diff(p0.pitch, p1.pitch) > 0);
    CHECK_EQ(diff(p0.rhythm, p1.rhythm), 0);
    CHECK_EQ(diff(p0.velocity, p1.velocity), 0);
    vary(e, 0, spec(VaryOp::Vary, VaryRhythm, VaryExtent::Half, 700));   // from the reference: the pitches come back
    const Pattern p2 = e.voice(0).mem.current();
    CHECK(diff(p0.rhythm, p2.rhythm) > 0);
    CHECK_EQ(diff(p0.pitch, p2.pitch), 0);
    CHECK_EQ(notes(p0), notes(p2));                                // rhythm variation redistributes, it keeps the notes
    for (uint8_t lane : {uint8_t(VaryVelocity), uint8_t(VaryGate), uint8_t(VaryOctave)}) {
        vary(e, 0, spec(VaryOp::Vary, lane, VaryExtent::Most, 900));
        const Pattern& q = e.voice(0).mem.current();
        CHECK(diff(p0.velocity, q.velocity) + diff(p0.artic, q.artic) + diff(p0.pitch, q.pitch) > 0);
        CHECK_EQ(diff(p0.rhythm, q.rhythm), 0);
        if (lane != VaryOctave) CHECK_EQ(diff(p0.pitch, q.pitch), 0);
    }
}

TEST_CASE("variation: every operation on every lane changes only its lane; pitches stay in scale and range") {
    for (int op = 0; op < kVaryOps; ++op)
        for (uint8_t lane : {uint8_t(VaryPitch), uint8_t(VaryRhythm), uint8_t(VaryVelocity), uint8_t(VaryGate)}) {
            Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
            const Pattern p0 = e.voice(0).mem.current();
            vary(e, 0, spec(static_cast<VaryOp>(op), lane, VaryExtent::All, 600));
            const Pattern& q = e.voice(0).mem.current();
            if (lane != VaryPitch) CHECK_EQ(diff(p0.pitch, q.pitch), 0);
            if (lane != VaryRhythm) CHECK_EQ(diff(p0.rhythm, q.rhythm), 0);
            if (lane != VaryVelocity) CHECK_EQ(diff(p0.velocity, q.velocity), 0);
            if (lane != VaryGate) CHECK_EQ(diff(p0.artic, q.artic), 0);
            for (int i = 0; i < q.pitch.length; ++i)
                for (const auto& r : q.pitch.at(i).notes) {
                    const int m = realizeIn(r, q.authored, e.voice(0).cfg.registerBase);
                    CHECK(m >= e.voice(0).cfg.constraints.low && m <= e.voice(0).cfg.constraints.high);
                    CHECK_EQ(r.alteration, 0);
                }
        }
}

TEST_CASE("variation: intensity means distance — small steps at low intensity, leaps at high") {
    auto spanOf = [](int intensity) {
        int total = 0;
        for (int k = 0; k < 12; ++k) {
            Engine e; std::string err; e.prepare(scene(), &err);
            const Pattern p0 = e.voice(0).mem.current();
            for (int j = 0; j <= k; ++j) vary(e, 0, spec(VaryOp::Vary, VaryPitch, VaryExtent::All, intensity));
            const Pattern& q = e.voice(0).mem.current();
            for (int i = 0; i < q.pitch.length; ++i) total += std::abs(q.pitch.at(i).notes[0].degree - p0.pitch.at(i).notes[0].degree);
        }
        return total;
    };
    CHECK(spanOf(0) * 2 < spanOf(1000));
}

TEST_CASE("variation: from the reference by default, from what plays on request; Keep promotes; original apart") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern orig = e.voice(0).mem.current();
    for (int k = 0; k < 6; ++k) {                                  // alternatives to one idea: never further than one change
        vary(e, 0, spec(VaryOp::Vary, VaryPitch, VaryExtent::One));
        CHECK(diff(orig.pitch, e.voice(0).mem.current().pitch) <= 1);
    }
    for (int k = 0; k < 6; ++k) vary(e, 0, spec(VaryOp::Vary, VaryPitch, VaryExtent::One, 500, VarySource::Current));
    CHECK(diff(orig.pitch, e.voice(0).mem.current().pitch) > 1);  // development piles up
    CHECK(e.voice(0).var.differs);
    mem(e, 0, VaryMemOp::Promote);                                 // Keep: this is the idea now
    CHECK(!e.voice(0).var.differs);
    const Pattern kept = e.voice(0).mem.current();
    vary(e, 0, spec(VaryOp::Regenerate, VaryPitch, VaryExtent::All, 1000));
    mem(e, 0, VaryMemOp::Reference);
    CHECK(e.voice(0).mem.current().pitch == kept.pitch);
    mem(e, 0, VaryMemOp::Original);
    CHECK(e.voice(0).mem.current().pitch == orig.pitch);
    CHECK(e.voice(0).var.reference.p.pitch == kept.pitch);         // the reference stays
}

TEST_CASE("variation: lands at the next bar; a newer press replaces the waiting one; undo and redo") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    renderTo(e, kBar + kQuarter);
    const Pattern before = e.voice(0).mem.current();
    cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryPitch), VaryWhen::Bar));
    cmd(e, cmdVary(0, spec(VaryOp::Reverse, VaryRhythm, VaryExtent::All), VaryWhen::Bar));
    CHECK(e.voice(0).var.pending);
    CHECK_EQ(e.voice(0).var.pendingAt, 2 * kBar);
    renderTo(e, 2 * kBar - noteValue(1, 32));
    CHECK(e.voice(0).mem.current() == before);
    renderTo(e, 2 * kBar + noteValue(1, 32));
    CHECK(!e.voice(0).var.pending);
    const Pattern after = e.voice(0).mem.current();
    CHECK_EQ(e.voice(0).var.undoN, 1);                             // one variation landed: the second
    CHECK(after.pitch == before.pitch);
    CHECK(!(after.rhythm == before.rhythm));
    CHECK_EQ(e.voice(0).var.serial, 1u);
    CHECK(e.voice(0).var.log[0].spec.op == VaryOp::Reverse);
    mem(e, 0, VaryMemOp::Undo);
    CHECK(e.voice(0).mem.current() == before);
    mem(e, 0, VaryMemOp::Redo);
    CHECK(e.voice(0).mem.current() == after);
}

TEST_CASE("variation: locked steps and layers are never changed") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    for (int i = 0; i < 8; i += 2) cmd(e, {CommandType::SetStepLock, 0, static_cast<int>(LayerKind::Pitch), i, 1});
    cmd(e, {CommandType::SetLayerLock, 0, static_cast<int>(LayerKind::Velocity), 1, 0});
    for (int i = 0; i < 16; i += 3) cmd(e, {CommandType::SetStepLock, 0, static_cast<int>(LayerKind::Rhythm), i, 1});
    const Pattern p0 = e.voice(0).mem.current();
    for (int op = 0; op < kVaryOps; ++op)
        for (int k = 0; k < 3; ++k) vary(e, 0, spec(static_cast<VaryOp>(op), VaryAll, VaryExtent::All, 1000, VarySource::Current));
    const Pattern& q = e.voice(0).mem.current();
    for (int i = 0; i < 8; i += 2) CHECK(q.pitch.at(i) == p0.pitch.at(i));
    for (int i = 0; i < 16; i += 3) CHECK(q.rhythm.at(i) == p0.rhythm.at(i));
    CHECK_EQ(diff(q.velocity, p0.velocity), 0);
    CHECK(diff(q.pitch, p0.pitch) > 0);
}

TEST_CASE("variation: deterministic, logged, and invisible to evolution's own draws") {
    auto run = [](bool vary_) {
        SceneConfig sc = scene();
        sc.voices[0].mutation.every = MutationBoundary::Step; sc.voices[0].mutation.prob = probFromPermille(300); sc.voices[0].mutation.maxPerCycle = 4;
        Engine e; std::string err; e.prepare(sc, &err);
        renderTo(e, kBar);
        if (vary_) cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryGate, VaryExtent::Few, 500, VarySource::Current), VaryWhen::Step));
        renderTo(e, 4 * kBar);
        return e.voice(0).mem.current();
    };
    CHECK(run(true) == run(true));
    const Pattern a = run(false), b = run(true);
    CHECK(a.pitch == b.pitch);                                     // evolution went the same way …
    CHECK(a.rhythm == b.rhythm);
    CHECK(!(a.artic == b.artic));                                  // … and the variation is there
}

TEST_CASE("variation: isolated — other voices, macros and performance values are untouched") {
    auto run = [](bool vary_) {
        Engine e; std::string err; e.prepare(scene(), &err);
        cmd(e, cmdSetMacro(static_cast<Macro>(0), 0.8));
        cmd(e, {CommandType::SetVoicePerf, 0, static_cast<int32_t>(VoicePerf::Density), 1500, 0});
        std::vector<OutEvent> ev = renderTo(e, kBar);
        auto more = [&](MusicalTime t) { auto x = renderTo(e, t); ev.insert(ev.end(), x.begin(), x.end()); };
        if (vary_) {
            cmd(e, cmdVary(0, spec(VaryOp::Regenerate, VaryAll, VaryExtent::All, 1000), VaryWhen::Step));
            more(kBar + kQuarter);
            cmd(e, cmdVaryMemory(0, VaryMemOp::Undo, 0, VaryWhen::Step));
            more(kBar + 2 * kQuarter);
            cmd(e, cmdVaryMemory(0, VaryMemOp::Original, 0, VaryWhen::Step));
        }
        more(4 * kBar);
        const Voice& v = e.voice(0);
        return std::make_tuple(channel(ev, 1), channel(ev, 2), v.mb.density, v.cfg.densityPermille, v.mb.velOffset, v.mb.gateScale);
    };
    const auto a = run(false), b = run(true);
    CHECK(std::get<0>(a) == std::get<0>(b));
    CHECK(std::get<1>(a) == std::get<1>(b));
    CHECK(std::get<2>(a) == std::get<2>(b));
    CHECK(std::get<3>(a) == std::get<3>(b));
    CHECK(std::get<4>(a) == std::get<4>(b));
    CHECK(std::get<5>(a) == std::get<5>(b));
}

TEST_CASE("variation: slots keep a version and recall it at the moment chosen") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    vary(e, 0, spec(VaryOp::Vary, VaryPitch | VaryRhythm, VaryExtent::Half));
    const Pattern a = e.voice(0).mem.current();
    mem(e, 0, VaryMemOp::Store, 0);
    CHECK_EQ(e.voice(0).var.slotMask, 1);
    vary(e, 0, spec(VaryOp::Regenerate, VaryAll, VaryExtent::All, 1000));
    CHECK(!(e.voice(0).mem.current() == a));
    cmd(e, cmdVaryMemory(0, VaryMemOp::Recall, 0, VaryWhen::Beat));
    CHECK(!(e.voice(0).mem.current() == a));
    renderTo(e, e.now() + kQuarter + noteValue(1, 16));
    CHECK(e.voice(0).mem.current() == a);
}

TEST_CASE("variation: freezing holds evolution; its draws go on, so unfreezing shifts nothing") {
    auto run = [](bool freeze) {
        SceneConfig sc = scene();
        sc.voices[0].mutation.every = MutationBoundary::Step; sc.voices[0].mutation.prob = kProbOne; sc.voices[0].mutation.maxPerCycle = 1000;
        sc.voices[1].turing.knob = 0;
        Engine e; std::string err; e.prepare(sc, &err);
        if (freeze) { cmd(e, cmdVaryMemory(0, VaryMemOp::Freeze, 1)); cmd(e, cmdVaryMemory(1, VaryMemOp::Freeze, 1)); }
        const Pattern p0 = e.voice(0).mem.current();
        renderTo(e, kBar / 2);
        const uint64_t r0 = e.voice(1).reg;
        renderTo(e, kBar / 2 + kBar);                              // one turn of a 16-step register
        const bool held = e.voice(0).mem.current() == p0 && e.voice(1).reg == r0;
        if (freeze) { cmd(e, cmdVaryMemory(0, VaryMemOp::Freeze, 0)); cmd(e, cmdVaryMemory(1, VaryMemOp::Freeze, 0)); }
        Rng m = e.voice(0).rMutWhat, t = e.voice(1).rTuring;     // copies: where the streams stand
        return std::make_tuple(held, m.next(), t.next());
    };
    const auto f = run(true), g = run(false);
    CHECK(std::get<0>(f));
    CHECK(!std::get<0>(g));
    CHECK_EQ(std::get<1>(f), std::get<1>(g));                     // the same draws were made
    CHECK_EQ(std::get<2>(f), std::get<2>(g));
}

TEST_CASE("variation: Stop then Play keeps the varied material, the reference and the history") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    renderTo(e, kBar);
    vary(e, 0, spec(VaryOp::Vary, VaryPitch, VaryExtent::Half));
    mem(e, 0, VaryMemOp::Promote);
    vary(e, 0, spec(VaryOp::Vary, VaryRhythm, VaryExtent::Half));
    vary(e, 1, spec(VaryOp::Vary, VaryPitch | VaryRhythm, VaryExtent::Few, 1000));
    const Pattern s = e.voice(0).mem.current(), ref = e.voice(0).var.reference.p;
    const int undo = e.voice(0).var.undoN;
    e.start();
    CHECK(e.voice(0).mem.current() == s);
    CHECK(e.voice(0).var.reference.p == ref);
    CHECK_EQ(e.voice(0).var.undoN, undo);
    CHECK(e.voice(1).var.touched);
    // an unvaried voice is rebuilt as before
    Engine f; f.prepare(scene(), &err);
    CHECK(e.voice(2).mem.current() == f.voice(2).mem.current());
    mem(e, 0, VaryMemOp::Undo);
    CHECK(e.voice(0).mem.current().pitch == ref.pitch);
}

TEST_CASE("variation: a Turing register varies with pitch and rhythm together; alone, its layer does") {
    Engine a, b; std::string err; REQUIRE(a.prepare(scene(), &err)); REQUIRE(b.prepare(scene(), &err));
    renderTo(a, kBar); renderTo(b, kBar);
    vary(b, 1, spec(VaryOp::Vary, VaryPitch, VaryExtent::Half, 800));         // pitch alone: the register is untouched
    step(a);
    CHECK_EQ(b.voice(1).reg, a.voice(1).reg);
    std::vector<OutEvent> ea = renderTo(a, 3 * kBar), eb = renderTo(b, 3 * kBar);
    ea = channel(ea, 1); eb = channel(eb, 1);
    REQUIRE(ea.size() == eb.size());                               // the same rhythm …
    bool pitchMoved = false;
    for (std::size_t i = 0; i < ea.size(); ++i) {
        CHECK_EQ(ea[i].time, eb[i].time);
        pitchMoved |= ea[i].d1 != eb[i].d1;
    }
    CHECK(pitchMoved);                                             // … other pitches
    vary(b, 1, spec(VaryOp::Vary, VaryRhythm, VaryExtent::Half, 800, VarySource::Current)); step(a);
    CHECK_EQ(b.voice(1).reg, a.voice(1).reg);
    vary(b, 1, spec(VaryOp::Vary, VaryPitch | VaryRhythm, VaryExtent::Few, 1000, VarySource::Current)); step(a);
    CHECK(b.voice(1).reg != a.voice(1).reg);                       // together: the register itself
    mem(b, 1, VaryMemOp::Original); step(a);
    CHECK_EQ(b.voice(1).reg, a.voice(1).reg);                      // a locked register, back in time
    CHECK(b.voice(1).var.ov == TuringOverlay{});
}

TEST_CASE("variation: a Euclidean voice keeps its rhythm; a one-note line becomes a melody over its pulses") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern p0 = e.voice(2).mem.current();
    vary(e, 2, spec(VaryOp::Vary, VaryAll, VaryExtent::All, 700));
    const Pattern& q = e.voice(2).mem.current();
    CHECK(q.rhythm == p0.rhythm);
    CHECK_EQ(q.pitch.length, 5);
    bool moved = false;
    for (int i = 0; i < q.pitch.length; ++i) moved |= !(q.pitch.at(i) == p0.pitch.at(0));
    CHECK(moved);
    CHECK_EQ(varyLanes(e.voice(2)) & VaryRhythm, 0);
}

TEST_CASE("variation: other engines ignore it") {
    const char* text = R"({ "seed": 2, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
        { "id": "p", "engine": "pendulum", "channel": 1, "step": "1/8" } ] })";
    Json j; SceneConfig sc; std::string e2;
    REQUIRE(Json::parse(text, j, &e2) && parseScene(j, sc, &e2));
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryAll), VaryWhen::Step));
    CHECK(!e.voice(0).var.pending);
    CHECK(!voiceVaries(e.voice(0)));
}
