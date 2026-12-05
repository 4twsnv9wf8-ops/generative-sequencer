// Variation (docs/VARIATION.md): extent, protection, timing, history, slots, reference, freeze, Turing register.
#include <string>
#include "genseq/engine.hpp"
#include "genseq/json.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
const char* kScene = R"({ "seed": 11, "tempo": 120, "tonic": "C", "scale": "major", "voices": [
    { "id": "s", "engine": "steps", "channel": 1, "step": "1/16", "steps": { "pitchLength": 8, "rhythmLength": 16, "density": 0.6 } },
    { "id": "t", "engine": "turing", "channel": 2, "step": "1/16", "turing": { "length": 16, "knob": 0 } } ] })";

SceneConfig scene() {
    Json j; SceneConfig sc; std::string e;
    if (!Json::parse(kScene, j, &e) || !parseScene(j, sc, &e)) std::printf("  parse: %s\n", e.c_str());
    return sc;
}
OutBuffer& buf() { static OutBuffer b; return b; }
void renderTo(Engine& e, MusicalTime end) {
    for (MusicalTime t = e.now(); t < end;) { t = std::min(end, t + noteValue(1, 96)); buf().clear(); e.render(t, buf()); }
}
void cmd(Engine& e, const Command& c) { buf().clear(); e.apply(c, buf()); }
VarySpec spec(VaryOp op, uint8_t targets, VaryExtent x, int intensity = 500, int amount = 0) {
    VarySpec s; s.op = op; s.targets = targets; s.extent = x; s.intensity = intensity; s.amount = amount; return s;
}
int pitchDiff(const Pattern& a, const Pattern& b) {
    int n = 0;
    for (int i = 0; i < a.pitch.length; ++i) n += !(a.pitch.at(i) == b.pitch.at(i));
    return n;
}
constexpr MusicalTime kBar = kQuarter * 4;
} // namespace

TEST_CASE("variation: lands at the next bar, changes the pattern, and undo / redo step through it") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    renderTo(e, kBar + kQuarter);                                  // into the second bar
    const Pattern before = e.voice(0).mem.current();
    cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryPitch, VaryExtent::Half), VaryWhen::Bar));
    CHECK(e.voice(0).var.pending);
    renderTo(e, 2 * kBar - noteValue(1, 32));
    CHECK(e.voice(0).mem.current() == before);                    // not yet
    renderTo(e, 2 * kBar + noteValue(1, 32));
    CHECK(!e.voice(0).var.pending);
    const Pattern after = e.voice(0).mem.current();
    CHECK(!(after == before));
    CHECK_EQ(e.voice(0).var.undoN, 1);
    cmd(e, cmdVaryMemory(0, VaryMemOp::Undo));
    renderTo(e, e.now() + noteValue(1, 8));
    CHECK(e.voice(0).mem.current() == before);
    CHECK_EQ(e.voice(0).var.redoN, 1);
    cmd(e, cmdVaryMemory(0, VaryMemOp::Redo));
    renderTo(e, e.now() + noteValue(1, 8));
    CHECK(e.voice(0).mem.current() == after);
}

TEST_CASE("variation: extent sets how many notes change; protected steps and lanes never change") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern p0 = e.voice(0).mem.current();
    cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryPitch, VaryExtent::One), VaryWhen::Step));
    renderTo(e, noteValue(1, 8));
    CHECK(pitchDiff(p0, e.voice(0).mem.current()) <= 1);
    for (int i = 0; i < 8; i += 2) cmd(e, {CommandType::SetStepLock, 0, static_cast<int>(LayerKind::Pitch), i, 1});
    cmd(e, {CommandType::SetLayerLock, 0, static_cast<int>(LayerKind::Rhythm), 1, 0});
    const Pattern p1 = e.voice(0).mem.current();
    for (int k = 0; k < 6; ++k) {
        cmd(e, cmdVary(0, spec(VaryOp::Regenerate, VaryAll, VaryExtent::All, 1000), VaryWhen::Step));
        renderTo(e, e.now() + noteValue(1, 8));
    }
    const Pattern& p2 = e.voice(0).mem.current();
    for (int i = 0; i < 8; i += 2) CHECK(p2.pitch.at(i) == p1.pitch.at(i));
    CHECK(p2.rhythm == p1.rhythm);
    CHECK(pitchDiff(p1, p2) > 0);
}

TEST_CASE("variation: reverse twice and rotate by the length give the pattern back") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern p0 = e.voice(0).mem.current();
    for (int k = 0; k < 2; ++k) { cmd(e, cmdVary(0, spec(VaryOp::Reverse, VaryAll, VaryExtent::All), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8)); }
    CHECK(e.voice(0).mem.current() == p0);
    cmd(e, cmdVary(0, spec(VaryOp::Rotate, VaryPitch, VaryExtent::All, 500, 3), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8));
    CHECK(!(e.voice(0).mem.current() == p0));
    cmd(e, cmdVary(0, spec(VaryOp::Rotate, VaryPitch, VaryExtent::All, 500, 5), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8));
    CHECK(e.voice(0).mem.current() == p0);                          // 3 + 5 = the pitch layer's length, 8
}

