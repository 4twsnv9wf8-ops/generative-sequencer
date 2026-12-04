#include "genseq/scene.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace genseq {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss; ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool parseDuration(std::string_view s, MusicalTime& out) {
    auto slash = s.find('/');
    if (slash == std::string_view::npos) return false;
    auto num = std::string(s.substr(0, slash));
    std::string_view rest = s.substr(slash + 1);
    char mod = 0;
    if (!rest.empty() && (rest.back() == '.' || rest.back() == 't')) { mod = rest.back(); rest.remove_suffix(1); }
    char* e1; char* e2;
    std::string den(rest);
    long a = std::strtol(num.c_str(), &e1, 10), b = std::strtol(den.c_str(), &e2, 10);
    if (*e1 || *e2 || a <= 0 || b <= 0) return false;
    MusicalTime t = noteValue(a, b);
    if (mod == '.') t = t * 3 / 2;
    if (mod == 't') t = t * 2 / 3;
    out = t;
    return t > 0;
}

namespace {

int permille(double x) { return static_cast<int>(std::lround(x * 1000.0)); }

bool readNote(const Json& j, int& midi) {
    if (j.isInt()) { midi = static_cast<int>(j.asInt()); return midi >= 0 && midi <= 127; }
    if (j.isString()) return parseNoteName(j.asString(), midi);
    return false;
}
bool readU64(const Json& j, uint64_t& out) {
    if (j.isInt()) { out = static_cast<uint64_t>(j.asInt()); return true; }
    if (j.isString()) {
        const std::string& s = j.asString();
        char* e;
        out = std::strtoull(s.c_str(), &e, (s.rfind("0x", 0) == 0) ? 16 : 10);
        return *e == 0;
    }
    return false;
}
std::string hex64(uint64_t v) { char b[24]; std::snprintf(b, sizeof b, "0x%016llx", static_cast<unsigned long long>(v)); return b; }

struct Ctx {
    std::string* err;
    std::string where;
    bool fail(const std::string& m) { if (err) *err = where + ": " + m; return false; }
};

int geti(const Json& o, const char* k, int def) { auto* x = o.get(k); return x && x->isNumber() ? static_cast<int>(x->asInt()) : def; }
double getd(const Json& o, const char* k, double def) { auto* x = o.get(k); return x && x->isNumber() ? x->asDouble() : def; }
bool getb(const Json& o, const char* k, bool def) { auto* x = o.get(k); return x && x->isBool() ? x->asBool() : def; }
std::string gets(const Json& o, const char* k, const std::string& def) { auto* x = o.get(k); return x && x->isString() ? x->asString() : def; }

bool parsePitchItem(const Json& x, PitchStep& out, Ctx& c) {
    out.notes.clear();
    auto one = [&](const Json& y) {
        PitchRef r;
        if (y.isInt()) { r.degree = static_cast<int16_t>(y.asInt()); }
        else if (y.isString()) { int m; if (!parseNoteName(y.asString(), m)) return c.fail("bad note name '" + y.asString() + "'"); r.kind = PitchRef::Kind::Absolute; r.degree = static_cast<int16_t>(m); }
        else return c.fail("pitch entries must be degrees, note names, null or arrays");
        out.notes.push_back(r);
        return true;
    };
    if (x.isNull()) return true;
    if (x.isArray()) { for (const auto& y : x.items()) if (!one(y)) return false; return true; }
    return one(x);
}

bool parseVoice(const Json& j, const SceneConfig& sc, VoiceConfig& v, std::string* err) {
    Ctx c{err, "voice"};
    if (!j.isObject()) return c.fail("must be an object");
    v.id = gets(j, "id", "");
    if (v.id.empty()) return c.fail("missing id");
    c.where = "voice '" + v.id + "'";
    v.name = gets(j, "name", v.id);
    if (!parseEngineType(gets(j, "engine", "steps"), v.engine)) return c.fail("unknown engine '" + gets(j, "engine", "") + "'");
    v.port = static_cast<uint8_t>(geti(j, "port", 0));
    int ch = geti(j, "channel", 1);
    if (ch < 1 || ch > 16) return c.fail("channel must be 1..16");
    v.channel = static_cast<uint8_t>(ch - 1);
    if (auto* s = j.get("step")) { if (!s->isString() || !parseDuration(s->asString(), v.stepLen)) return c.fail("bad step duration"); }
    if (auto* r = j.get("rate")) {
        if (!r->isArray() || r->size() != 2) return c.fail("rate must be [numerator, denominator]");
        v.rateNum = (*r)[0].asInt(); v.rateDen = (*r)[1].asInt();
        if (v.rateNum <= 0 || v.rateDen <= 0) return c.fail("rate must be positive");
    }
    if (auto* r = j.get("register")) { if (!readNote(*r, v.registerBase)) return c.fail("bad register"); }
    v.constraints.low = v.registerBase - 5; v.constraints.high = v.registerBase + 19;
    if (auto* r = j.get("range")) {
        if (!r->isArray() || r->size() != 2 || !readNote((*r)[0], v.constraints.low) || !readNote((*r)[1], v.constraints.high) || v.constraints.low > v.constraints.high)
            return c.fail("range must be [low, high] notes");
    }
    if (auto* t = j.get("tonic")) { if (!t->isString() || !parsePitchClass(t->asString(), v.tonicOverride)) return c.fail("bad tonic"); }
    v.scaleOverride = gets(j, "scale", "");
    if (!v.scaleOverride.empty() && !ScaleLibrary::builtin().find(v.scaleOverride)) return c.fail("unknown scale '" + v.scaleOverride + "'");
    // weights by function, located in this voice's scale
    HarmonicContext ctx = makeContext(v.tonicOverride >= 0 ? v.tonicOverride : sc.tonic, v.scaleOverride.empty() ? sc.scale : v.scaleOverride);
    WeightPreset wp = WeightPreset::RootAndFifth;
    if (auto* w = j.get("weights")) {
        if (w->isString()) { if (!parseWeightPreset(w->asString(), wp)) return c.fail("unknown weight preset '" + w->asString() + "'"); v.weights = presetWeights(wp, ctx.scale); }
        else if (w->isArray()) { v.weights = {}; for (std::size_t i = 0; i < w->size() && i < 12; ++i) v.weights[i] = static_cast<uint32_t>(std::max<int64_t>(0, (*w)[i].asInt())); }
        else return c.fail("weights must be a preset name or an array");
    } else v.weights = presetWeights(wp, ctx.scale);
    if (auto* m = j.get("melodic")) {
        auto& k = v.constraints;
        k.maxInterval = geti(*m, "maxInterval", k.maxInterval);
        k.repeatPermille = permille(getd(*m, "repeat", 1.0));
        k.stepPermille = permille(getd(*m, "step", 1.0));
        k.leapPermille = permille(getd(*m, "leap", 1.0));
        k.octavePermille = permille(getd(*m, "octave", 1.0));
        k.upPermille = permille(getd(*m, "up", 1.0));
        k.downPermille = permille(getd(*m, "down", 1.0));
        k.tensionPermille = clampv(permille(getd(*m, "tension", 0.0)), 0, 1000);
        k.resolutionPermille = clampv(permille(getd(*m, "resolution", 0.0)), 0, 1000);
    }
    if (auto* r = j.get("remap")) { if (!r->isString() || !parseRemapPolicy(r->asString(), v.remap)) return c.fail("unknown remap policy"); }
    if (auto* vel = j.get("velocity")) {
        if (!vel->isArray() || vel->size() != 2) return c.fail("velocity must be [low, high]");
        v.velLow = clampv(static_cast<int>((*vel)[0].asInt()), 1, 127); v.velHigh = clampv(static_cast<int>((*vel)[1].asInt()), v.velLow, 127);
    }
    v.gatePermille = clampv(permille(getd(j, "gate", 0.5)), 10, 2000);
    v.gateVariation = clampv(permille(getd(j, "gateVariation", 0.0)), 0, 1000);
    v.swingPermille = clampv(permille(getd(j, "swing", 0.5)), 500, 750);
    v.microOffset = static_cast<MusicalTime>(std::max(0, geti(j, "microOffsetTicks", 0))) * kTick;
    v.muted = getb(j, "muted", false);
    v.mono = getb(j, "mono", true);

    if (auto* m = j.get("mutation")) {
        auto& mc = v.mutation;
        std::string every = gets(*m, "every", "never");
        if (every == "never") mc.every = MutationBoundary::Never;
        else if (every == "step") mc.every = MutationBoundary::Step;
        else if (every == "cycle") mc.every = MutationBoundary::Cycle;
        else if (every == "bars") mc.every = MutationBoundary::Bars;
        else if (every == "external") mc.every = MutationBoundary::External;
        else return c.fail("mutation.every must be never|step|cycle|bars|external");
        mc.bars = std::max(1, geti(*m, "bars", 8));
        mc.prob = probFromPermille(permille(getd(*m, "probability", 0.0)));
        mc.maxPerCycle = std::max(0, geti(*m, "maxPerCycle", 1));
        mc.count = std::max(1, geti(*m, "count", 1));
        mc.magnitude = std::max(1, geti(*m, "magnitude", 2));
        if (auto* w = m->get("weights")) {
            mc.wPitch = static_cast<uint16_t>(geti(*w, "pitch", mc.wPitch));
            mc.wOctave = static_cast<uint16_t>(geti(*w, "octave", mc.wOctave));
            mc.wRhythm = static_cast<uint16_t>(geti(*w, "rhythm", mc.wRhythm));
            mc.wVelocity = static_cast<uint16_t>(geti(*w, "velocity", mc.wVelocity));
        }
    }
    if (auto* p = j.get("pattern")) {
        auto& e = v.explicitLayers;
        if (auto* x = p->get("pitch")) {
            if (!x->isArray()) return c.fail("pattern.pitch must be an array");
            e.hasPitch = true;
            for (const auto& it : x->items()) { PitchStep s; if (!parsePitchItem(it, s, c)) return false; e.pitch.push_back(s); }
        }
        if (auto* x = p->get("rhythm")) {
            if (!x->isString()) return c.fail("pattern.rhythm must be a string of x . -");
            e.hasRhythm = true;
            for (char ch : x->asString()) {
                if (ch == ' ' || ch == '|') continue;
                RhythmStep r;
                if (ch == 'x' || ch == 'X') r.type = RhythmStep::Type::Trigger;
                else if (ch == '.') r.type = RhythmStep::Type::Rest;
                else if (ch == '-') r.type = RhythmStep::Type::Tie;
                else return c.fail(std::string("bad rhythm character '") + ch + "'");
                e.rhythm.push_back(r);
            }
        }
        if (auto* x = p->get("velocity")) { e.hasVelocity = true; for (const auto& it : x->items()) e.velocity.push_back(static_cast<uint8_t>(clampv(static_cast<int>(it.asInt()), 1, 127))); }
        if (auto* x = p->get("gate")) { e.hasGate = true; for (const auto& it : x->items()) e.gate.push_back(static_cast<uint16_t>(clampv(permille(it.asDouble()), 10, 2000))); }
    }
    if (auto* s = j.get("steps")) {
        auto& sc2 = v.steps;
        sc2.pitchLen = clampv(geti(*s, "pitchLength", sc2.pitchLen), 1, kMaxSteps);
        sc2.rhythmLen = clampv(geti(*s, "rhythmLength", sc2.rhythmLen), 1, kMaxSteps);
        sc2.velLen = clampv(geti(*s, "velocityLength", sc2.velLen), 1, kMaxSteps);
        sc2.articLen = clampv(geti(*s, "gateLength", sc2.articLen), 1, kMaxSteps);
        sc2.densityPermille = clampv(permille(getd(*s, "density", 0.6)), 0, 1000);
        sc2.anchorFirst = getb(*s, "anchorFirst", true);
    }
    if (auto* t = j.get("turing")) {
        auto& tc = v.turing;
        tc.length = geti(*t, "length", 16);
        if (tc.length < 2 || tc.length > 64) return c.fail("turing.length must be 2..64");
        tc.knob = clampv(permille(getd(*t, "knob", 1.0)), -1000, 1000);
        tc.extended = getb(*t, "extended", false);
        tc.pitchBits = clampv(geti(*t, "pitchBits", 8), 1, 16);
        tc.weighted = gets(*t, "mapping", "weighted") != "linear";
        tc.density = clampv(geti(*t, "density", 8), 0, 8);
        if (auto* x = t->get("initial")) { if (!readU64(*x, tc.initial)) return c.fail("bad turing.initial"); }
        if (auto* x = t->get("lockedBits")) for (const auto& b : x->items()) {
            int k = static_cast<int>(b.asInt());
            if (k < 0 || k >= tc.length) return c.fail("turing.lockedBits entries must be 0..length-1");
            tc.bitLocks |= 1ull << k;
        }
    }
    if (auto* e = j.get("euclid")) {
        auto& ec = v.euclid;
        ec.steps = clampv(geti(*e, "steps", 16), 1, kMaxSteps);
        ec.pulses = clampv(geti(*e, "pulses", 5), 0, ec.steps);
        ec.rotation = geti(*e, "rotation", 0);
        ec.accentPulses = std::max(0, geti(*e, "accents", 0));
        ec.accentRotation = geti(*e, "accentRotation", 0);
        ec.accentBoost = geti(*e, "accentBoost", 20);
        ec.controlOnly = getb(*e, "controlOnly", false);
        ec.pitchLen = clampv(geti(*e, "pitchLength", 1), 1, kMaxSteps);
        ec.degree = geti(*e, "degree", 0);
    }
    if (auto* d = j.get("drone")) {
        auto& dc = v.drone;
        std::string m = gets(*d, "mode", "tonic-fifth");
        if (m == "tonic") dc.mode = DroneConfig::Mode::Tonic;
        else if (m == "tonic-fifth") dc.mode = DroneConfig::Mode::TonicFifth;
        else if (m == "triad") dc.mode = DroneConfig::Mode::Triad;
        else if (m == "pedal") dc.mode = DroneConfig::Mode::Pedal;
        else return c.fail("drone.mode must be tonic|tonic-fifth|triad|pedal");
        if (auto* p = d->get("pedal")) for (const auto& x : p->items()) dc.pedal.push_back(static_cast<int16_t>(x.asInt()));
        dc.retriggerBars = std::max(0, geti(*d, "retriggerBars", 0));
        dc.followHarmony = getb(*d, "followHarmony", true);
    }
    if (auto* m = j.get("melody")) {
        auto& mc = v.melody;
        auto modeOf = [](const std::string& n, TintMelodyConfig::Mode& out) {
            using M = TintMelodyConfig::Mode;
            static const std::pair<const char*, M> names[] = {
                {"expand", M::Expand}, {"toward", M::Toward}, {"ascend", M::Ascend}, {"descend", M::Descend},
                {"sequence", M::Sequence}, {"ascend-away", M::AscendAway}, {"descend-away", M::DescendAway},
                {"descend-toward", M::DescendToward}, {"ascend-toward", M::AscendToward}};
            for (const auto& [k, val] : names) if (n == k) { out = val; return true; }
            return false;
        };
        static const char* kModeErr = "melody.mode must be ascend-away|descend-away|descend-toward|ascend-toward|"
                                      "expand|toward|ascend|descend|sequence, or an array of these (one per phrase)";
        if (auto* md = m->get("mode")) {
            if (md->isArray()) {
                for (const auto& x : md->items()) {
                    TintMelodyConfig::Mode mm;
                    if (!x.isString() || !modeOf(x.asString(), mm)) return c.fail(kModeErr);
                    if (mc.modeCycle.full()) return c.fail("melody.mode: at most 8 modes in a cycle");
                    mc.modeCycle.push_back(mm);
                }
                if (mc.modeCycle.empty()) return c.fail(kModeErr);
                mc.mode = mc.modeCycle[0];
            } else if (!md->isString() || !modeOf(md->asString(), mc.mode)) return c.fail(kModeErr);
        }
        mc.center = geti(*m, "center", 0);
        mc.direction = geti(*m, "direction", 1) >= 0 ? 1 : -1;
        mc.alternate = getb(*m, "alternate", true);
        mc.returnToCenter = getb(*m, "returnToCenter", true);
        if (auto* p = m->get("phrases")) {
            auto add = [&](int n) { if (!mc.phraseLengths.full()) mc.phraseLengths.push_back(static_cast<uint8_t>(clampv(n, 0, 64))); };
            if (p->isArray()) {
                for (const auto& x : p->items()) add(static_cast<int>(x.asInt()));
            } else if (p->isObject()) {
                // Numerical phrase-length structures: arch (1…n…1), ascending (1…n),
                // descending (n…1), fibonacci (1 1 2 3 5 8 …, `count` terms).
                std::string shape = gets(*p, "shape", "");
                int n = geti(*p, "max", geti(*p, "count", 7));
                if (n < 1 || n > 32) return c.fail("melody.phrases: max/count must be 1 … 32");
                if (shape == "arch") { for (int i = 1; i <= n; ++i) add(i); for (int i = n - 1; i >= 1; --i) add(i); }
                else if (shape == "ascending") for (int i = 1; i <= n; ++i) add(i);
                else if (shape == "descending") for (int i = n; i >= 1; --i) add(i);
                else if (shape == "fibonacci") { int a = 1, b = 1; for (int i = 0; i < n; ++i) { add(a); int t = a + b; a = b; b = t; } }
                else return c.fail("melody.phrases.shape must be arch|ascending|descending|fibonacci");
            } else return c.fail("melody.phrases must be an array of lengths or a { \"shape\": … } object");
        }
        if (auto* pa = m->get("phrasing")) {
            auto& ph = mc.phrasing;
            ph.enabled = true;
            auto steps = [&](const char* key, int def, int& out) {
                auto* x = pa->get(key);
                if (!x) { out = def; return true; }
                if (x->isNumber()) { out = static_cast<int>(x->asInt()); return out >= 0 && out <= 64; }
                MusicalTime d;
                if (!x->isString() || !parseDuration(x->asString(), d) || d % v.stepLen != 0) return false;
                out = static_cast<int>(d / v.stepLen);
                return out >= 0 && out <= 64;
            };
            if (!steps("final", 1, ph.finalSteps) || ph.finalSteps < 1) return c.fail("melody.phrasing.final must be 1 … 64 steps, or a note value that is a whole number of steps");
            if (!steps("rest", 0, ph.restSteps)) return c.fail("melody.phrasing.rest must be 0 … 64 steps, or a note value that is a whole number of steps");
            using B = TintMelodyConfig::Boundary;
            static const std::pair<const char*, B> bn[] = {{"retrigger", B::Retrigger}, {"rest", B::Rest}, {"tie", B::Tie},
                                                           {"merge", B::Merge}, {"omit", B::Omit}, {"extend", B::Extend}};
            std::string b = gets(*pa, "boundary", "retrigger");
            bool ok = false;
            for (const auto& [k, val] : bn) if (b == k) { ph.boundary = val; ok = true; }
            if (!ok) return c.fail("melody.phrasing.boundary must be retrigger|rest|tie|merge|omit|extend");
            if (v.explicitLayers.hasRhythm) return c.fail("melody.phrasing generates the rhythm; remove pattern.rhythm");
        }
        if (auto* s = m->get("sequence")) for (const auto& x : s->items()) mc.sequence.push_back(static_cast<int16_t>(x.asInt()));
    }
    if (auto* ex = j.get("exceptions")) {
        if (!ex->isArray()) return c.fail("exceptions must be an array");
        for (const auto& x : ex->items()) {
            NoteException e;
            e.note = geti(x, "note", 0);
            e.bar = geti(x, "bar", 0);
            if ((e.note > 0) == (e.bar > 0)) return c.fail("each exception needs either \"note\" (1-based) or \"bar\" (with optional \"beat\")");
            double beat = getd(x, "beat", 1.0);
            if (beat < 1.0) return c.fail("exception beat must be ≥ 1");
            e.beatOffset = static_cast<MusicalTime>(std::llround((beat - 1.0) * static_cast<double>(kQuarter)));
            if (auto* pt = x.get("pitch")) { int mm; if (!readNote(*pt, mm) || mm < 0 || mm > 127) return c.fail("bad exception pitch"); e.pitch = static_cast<int16_t>(mm); }
            e.rest = getb(x, "rest", false);
            if (x.get("velocity")) e.velocity = static_cast<int16_t>(clampv(geti(x, "velocity", 64), 1, 127));
            if (!e.rest && e.pitch < 0 && e.velocity < 0) return c.fail("an exception must set pitch, velocity or rest");
            if (v.exceptions.full()) return c.fail("at most 32 exceptions per voice");
            v.exceptions.push_back(e);
        }
    }
    if (auto* t = j.get("tintinnabuli")) {
        auto& tc = v.tint;
        tc.sourceId = gets(*t, "source", "");
        if (tc.sourceId.empty()) return c.fail("tintinnabuli.source is required");
        tc.extended = getb(*t, "extended", false);
        if (auto* p = t->get("positions")) for (const auto& x : p->items()) {
            int k = static_cast<int>(x.asInt());
            const int lim = tc.extended ? 8 : 3;
            if (k == 0 || k < -lim || k > lim)
                return c.fail(tc.extended ? "tintinnabuli positions must be ±1 … ±8"
                                          : "tintinnabuli positions must be ±1, ±2 or ±3 (wider ranks need \"extended\": true)");
            tc.positions.push_back(static_cast<int8_t>(k));
        }
        std::string un = gets(*t, "unison", "exclude");
        if (un != "exclude" && un != "allow") return c.fail("tintinnabuli.unison must be exclude|allow");
        tc.allowUnison = un == "allow";
        if (tc.allowUnison && !tc.extended) return c.fail("unison \"allow\" counts the M-pitch as a position; it requires \"extended\": true");
        tc.octaveShift = geti(*t, "octave", 0);
        if (tc.octaveShift < -4 || tc.octaveShift > 4) return c.fail("tintinnabuli.octave must be −4 … 4");
        std::string oc = gets(*t, "octaves", "exclude");
        if (oc == "exclude") tc.octaves = OctavePolicy::Exclude;
        else if (oc == "rest") tc.octaves = OctavePolicy::Rest;
        else if (oc == "allow") tc.octaves = OctavePolicy::Allow;
        else return c.fail("tintinnabuli.octaves must be exclude|rest|allow");
        std::string adv = gets(*t, "advance", "notes");
        if (adv == "notes") tc.advance = AltAdvance::Notes;
        else if (adv == "events") tc.advance = AltAdvance::Events;
        else return c.fail("tintinnabuli.advance must be notes|events");
        if (auto* st = t->get("start")) {   // the sign of the first position: superior (+) or inferior (−)
            std::string sv = st->isString() ? st->asString() : "";
            if (sv != "superior" && sv != "inferior") return c.fail("tintinnabuli.start must be superior|inferior");
            if (tc.positions.empty()) tc.positions.push_back(1);
            if ((tc.positions[0] > 0) != (sv == "superior")) for (auto& k : tc.positions) k = static_cast<int8_t>(-k);
        }
        std::string alt = gets(*t, "alternation", "continuous");
        if (alt != "continuous" && alt != "phrase") return c.fail("tintinnabuli.alternation must be continuous|phrase");
        tc.phraseReset = alt == "phrase";
        std::string pr = gets(*t, "process", "positions");
        if (pr == "positions") tc.process = TintProcess::Positions;
        else if (pr == "step") tc.process = TintProcess::Step;
        else return c.fail("tintinnabuli.process must be positions|step");
        std::string reg = gets(*t, "register", "keep");
        if (reg == "keep") tc.registerPolicy = RegisterPolicy::KeepPosition;
        else if (reg == "rest") tc.registerPolicy = RegisterPolicy::Rest;
        else if (reg == "reflect") tc.registerPolicy = RegisterPolicy::ReflectPosition;
        else if (reg == "fold") {
            if (!tc.extended) return c.fail("register 'fold' changes the positional rule; it requires \"extended\": true");
            tc.registerPolicy = RegisterPolicy::OctaveFold;
        } else return c.fail("tintinnabuli.register must be keep|rest|reflect|fold");
        if (auto* tr = t->get("triad")) {
            if (tr->isString()) {
                const std::string& q = tr->asString();
                if (q == "major") tc.triad = PitchClassSet::of({0, 4, 7});
                else if (q == "minor") tc.triad = PitchClassSet::of({0, 3, 7});
                else if (!tc.extended) return c.fail("traditional tintinnabuli uses a major or minor triad; other qualities need \"extended\": true");
                else if (q == "diminished") tc.triad = PitchClassSet::of({0, 3, 6});
                else if (q == "augmented") tc.triad = PitchClassSet::of({0, 4, 8});
                else if (q == "sus2") tc.triad = PitchClassSet::of({0, 2, 7});
                else if (q == "sus4") tc.triad = PitchClassSet::of({0, 5, 7});
                else return c.fail("unknown triad '" + q + "'");
            } else if (tr->isArray()) {
                if (!tc.extended) return c.fail("custom pitch collections need \"extended\": true");
                PitchClassSet s;
                for (const auto& x : tr->items()) s.mask |= static_cast<uint16_t>(1u << floorMod(static_cast<int>(x.asInt()), 12));
                tc.triad = s;
            }
        }
        if (auto* tt = t->get("triadTonic")) { if (!tt->isString() || !parsePitchClass(tt->asString(), tc.triadTonic)) return c.fail("bad triadTonic"); }
        tc.followEvery = std::max(1, geti(*t, "followEvery", 1));
        std::string du = gets(*t, "duration", "source");
        if (du == "source") tc.duration = TintDuration::Source;
        else if (du == "gate") tc.duration = TintDuration::OwnGate;
        else if (du == "until-next") tc.duration = TintDuration::UntilNext;
        else return c.fail("tintinnabuli.duration must be source|gate|until-next");
        tc.velocityPermille = clampv(permille(getd(*t, "velocity", 0.8)), 0, 2000);
        std::string tm = gets(*t, "timing", "performed");
        if (tm != "performed" && tm != "logical") return c.fail("tintinnabuli.timing must be performed|logical");
        tc.followPerformed = tm == "performed";
    } else if (v.engine == EngineType::Tintinnabuli) {
        return c.fail("engine 'tintinnabuli' requires a \"tintinnabuli\" block");
    }
    return true;
}

// Schema migrations: migrate(j, fromVersion) must bring j to kSchemaVersion.
bool migrate(Json& /*j*/, int from, std::string* err) {
    if (from > kSchemaVersion) { if (err) *err = "scene was written by a newer version (schema " + std::to_string(from) + ")"; return false; }
    // v1 is the first version: nothing to migrate yet.
    return true;
}

} // namespace

bool parseScene(const Json& jin, SceneConfig& sc, std::string* err) {
    if (!jin.isObject()) { if (err) *err = "scene must be a JSON object"; return false; }
    Json j = jin;
    int ver = static_cast<int>(j.get("schemaVersion") ? j.get("schemaVersion")->asInt() : 1);
    if (!migrate(j, ver, err)) return false;
    sc = SceneConfig{};
    sc.schemaVersion = kSchemaVersion;
    sc.name = gets(j, "name", "untitled");
    if (auto* s = j.get("seed")) { if (!readU64(*s, sc.seed)) { if (err) *err = "bad seed"; return false; } }
    sc.bpm = getd(j, "tempo", 100.0);
    if (sc.bpm < 10 || sc.bpm > 400) { if (err) *err = "tempo must be 10..400"; return false; }
    sc.beatsPerBar = clampv(geti(j, "beatsPerBar", 4), 1, 32);
    if (auto* t = j.get("tonic")) { if (!t->isString() || !parsePitchClass(t->asString(), sc.tonic)) { if (err) *err = "bad tonic"; return false; } }
    sc.scale = gets(j, "scale", "major");
    if (!ScaleLibrary::builtin().find(sc.scale)) { if (err) *err = "unknown scale '" + sc.scale + "'"; return false; }
    if (auto* ports = j.get("ports")) {
        for (std::size_t i = 0; i < ports->size() && i < kMaxPortsMidi; ++i)
            if (!parseOverlapPolicy(gets((*ports)[i], "overlap", "retrigger"), sc.overlap[i])) { if (err) *err = "overlap must be retrigger|merge|steal"; return false; }
    }
    auto* vs = j.get("voices");
    if (!vs || !vs->isArray() || vs->size() == 0) { if (err) *err = "scene needs a non-empty \"voices\" array"; return false; }
    for (const auto& x : vs->items()) {
        VoiceConfig v;
        if (!parseVoice(x, sc, v, err)) return false;
        sc.voices.push_back(std::move(v));
    }
    if (auto* cs = j.get("connections")) for (const auto& x : cs->items()) {
        ConnectionConfig cc;
        cc.from = gets(x, "from", ""); cc.to = gets(x, "to", "");
        if (gets(x, "kind", "mutate") != "mutate") { if (err) *err = "connection kind must be 'mutate' (tintinnabuli sources are set in the voice)"; return false; }
        sc.connections.push_back(cc);
    }
    return true;
}