TEST_CASE("variation: slots, the reference, and back to the original") {
    Engine e; std::string err; REQUIRE(e.prepare(scene(), &err));
    const Pattern orig = e.voice(0).mem.current();
    cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryPitch | VaryRhythm, VaryExtent::Half), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8));
    const Pattern a = e.voice(0).mem.current();
    cmd(e, cmdVaryMemory(0, VaryMemOp::Store, 0));
    CHECK_EQ(e.voice(0).var.slotMask, 1);
    cmd(e, cmdVary(0, spec(VaryOp::Regenerate, VaryAll, VaryExtent::All, 1000), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8));
    CHECK(!(e.voice(0).mem.current() == a));
    cmd(e, cmdVaryMemory(0, VaryMemOp::Recall, 0, VaryWhen::Beat)); renderTo(e, e.now() + kQuarter + noteValue(1, 16));
    CHECK(e.voice(0).mem.current() == a);
    // with a reference, each variation starts from it: they never pile up
    cmd(e, cmdVaryMemory(0, VaryMemOp::Reference, 1));
    for (int k = 0; k < 8; ++k) {
        cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryPitch, VaryExtent::One), VaryWhen::Step)); renderTo(e, e.now() + noteValue(1, 8));
        CHECK(pitchDiff(a, e.voice(0).mem.current()) <= 1);
    }
    cmd(e, cmdVaryMemory(0, VaryMemOp::Reference, 0));
    cmd(e, cmdVaryMemory(0, VaryMemOp::Original)); renderTo(e, e.now() + noteValue(1, 8));
    CHECK(e.voice(0).mem.current() == orig);
}

TEST_CASE("variation: the same requests give the same music; varying does not disturb evolution's own draws") {
    auto run = [](bool vary) {
        SceneConfig sc = scene();
        sc.voices[0].mutation.every = MutationBoundary::Step; sc.voices[0].mutation.prob = probFromPermille(300); sc.voices[0].mutation.maxPerCycle = 4;
        Engine e; std::string err; e.prepare(sc, &err);
        renderTo(e, kBar);
        if (vary) cmd(e, cmdVary(0, spec(VaryOp::Vary, VaryVelocity, VaryExtent::Few), VaryWhen::Step));
        renderTo(e, 4 * kBar);
        return e.voice(0).mem.current();
    };
    CHECK(run(true) == run(true));
    const Pattern a = run(false), b = run(true);
    CHECK(a.pitch == b.pitch);                                    // evolution went the same way …
    CHECK(a.rhythm == b.rhythm);
    CHECK(!(a.velocity == b.velocity));                           // … and the variation is there
}

TEST_CASE("variation: freezing stops mutation and the Turing register's drift") {
    SceneConfig sc = scene();
    sc.voices[0].mutation.every = MutationBoundary::Step; sc.voices[0].mutation.prob = kProbOne; sc.voices[0].mutation.maxPerCycle = 1000;
    Engine e; std::string err; REQUIRE(e.prepare(sc, &err));
    cmd(e, cmdVaryMemory(0, VaryMemOp::Freeze, 1));
    cmd(e, cmdVaryMemory(1, VaryMemOp::Freeze, 1));
    const Pattern p0 = e.voice(0).mem.current();
    renderTo(e, kBar / 2);
    const uint64_t r0 = e.voice(1).reg;
    renderTo(e, kBar / 2 + kBar);                                  // 16 sixteenths: one turn of a 16-bit register
    CHECK(e.voice(0).mem.current() == p0);
    CHECK_EQ(e.voice(1).reg, r0);
    cmd(e, cmdVaryMemory(0, VaryMemOp::Freeze, 0));
    renderTo(e, e.now() + kBar);
    CHECK(!(e.voice(0).mem.current() == p0));
}

TEST_CASE("variation: a Turing Machine varies its register; undo puts it back in time") {
    Engine a, b; std::string err; REQUIRE(a.prepare(scene(), &err)); REQUIRE(b.prepare(scene(), &err));
    for (Engine* e : {&a, &b}) { cmd(*e, cmdVaryMemory(1, VaryMemOp::Freeze, 1)); renderTo(*e, kQuarter); }
    cmd(b, cmdVary(1, spec(VaryOp::Vary, VaryPitch | VaryRhythm, VaryExtent::Few, 1000), VaryWhen::Step));
    renderTo(b, kQuarter + kQuarter * 3 / 2);
    renderTo(a, kQuarter + kQuarter * 3 / 2);
    CHECK(b.voice(1).var.applied == 1u);
    CHECK(a.voice(1).reg != b.voice(1).reg);
    cmd(b, cmdVaryMemory(1, VaryMemOp::Undo));
    renderTo(b, 3 * kQuarter);
    renderTo(a, 3 * kQuarter);
    CHECK_EQ(a.voice(1).reg, b.voice(1).reg);                     // as if it had never been varied
    CHECK(a.voice(1).mem.current().pitch == b.voice(1).mem.current().pitch);
}