bool loadSceneFile(const std::string& path, SceneConfig& out, Json* raw, std::string* err) {
    std::string text;
    if (!readFile(path, text)) { if (err) *err = "cannot read " + path; return false; }
    Json j;
    if (!Json::parse(text, j, err)) return false;
    if (raw) *raw = j;
    return parseScene(j, out, err);
}

// ===========================================================================
// Runtime state
struct EngineAccess {
    static Engine& e(Engine& x) { return x; }
    static std::array<Voice, kMaxVoices>& voices(Engine& x) { return *x.voices_; }
    static const std::array<Voice, kMaxVoices>& voices(const Engine& x) { return *x.voices_; }
    static Json save(const Engine& e);
    static bool load(Engine& e, const Json& j, std::string* err);
};

namespace {

Json ctxJson(const HarmonicContext& h) {
    Json o = Json::object();
    o.set("tonic", Json::integer(h.tonic));
    o.set("scale", Json::string(ScaleLibrary::builtin().at(h.scaleIndex).key));
    o.set("chordRoot", Json::integer(h.chordRootDegree));
    o.set("epoch", Json::integer(h.epoch));
    return o;
}
HarmonicContext ctxFrom(const Json& o) {
    HarmonicContext h = makeContext(geti(o, "tonic", 0), gets(o, "scale", "major"));
    h.chordRootDegree = static_cast<int8_t>(geti(o, "chordRoot", 0));
    h.epoch = geti(o, "epoch", 0);
    return h;
}

template <typename T, typename F>
Json layerJson(const Layer<T>& l, F stepFn) {
    Json o = Json::object();
    o.set("length", Json::integer(l.length));
    o.set("locked", Json::boolean(l.locked));
    Json lk = Json::array(); lk.push(Json::string(hex64(l.locks.bits[0]))); lk.push(Json::string(hex64(l.locks.bits[1])));
    o.set("locks", lk);
    o.set("advance", Json::integer(static_cast<int>(l.advance)));
    Json st = Json::array();
    for (int i = 0; i < l.length; ++i) st.push(stepFn(l.at(i)));
    o.set("steps", st);
    return o;
}
template <typename T, typename F>
void layerFrom(Layer<T>& l, const Json& o, F stepFn) {
    l.length = static_cast<uint16_t>(clampv(geti(o, "length", 1), 1, kMaxSteps));
    l.locked = getb(o, "locked", false);
    if (auto* lk = o.get("locks"); lk && lk->size() == 2) { readU64((*lk)[0], l.locks.bits[0]); readU64((*lk)[1], l.locks.bits[1]); }
    l.advance = static_cast<AdvanceMode>(geti(o, "advance", 0));
    if (auto* st = o.get("steps")) for (std::size_t i = 0; i < st->size() && i < static_cast<std::size_t>(kMaxSteps); ++i) l.at(static_cast<int>(i)) = stepFn((*st)[i]);
}

Json pitchStepJson(const PitchStep& s) {
    Json a = Json::array();
    for (const auto& r : s.notes) {
        Json n = Json::array();
        n.push(Json::integer(static_cast<int>(r.kind))); n.push(Json::integer(r.degree)); n.push(Json::integer(r.octave)); n.push(Json::integer(r.alteration));
        a.push(n);
    }
    return a;
}
PitchStep pitchStepFrom(const Json& a) {
    PitchStep s;
    for (const auto& n : a.items()) {
        if (n.size() < 4) continue;
        PitchRef r;
        r.kind = static_cast<PitchRef::Kind>(n[0].asInt()); r.degree = static_cast<int16_t>(n[1].asInt());
        r.octave = static_cast<int8_t>(n[2].asInt()); r.alteration = static_cast<int8_t>(n[3].asInt());
        s.notes.push_back(r);
    }
    return s;
}
Json rhythmJson(const RhythmStep& r) { Json a = Json::array(); a.push(Json::integer(static_cast<int>(r.type))); a.push(Json::integer(r.duration)); return a; }
RhythmStep rhythmFrom(const Json& a) { RhythmStep r; if (a.size() >= 2) { r.type = static_cast<RhythmStep::Type>(a[0].asInt()); r.duration = static_cast<uint16_t>(a[1].asInt()); } return r; }
Json velJson(const VelocityStep& v) { Json a = Json::array(); a.push(Json::integer(v.value)); a.push(Json::boolean(v.accent)); return a; }
VelocityStep velFrom(const Json& a) { VelocityStep v; if (a.size() >= 2) { v.value = static_cast<uint8_t>(a[0].asInt()); v.accent = a[1].asBool(); } return v; }
Json articJson(const ArticStep& a) { return Json::integer(a.gatePermille); }
ArticStep articFrom(const Json& j) { ArticStep a; a.gatePermille = static_cast<uint16_t>(j.asInt(500)); return a; }
Json probJson(const ProbStep& p) { return Json::integer(p.threshold); }
ProbStep probFrom(const Json& j) { ProbStep p; p.threshold = static_cast<Prob>(j.asInt(kProbOne)); return p; }

Json patternJson(const Pattern& p) {
    Json o = Json::object();
    o.set("authored", ctxJson(p.authored));
    o.set("pitch", layerJson(p.pitch, pitchStepJson));
    o.set("rhythm", layerJson(p.rhythm, rhythmJson));
    o.set("velocity", layerJson(p.velocity, velJson));
    o.set("artic", layerJson(p.artic, articJson));
    o.set("prob", layerJson(p.prob, probJson));
    return o;
}
Pattern patternFrom(const Json& o) {
    Pattern p;
    if (auto* a = o.get("authored")) p.authored = ctxFrom(*a);
    if (auto* x = o.get("pitch")) layerFrom(p.pitch, *x, pitchStepFrom);
    if (auto* x = o.get("rhythm")) layerFrom(p.rhythm, *x, rhythmFrom);
    if (auto* x = o.get("velocity")) layerFrom(p.velocity, *x, velFrom);
    if (auto* x = o.get("artic")) layerFrom(p.artic, *x, articFrom);
    if (auto* x = o.get("prob")) layerFrom(p.prob, *x, probFrom);
    return p;
}
Json stepValueJson(LayerKind k, const StepValue& v) {
    switch (k) {
        case LayerKind::Pitch: return pitchStepJson(v.p);
        case LayerKind::Rhythm: return rhythmJson(v.r);
        case LayerKind::Velocity: return velJson(v.v);
        case LayerKind::Artic: return articJson(v.a);
        case LayerKind::Prob: return probJson(v.pr);
        default: return Json::null();
    }
}
StepValue stepValueFrom(LayerKind k, const Json& j) {
    StepValue v;
    switch (k) {
        case LayerKind::Pitch: v.p = pitchStepFrom(j); break;
        case LayerKind::Rhythm: v.r = rhythmFrom(j); break;
        case LayerKind::Velocity: v.v = velFrom(j); break;
        case LayerKind::Artic: v.a = articFrom(j); break;
        case LayerKind::Prob: v.pr = probFrom(j); break;
        default: break;
    }
    return v;
}
Json deltaJson(const Delta& d) {
    Json a = Json::array();
    for (const auto& e : d.entries) {
        Json o = Json::object();
        o.set("layer", Json::integer(static_cast<int>(e.layer)));
        o.set("step", Json::integer(e.step));
        if (e.step < 0) { o.set("lenBefore", Json::integer(e.lenBefore)); o.set("lenAfter", Json::integer(e.lenAfter)); }
        else { o.set("before", stepValueJson(e.layer, e.before)); o.set("after", stepValueJson(e.layer, e.after)); }
        a.push(o);
    }
    return a;
}
Delta deltaFrom(const Json& a) {
    Delta d;
    for (const auto& o : a.items()) {
        DeltaEntry e;
        e.layer = static_cast<LayerKind>(geti(o, "layer", 0));
        e.step = static_cast<int16_t>(geti(o, "step", 0));
        if (e.step < 0) { e.lenBefore = static_cast<uint16_t>(geti(o, "lenBefore", 1)); e.lenAfter = static_cast<uint16_t>(geti(o, "lenAfter", 1)); }
        else {
            if (auto* b = o.get("before")) e.before = stepValueFrom(e.layer, *b);
            if (auto* x = o.get("after")) e.after = stepValueFrom(e.layer, *x);
        }
        d.entries.push_back(e);
    }
    return d;
}

} // namespace

Json EngineAccess::save(const Engine& e) {
    Json o = Json::object();
    o.set("schemaVersion", Json::integer(kSchemaVersion));
    o.set("now", Json::integer(e.now_));
    o.set("nextToken", Json::integer(e.nextToken_));
    o.set("seq", Json::integer(e.seq_));
    o.set("harmony", ctxJson(e.global_));
    if (e.harmonyPending_) {
        Json h = ctxJson(e.harmonyNext_);
        h.set("time", Json::integer(e.harmonyTime_));
        o.set("harmonyPending", h);
    }
    Json vs = Json::array();
    for (int i = 0; i < e.nVoices_; ++i) {
        const Voice& v = voices(e)[static_cast<std::size_t>(i)];
        Json x = Json::object();
        x.set("id", Json::string(v.cfg.id));
        Json live = Json::object();
        live.set("muted", Json::boolean(v.cfg.muted));
        live.set("turingKnob", Json::integer(v.cfg.turing.knob));
        live.set("turingBitLocks", Json::string(hex64(v.cfg.turing.bitLocks)));
        live.set("euclidPulses", Json::integer(v.cfg.euclid.pulses));
        x.set("live", live);
        Json rng = Json::object();
        rng.set("generate", Json::integer(static_cast<int64_t>(v.rGen.counter())));
        rng.set("mutationWhen", Json::integer(static_cast<int64_t>(v.rMutWhen.counter())));
        rng.set("mutationWhat", Json::integer(static_cast<int64_t>(v.rMutWhat.counter())));
        rng.set("probability", Json::integer(static_cast<int64_t>(v.rProb.counter())));
        rng.set("turing", Json::integer(static_cast<int64_t>(v.rTuring.counter())));
        x.set("rng", rng);
        Json clk = Json::array();
        for (auto val : {v.clock.anchorMaster, v.clock.anchorVoice, v.clock.rateNum, v.clock.rateDen, v.clock.shift}) clk.push(Json::integer(val));
        x.set("clock", clk);
        Json pos = Json::array();
        for (int val : {v.rpos, v.ppos, v.vpos, v.apos, v.prpos}) pos.push(Json::integer(val));
        x.set("positions", pos);
        x.set("stepIndex", Json::integer(v.stepIndex));
        x.set("eventCount", Json::integer(static_cast<int64_t>(v.eventCount)));
        x.set("nextVoiceTime", Json::integer(v.nextVoiceTime));
        x.set("lastStepMaster", Json::integer(v.lastStepMaster));
        x.set("cycles", Json::integer(v.cycles));
        x.set("mutationsThisCycle", Json::integer(v.mutationsThisCycle));
        x.set("pendingMutations", Json::integer(v.pendingMutations));
        x.set("cycleWrapped", Json::boolean(v.cycleWrapped));
        Json mel = Json::array();
        for (int val : {v.prevPitch, v.prevDir, v.stepsSinceTonic}) mel.push(Json::integer(val));
        x.set("melodic", mel);
        x.set("ctx", ctxJson(v.ctx));
        x.set("register", Json::string(hex64(v.reg)));
        x.set("registerInitial", Json::string(hex64(v.regInitial)));
        Json fl = Json::array();
        for (std::size_t k = 0; k < v.flips.size(); ++k) { Json f = Json::array(); f.push(Json::integer(v.flips[k].step)); f.push(Json::integer(v.flips[k].bit)); fl.push(f); }
        x.set("flips", fl);
        x.set("pendingPulses", Json::integer(v.pendingPulses));
        Json tint = Json::array();
        for (int64_t val : {static_cast<int64_t>(v.tintCount), static_cast<int64_t>(v.tintPosIdx), static_cast<int64_t>(v.heldPitch), static_cast<int64_t>(v.heldToken), static_cast<int64_t>(v.tintPrev)}) tint.push(Json::integer(val));
        x.set("tint", tint);
        Json dh = Json::array();
        for (std::size_t k = 0; k < v.droneHeld.size(); ++k) { Json d = Json::array(); d.push(Json::integer(v.droneHeld[k])); d.push(Json::integer(v.droneTokens[k])); dh.push(d); }
        x.set("droneHeld", dh);
        x.set("droneEpoch", Json::integer(v.droneEpoch));
        Json mem = Json::object();
        mem.set("current", patternJson(v.mem.current()));
        mem.set("original", patternJson(v.mem.original()));
        Json hist = Json::array();
        for (std::size_t k = 0; k < v.mem.historySize(); ++k) hist.push(deltaJson(v.mem.historyAt(k)));
        mem.set("history", hist);
        Json snaps = Json::array();
        for (std::size_t k = 0; k < v.mem.snapshotCount(); ++k) snaps.push(patternJson(v.mem.snapshot(k)));
        mem.set("snapshots", snaps);
        x.set("memory", mem);
        vs.push(x);
    }
    o.set("voices", vs);
    Json pend = Json::array();
    for (std::size_t i = 0; i < e.heap_.size(); ++i) {
        const auto& p = e.heap_.at(i);
        Json a = Json::array();
        for (int64_t val : {static_cast<int64_t>(p.time), static_cast<int64_t>(p.kind), static_cast<int64_t>(p.topo), static_cast<int64_t>(p.seq), static_cast<int64_t>(p.token),
                            static_cast<int64_t>(p.port), static_cast<int64_t>(p.channel), static_cast<int64_t>(p.note), static_cast<int64_t>(p.velocity), static_cast<int64_t>(p.voice)})
            a.push(Json::integer(val));
        pend.push(a);
    }
    o.set("pending", pend);
    Json own = Json::array();
    for (int p = 0; p < kMaxPortsMidi; ++p) for (int ch = 0; ch < 16; ++ch) for (int n = 0; n < 128; ++n) {
        const auto& en = e.owners_.entry(p, ch, n);
        if (!en.count) continue;
        Json a = Json::array();
        for (int64_t val : {static_cast<int64_t>(p), static_cast<int64_t>(ch), static_cast<int64_t>(n), static_cast<int64_t>(en.count), static_cast<int64_t>(en.token)}) a.push(Json::integer(val));
        own.push(a);
    }
    o.set("owners", own);
    return o;
}

bool EngineAccess::load(Engine& e, const Json& o, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    if (!o.isObject()) return fail("runtime state must be an object");
    auto* vs = o.get("voices");
    if (!vs || vs->size() != static_cast<std::size_t>(e.nVoices_)) return fail("runtime state does not match this scene's voices");
    e.now_ = o.get("now") ? o.get("now")->asInt() : 0;
    e.nextToken_ = static_cast<uint32_t>(geti(o, "nextToken", 1));
    e.seq_ = static_cast<uint32_t>(o.get("seq") ? o.get("seq")->asInt() : 0);
    if (auto* h = o.get("harmony")) e.global_ = ctxFrom(*h);
    e.harmonyPending_ = false;
    if (auto* h = o.get("harmonyPending")) { e.harmonyNext_ = ctxFrom(*h); e.harmonyTime_ = h->get("time")->asInt(); e.harmonyPending_ = true; }
    for (std::size_t i = 0; i < vs->size(); ++i) {
        const Json& x = (*vs)[i];
        int idx = e.voiceIndex(gets(x, "id", ""));
        if (idx < 0) return fail("runtime state names unknown voice '" + gets(x, "id", "") + "'");
        Voice& v = voices(e)[static_cast<std::size_t>(idx)];
        if (auto* l = x.get("live")) {
            v.cfg.muted = getb(*l, "muted", v.cfg.muted);
            v.cfg.turing.knob = geti(*l, "turingKnob", v.cfg.turing.knob);
            if (auto* b = l->get("turingBitLocks")) readU64(*b, v.cfg.turing.bitLocks);
            v.cfg.euclid.pulses = geti(*l, "euclidPulses", v.cfg.euclid.pulses);
        }
        if (auto* r = x.get("rng")) {
            v.rGen.setCounter(static_cast<uint64_t>(r->get("generate")->asInt()));
            v.rMutWhen.setCounter(static_cast<uint64_t>(r->get("mutationWhen")->asInt()));
            v.rMutWhat.setCounter(static_cast<uint64_t>(r->get("mutationWhat")->asInt()));
            v.rProb.setCounter(static_cast<uint64_t>(r->get("probability")->asInt()));
            v.rTuring.setCounter(static_cast<uint64_t>(r->get("turing")->asInt()));
        }
        if (auto* c = x.get("clock"); c && c->size() == 5) {
            v.clock.anchorMaster = (*c)[0].asInt(); v.clock.anchorVoice = (*c)[1].asInt();
            v.clock.rateNum = (*c)[2].asInt(); v.clock.rateDen = (*c)[3].asInt(); v.clock.shift = (*c)[4].asInt();
        }
        if (auto* p = x.get("positions"); p && p->size() == 5) {
            v.rpos = static_cast<int>((*p)[0].asInt()); v.ppos = static_cast<int>((*p)[1].asInt()); v.vpos = static_cast<int>((*p)[2].asInt());
            v.apos = static_cast<int>((*p)[3].asInt()); v.prpos = static_cast<int>((*p)[4].asInt());
        }
        v.stepIndex = x.get("stepIndex")->asInt();
        if (auto* ec = x.get("eventCount")) v.eventCount = static_cast<uint32_t>(ec->asInt());
        v.nextVoiceTime = x.get("nextVoiceTime")->asInt();
        v.lastStepMaster = x.get("lastStepMaster")->asInt();
        v.cycles = x.get("cycles")->asInt();
        v.mutationsThisCycle = geti(x, "mutationsThisCycle", 0);
        v.pendingMutations = geti(x, "pendingMutations", 0);
        v.cycleWrapped = getb(x, "cycleWrapped", false);
        if (auto* m = x.get("melodic"); m && m->size() == 3) {
            v.prevPitch = static_cast<int>((*m)[0].asInt()); v.prevDir = static_cast<int>((*m)[1].asInt()); v.stepsSinceTonic = static_cast<int>((*m)[2].asInt());
        }
        if (auto* c = x.get("ctx")) v.ctx = ctxFrom(*c);
        if (auto* r = x.get("register")) readU64(*r, v.reg);
        if (auto* r = x.get("registerInitial")) readU64(*r, v.regInitial);
        v.flips.clear();
        if (auto* f = x.get("flips")) for (const auto& a : f->items()) v.flips.push({a[0].asInt(), static_cast<int>(a[1].asInt())});
        v.pendingPulses = geti(x, "pendingPulses", -1);
        if (auto* t = x.get("tint"); t && t->size() >= 4) {
            v.tintCount = static_cast<uint32_t>((*t)[0].asInt()); v.tintPosIdx = static_cast<uint32_t>((*t)[1].asInt());
            v.heldPitch = static_cast<int>((*t)[2].asInt()); v.heldToken = static_cast<uint32_t>((*t)[3].asInt());
            if (t->size() > 4) v.tintPrev = static_cast<int>((*t)[4].asInt());
        }
        v.droneHeld.clear(); v.droneTokens.clear();
        if (auto* d = x.get("droneHeld")) for (const auto& a : d->items()) { v.droneHeld.push_back(static_cast<int8_t>(a[0].asInt())); v.droneTokens.push_back(static_cast<uint32_t>(a[1].asInt())); }
        v.droneEpoch = geti(x, "droneEpoch", 0);
        if (auto* m = x.get("memory")) {
            Pattern orig = patternFrom(*m->get("original"));
            v.mem.establish(orig);
            v.mem.currentMutable() = patternFrom(*m->get("current"));
            if (auto* s = m->get("snapshots")) for (const auto& p : s->items()) v.mem.pushSnapshot(patternFrom(p));
            if (auto* h = m->get("history")) for (const auto& d : h->items()) v.mem.pushHistory(deltaFrom(d));
        }
    }
    e.heap_.clear();
    if (auto* p = o.get("pending")) for (const auto& a : p->items()) {
        if (a.size() != 10) return fail("bad pending event");
        PendingEvent pe;
        pe.time = a[0].asInt(); pe.kind = static_cast<uint8_t>(a[1].asInt()); pe.topo = static_cast<uint8_t>(a[2].asInt());
        pe.seq = static_cast<uint32_t>(a[3].asInt()); pe.token = static_cast<uint32_t>(a[4].asInt()); pe.port = static_cast<uint8_t>(a[5].asInt());
        pe.channel = static_cast<uint8_t>(a[6].asInt()); pe.note = static_cast<uint8_t>(a[7].asInt()); pe.velocity = static_cast<uint8_t>(a[8].asInt());
        pe.voice = static_cast<int8_t>(a[9].asInt());
        e.heap_.push(pe);
    }
    e.owners_ = NoteOwnership{};
    e.owners_.policy = e.scene_.overlap;
    if (auto* ow = o.get("owners")) for (const auto& a : ow->items()) {
        auto& en = e.owners_.entry(static_cast<int>(a[0].asInt()), static_cast<int>(a[1].asInt()), static_cast<int>(a[2].asInt()));
        en.count = static_cast<uint16_t>(a[3].asInt()); en.token = static_cast<uint32_t>(a[4].asInt());
    }
    return true;
}

Json saveRuntimeState(const Engine& e) { return EngineAccess::save(e); }
bool loadRuntimeState(Engine& e, const Json& j, std::string* err) { return EngineAccess::load(e, j, err); }

} // namespace genseq
