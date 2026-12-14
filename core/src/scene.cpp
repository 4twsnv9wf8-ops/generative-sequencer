#include "genseq/scene.hpp"
#include <algorithm>
#include <cctype>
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
    if (*e1 || *e2 || a <= 0 || b <= 0 || a > 1024 || b > 1024) return false;   // within reach of the arithmetic
    MusicalTime t = noteValue(a, b);
    if (mod == '.') t = t * 3 / 2;
    if (mod == 't') t = t * 2 / 3;
    out = t;
    return t > 0;
}


// A span of musical time: a note value ("1/8", "3/4."), or "<n> bars" / "<n> beats" (n may be decimal).
bool parseSpan(std::string_view s, MusicalTime barLen, MusicalTime& out) {
    auto sp = s.find(' ');
    if (sp != std::string_view::npos) {
        std::string num(s.substr(0, sp));
        std::string_view unit = s.substr(sp + 1);
        char* e; double n = std::strtod(num.c_str(), &e);
        if (*e || !(n >= 0 && n <= 65536)) return false;   // NaN and spans past the arithmetic refused
        MusicalTime u = (unit == "bar" || unit == "bars") ? barLen : (unit == "beat" || unit == "beats") ? kQuarter : 0;
        if (!u) return false;
        out = static_cast<MusicalTime>(std::llround(n * static_cast<double>(u)));
        return true;
    }
    if (s == "0") { out = 0; return true; }
    return parseDuration(s, out);
}

namespace {

int permille(double x) { return static_cast<int>(std::lround(x * 1000.0)); }

// A delay time: a number of milliseconds (converted at the scene tempo) or a note value / "n beats".
bool readDelayTime(const Json& x, double bpm, MusicalTime barLen, MusicalTime& out, int& ms10) {
    ms10 = 0;
    if (x.isNumber()) {
        const double ms = x.asDouble();
        if (ms <= 0 || ms > 10000) return false;
        ms10 = static_cast<int>(ms * 10 + 0.5);
        out = static_cast<MusicalTime>(static_cast<double>(ms10) / 10000.0 * bpm / 60.0 * static_cast<double>(kQuarter) + 0.5);
        return out > 0;
    }
    return x.isString() && parseSpan(x.asString(), barLen, out) && out > 0;
}

bool readNote(const Json& j, int& midi) {
    if (j.isInt()) { midi = static_cast<int>(j.asInt()); return midi >= 0 && midi <= 127; }
    if (j.isString()) return parseNoteName(j.asString(), midi);
    return false;
}
// An input channel (1 … 16) or port, or "any" (−1). Absent: any.
bool readInputChannel(const Json& j, const char* key, int8_t& out) {
    out = -1;
    const Json* x = j.get(key);
    if (!x) return true;
    if (x->isString() && x->asString() == "any") return true;
    if (!x->isInt() || x->asInt() < 1 || x->asInt() > 16) return false;
    out = static_cast<int8_t>(x->asInt() - 1);
    return true;
}
bool readInputPort(const Json& j, int8_t& out) {
    out = -1;
    const Json* x = j.get("port");
    if (!x) return true;
    if (x->isString() && x->asString() == "any") return true;
    if (!x->isInt() || x->asInt() < 0 || x->asInt() >= kMaxPortsMidi) return false;
    out = static_cast<int8_t>(x->asInt());
    return true;
}
bool readQuantize(const std::string& q, int32_t& out) {
    HarmonyQuantize h;
    if (q == "now") h = HarmonyQuantize::Now;
    else if (q == "beat") h = HarmonyQuantize::Beat;
    else if (q == "bar") h = HarmonyQuantize::Bar;
    else if (q == "chord") h = HarmonyQuantize::Chord;
    else if (q == "phrase") h = HarmonyQuantize::Phrase;
    else return false;
    out = static_cast<int32_t>(h);
    return true;
}
bool readNoteRange(const Json& j, int& lo, int& hi) {
    const Json* r = j.get("range");
    if (!r) return true;
    return r->isArray() && r->size() == 2 && readNote((*r)[0], lo) && readNote((*r)[1], hi) && lo <= hi;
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
// A value a saved state must hold: missing reads as 0 rather than a null dereference.
static int64_t num(const Json& o, const char* k) { auto* x = o.get(k); return x ? x->asInt() : 0; }
// Harmonic Gravity: a number 0 … 1, a word (strong, moderate, weak, none), or
// { "amount", "anchor": "tonic" | "chord" | a note name, "pull": 0 … 1 }. Unset fields stay −1.
bool parseGravity(const Json& x, int& amount, int& anchor, int& anchorPc, int& pull, int& stable, std::string& why) {
    auto level = [&](const Json& a) -> bool {
        if (a.isNumber()) { amount = clampv(permille(a.asDouble()), 0, 1000); return true; }
        if (!a.isString()) return false;
        const std::string w = a.asString();
        if (w == "strong") amount = 850; else if (w == "moderate") amount = 550; else if (w == "weak") amount = 250; else if (w == "none") amount = 0;
        else return false;
        return true;
    };
    if (!x.isObject()) { if (!level(x)) { why = "a number 0 … 1, strong, moderate, weak or none"; return false; } return true; }
    if (auto* a = x.get("amount")) { if (!level(*a)) { why = "amount: a number 0 … 1, strong, moderate, weak or none"; return false; } }
    if (auto* an = x.get("anchor")) {
        const std::string s = an->isString() ? an->asString() : "";
        int pc = -1;
        if (s == "tonic") anchor = 0;
        else if (s == "chord") anchor = 1;
        else if (parsePitchClass(s, pc)) { anchor = 2; anchorPc = pc; }
        else { why = "anchor: tonic, chord or a note name"; return false; }
    }
    if (auto* p = x.get("pull")) { if (!p->isNumber()) { why = "pull: 0 … 1"; return false; } pull = clampv(permille(p->asDouble()), 0, 1000); }
    if (auto* s = x.get("stable")) {                       // extensions heard as stable: ["maj7", "9", "6"]
        static constexpr std::pair<const char*, int> kExt[] = {{"b9", 1}, {"9", 2}, {"2", 2}, {"b3", 3}, {"#9", 3}, {"3", 4}, {"4", 5}, {"11", 5}, {"#11", 6}, {"b5", 6},
                                                                {"b6", 8}, {"b13", 8}, {"6", 9}, {"13", 9}, {"7", 10}, {"b7", 10}, {"maj7", 11}};
        if (!s->isArray()) { why = "stable: a list such as [\"maj7\", \"9\", \"6\"]"; return false; }
        stable = 0;
        for (const auto& e : s->items()) {
            int bit = -1;
            if (e.isString()) for (const auto& [n, b] : kExt) if (e.asString() == n) bit = b;
            if (bit < 0) { why = "stable: interval names b9 9 b3 3 4 11 #11 b6 6 13 7 b7 maj7"; return false; }
            stable |= 1 << bit;
        }
    }
    return true;
}

// How a voice follows the harmony ("none" is the older name of "key").
bool parseFollow(const Json& x, int& out, bool allowAuto) {
    const std::string f = x.isString() ? x.asString() : "";
    if (f == "auto" && allowAuto) out = -1;
    else if (f == "key" || f == "none") out = 0;
    else if (f == "root") out = 1;
    else if (f == "tones") out = 2;
    else if (f == "fixed") out = 3;
    else return false;
    return true;
}
double getd(const Json& o, const char* k, double def) { auto* x = o.get(k); return x && x->isNumber() ? x->asDouble() : def; }
bool getb(const Json& o, const char* k, bool def) { auto* x = o.get(k); return x && x->isBool() ? x->asBool() : def; }
std::string gets(const Json& o, const char* k, const std::string& def) { auto* x = o.get(k); return x && x->isString() ? x->asString() : def; }

bool parsePitchItem(const Json& x, PitchStep& out, Ctx& c) {
    out.notes.clear();
    auto one = [&](const Json& y) {
        PitchRef r;
        if (y.isInt()) { r.degree = static_cast<int16_t>(y.asInt()); }
        else if (y.isString() && !y.asString().empty() && (std::isdigit(static_cast<unsigned char>(y.asString()[0])) || y.asString()[0] == '-')) {
            // a degree with an alteration: "3#" a semitone up, "6b" down ("bb", "##" two)
            const std::string& t = y.asString();
            char* e = nullptr;
            const long d = std::strtol(t.c_str(), &e, 10);
            if (e == t.c_str()) return c.fail("bad degree '" + t + "'");
            int alt = 0;
            for (; *e; ++e) { if (*e == '#') ++alt; else if (*e == 'b') --alt; else return c.fail("bad degree '" + t + "': a number, then # or b"); }
            r.degree = static_cast<int16_t>(clampv(static_cast<int>(d), -128, 128));
            r.alteration = static_cast<int8_t>(clampv(alt, -2, 2));
        }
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
    v.sourceHash = fnv1a64(j.dump());       // what was written (with the scene's tempo, key and seed: see transitions)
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
        // bounded, so a voice can never ask the render for more steps than a block can hold
        if (v.rateNum > 4096 || v.rateDen > 4096 || v.rateNum > 16 * v.rateDen || v.rateDen > 16 * v.rateNum)
            return c.fail("rate: each part at most 4096, and between 1/16 and 16 times as fast");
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
    if (auto* g = j.get("gravity")) {                        // this voice's own Harmonic Gravity
        int amount = -1, anchor = -1, apc = -1, pull = -1, stable = -1;
        std::string m;
        if (!parseGravity(*g, amount, anchor, apc, pull, stable, m)) return c.fail("gravity: " + m);
        v.gravityOwn = amount; v.gravityAnchor = static_cast<int8_t>(anchor); v.gravityAnchorPc = static_cast<int8_t>(apc); v.gravityPull = pull; v.gravityStable = stable;
    }
    if (auto* o = j.get("ornament")) {                       // contextual chromaticism (docs/SATIE.md)
        OrnamentConfig& oc = v.orn;
        oc.enabled = true;
        if (o->isString()) { if (!parseOrnMode(o->asString(), oc.mode)) return c.fail("ornament: strict, ornamental, expressive, modal, ambiguous or free"); }
        else if (o->isObject()) {
            if (auto* m = o->get("mode")) { if (!m->isString() || !parseOrnMode(m->asString(), oc.mode)) return c.fail("ornament.mode: strict, ornamental, expressive, modal, ambiguous or free"); }
            oc.ratePermille = clampv(permille(getd(*o, "rate", 0.25)), 0, 1000);
            if (auto* l = o->get("length")) { if (!l->isString() || !parseDuration(l->asString(), oc.length)) return c.fail("ornament.length: a note value"); }
            if (auto* r = o->get("resolution")) {                // a name, or an amount: 1 resolves at once … 0 may stay unresolved
                if (r->isNumber()) oc.resolution = ornResolutionOf(clampv(permille(r->asDouble()), 0, 1000));
                else if (!r->isString() || !parseOrnResolution(r->asString(), oc.resolution)) return c.fail("ornament.resolution: immediate, delayed, harmony, phrase, none, or 0 … 1");
            }
            if (auto* x = o->get("chromaticism")) oc.chromaticOwn = clampv(permille(x->asDouble()), 0, 1000);
            if (auto* e = o->get("enabled")) oc.enabled = e->asBool();
        } else return c.fail("ornament: a mode name or an object");
    }
    if (auto* r = j.get("remap")) { if (!r->isString() || !parseRemapPolicy(r->asString(), v.remap)) return c.fail("unknown remap policy"); }
    if (auto* vel = j.get("velocity")) {
        if (!vel->isArray() || vel->size() != 2) return c.fail("velocity must be [low, high]");
        v.velLow = clampv(static_cast<int>((*vel)[0].asInt()), 1, 127); v.velHigh = clampv(static_cast<int>((*vel)[1].asInt()), v.velLow, 127);
    }
    v.gatePermille = clampv(permille(getd(j, "gate", 0.5)), 10, 2000);
    v.gateVariation = clampv(permille(getd(j, "gateVariation", 0.0)), 0, 1000);
    if (const double ng = getd(j, "noteGate", 0.0); ng > 0) v.noteGate = clampv(permille(ng), 50, 1500);
    v.swingPermille = clampv(permille(getd(j, "swing", 0.5)), 500, 750);
    v.microOffset = static_cast<MusicalTime>(std::max(0, geti(j, "microOffsetTicks", 0))) * kTick;
    v.muted = getb(j, "muted", false);
    v.mono = getb(j, "mono", true);
    if (auto* h = j.get("humanize")) {                       // Phase 4: performance deviations
        if (!h->isObject()) return c.fail("humanize must be an object");
        const double ms = getd(*h, "timing", 0.0);
        if (ms < 0 || ms > 100) return c.fail("humanize.timing must be 0..100 ms");
        v.human.timingMs10 = static_cast<int>(ms * 10 + 0.5);
        v.human.timing = static_cast<MusicalTime>(static_cast<double>(v.human.timingMs10) / 10000.0 * sc.bpm / 60.0 * static_cast<double>(kQuarter) + 0.5);
        v.human.driftPermille = clampv(permille(getd(*h, "drift", 0.0)), 0, 1000);
        v.human.velocity = clampv(geti(*h, "velocity", 0), 0, 64);
        v.human.gatePermille = clampv(permille(getd(*h, "gate", 0.0)), 0, 900);
    }
    if (auto* a = j.get("delayAware")) {                     // listen to the predicted echoes
        if (a->isNumber()) v.aware.densityPermille = clampv(permille(a->asDouble()), 0, 1000);
        else if (a->isObject()) {
            v.aware.densityPermille = clampv(permille(getd(*a, "density", 0.5)), 0, 1000);
            v.aware.pitch = getb(*a, "pitch", false);
        } else return c.fail("delayAware is a number 0 … 1 or { \"density\": …, \"pitch\": true }");
    }
    if (auto* ec = j.get("echo")) {
        if (!ec->isObject()) return c.fail("echo must be an object");
        auto& e = v.echo;
        e.sourceId = gets(*ec, "source", "");
        if (e.sourceId.empty()) return c.fail("echo.source is required");
        const Json* tm = ec->get("time");
        if (!tm || !readDelayTime(*tm, sc.bpm, sc.barTime(), e.time, e.timeMs10)) return c.fail("echo.time: a note value such as \"3/16\", or milliseconds");
        e.repeats = clampv(geti(*ec, "repeats", 3), 1, 16);
        e.feedbackPermille = clampv(permille(getd(*ec, "feedback", 0.6)), 0, 950);
        e.transpose = clampv(geti(*ec, "transpose", 0), -7, 7);
        e.probPermille = clampv(permille(getd(*ec, "probability", 1.0)), 0, 1000);
        e.acceptEchoes = getb(*ec, "acceptEchoes", false);
        const std::string t = gets(*ec, "timing", "performed");
        if (t != "performed" && t != "logical") return c.fail("echo.timing must be performed|logical");
        e.followPerformed = t == "performed";
    } else if (v.engine == EngineType::Echo) return c.fail("engine 'echo' requires an \"echo\" block");
    if (auto* co = j.get("coincide")) {                      // a note where two voices' onsets meet
        if (!co->isObject()) return c.fail("coincide must be an object");
        auto& k = v.coincide;
        const Json* ss = co->get("sources");
        if (!ss || !ss->isArray() || ss->items().size() != 2) return c.fail("coincide.sources: two voice ids");
        std::size_t n = 0;
        for (const auto& x : ss->items()) {
            if (!x.isString() || x.asString().empty()) return c.fail("coincide.sources: two voice ids");
            k.sourceIds[n++] = x.asString();
        }
        if (auto* t = co->get("tolerance")) {
            if (t->isNumber() && t->asDouble() == 0) k.tolerance = 0;
            else if (!t->isString() || !parseDuration(t->asString(), k.tolerance)) return c.fail("coincide.tolerance: 0 or a note value");
        }
        const std::string p = gets(*co, "pitch", "root");
        if (p == "root") k.pitch = CoincideConfig::Pitch::Root;
        else if (p == "higher") k.pitch = CoincideConfig::Pitch::Higher;
        else if (p == "lower") k.pitch = CoincideConfig::Pitch::Lower;
        else return c.fail("coincide.pitch must be root|higher|lower");
        if (auto* l = co->get("length")) { if (!l->isString() || !parseDuration(l->asString(), k.length)) return c.fail("coincide.length: a note value"); }
        k.velocityPermille = clampv(permille(getd(*co, "velocity", 1.0)), 0, 1000);
    } else if (v.engine == EngineType::Coincide) return c.fail("engine 'coincide' requires a \"coincide\" block");
    if (auto* lv = j.get("live")) {                          // notes from a MIDI input (Phase 5b)
        if (!lv->isObject()) return c.fail("live must be an object");
        LiveConfig& l = v.live;
        if (!readInputChannel(*lv, "channel", l.channel)) return c.fail("live.channel: 1 … 16 or \"any\"");
        if (!readInputPort(*lv, l.port)) return c.fail("live.port: a port number or \"any\"");
        if (!readNoteRange(*lv, l.low, l.high)) return c.fail("live.range is [low, high] (note names or numbers)");
        l.thru = getb(*lv, "thru", true);
        const std::string q = gets(*lv, "quantize", "none");
        if (q == "none") l.quantize = LiveConfig::Quantize::None;
        else if (q == "scale") l.quantize = LiveConfig::Quantize::Scale;
        else if (q == "chord") l.quantize = LiveConfig::Quantize::Chord;
        else return c.fail("live.quantize must be none|scale|chord");
        if (auto* ve = lv->get("velocity")) {
            if (ve->isString() && ve->asString() == "played") l.velocity = -1;
            else if (ve->isInt() && ve->asInt() >= 1 && ve->asInt() <= 127) l.velocity = static_cast<int>(ve->asInt());
            else return c.fail("live.velocity: \"played\" or 1 … 127");
        }
        l.transpose = clampv(geti(*lv, "transpose", 0), -48, 48);
    }
    v.densityPermille = clampv(permille(getd(j, "density", 1.0)), 0, 2000);
    v.octave = clampv(geti(j, "octave", 0), -3, 3);
    if (auto* r = j.get("ratchet")) {
        if (!r->isObject()) return c.fail("ratchet must be an object");
        v.ratchet.prob = probFromPermille(clampv(permille(getd(*r, "probability", 0.0)), 0, 1000));
        v.ratchet.minCount = clampv(geti(*r, "min", 2), 2, 8);
        v.ratchet.maxCount = clampv(geti(*r, "max", std::max(3, v.ratchet.minCount)), v.ratchet.minCount, 8);
        v.ratchet.rampPermille = clampv(permille(getd(*r, "ramp", 0.0)), -1000, 1000);
        std::string sp = gets(*r, "spacing", "even");
        if (sp == "even") v.ratchet.spacing = RatchetSpacing::Even;
        else if (sp == "accelerando") v.ratchet.spacing = RatchetSpacing::Accelerando;
        else if (sp == "ritardando") v.ratchet.spacing = RatchetSpacing::Ritardando;
        else return c.fail("ratchet.spacing must be even, accelerando or ritardando");
    }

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
    // A steady voice (docs/PULSE.md) keeps its pulse exactly: no humanising, generated ratchets, swing,
    // mutation or delay-aware thinning, whatever is written; modulation of them is refused by the guard.
    v.steady = getb(j, "steady", false);
    if (v.steady) {
        v.human = HumanizeConfig{};
        v.ratchet.prob = 0;
        v.swingPermille = 500;
        v.mutation.every = MutationBoundary::Never;
        v.aware = DelayAwareConfig{};
    }
    if (auto* p = j.get("pattern")) {
        auto& e = v.explicitLayers;
        if (auto* x = p->get("pitch")) {
            if (!x->isArray()) return c.fail("pattern.pitch must be an array");
            e.hasPitch = true;
            for (const auto& it : x->items()) { PitchStep s; if (!parsePitchItem(it, s, c)) return false; e.pitch.push_back(s); }
        }
        if (auto* x = p->get("rhythm")) {
            if (!x->isString()) return c.fail("pattern.rhythm must be a string of x . - (or 2-8 for a ratchet), each optionally *n steps long");
            e.hasRhythm = true;
            const std::string& str = x->asString();
            for (std::size_t i = 0; i < str.size(); ++i) {
                const char ch = str[i];
                if (ch == ' ' || ch == '|') continue;
                RhythmStep r;
                if (ch == 'x' || ch == 'X') r.type = RhythmStep::Type::Trigger;
                else if (ch >= '2' && ch <= '8') { r.type = RhythmStep::Type::Trigger; r.ratchet = static_cast<uint8_t>(ch - '0'); }   // a ratchet
                else if (ch == '.') r.type = RhythmStep::Type::Rest;
                else if (ch == '-') r.type = RhythmStep::Type::Tie;
                else return c.fail(std::string("bad rhythm character '") + ch + "'");
                if (i + 1 < str.size() && str[i + 1] == '*') {      // "x*3": three steps long
                    std::size_t k = i + 2; int n = 0;
                    while (k < str.size() && std::isdigit(static_cast<unsigned char>(str[k])) && n <= kMaxSteps) n = n * 10 + (str[k++] - '0');
                    if (k == i + 2 || n < 1 || n > kMaxSteps) return c.fail("pattern.rhythm: a length after * is 1.." + std::to_string(kMaxSteps) + " steps");
                    r.duration = static_cast<uint16_t>(n);
                    i = k - 1;
                }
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
        else if (m == "chord") dc.mode = DroneConfig::Mode::Chord;
        else if (m == "bass") dc.mode = DroneConfig::Mode::Bass;
        else return c.fail("drone.mode must be tonic|tonic-fifth|triad|pedal|chord|bass");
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
    // --- Phase 2 engines ---------------------------------------------------
    const MusicalTime barLen = sc.barTime();
    // --- Phase 3: following the harmony, chordal voice leading ---------------
    if (auto* cf = j.get("chordFollow")) {
        int f;
        if (!parseFollow(*cf, f, true)) return c.fail("chordFollow must be auto|root|tones|key|fixed");
        v.chordFollow = static_cast<int8_t>(f);
    }
    v.constraints.chordTonePermille = clampv(permille(getd(j, "chordToneWeight", 6.0)), 0, 100000);
    if (auto* ch = j.get("chords")) {
        auto& cc = v.chords;
        auto& vs = cc.voicing;
        vs.voices = geti(*ch, "voices", 4);
        if (vs.voices < 1 || vs.voices > kMaxChord) return c.fail("chords.voices must be 1–8 (bass included)");
        const std::string sp = gets(*ch, "spacing", "close");
        if (sp == "close") vs.spacing = VoicingSpec::Spacing::Close;
        else if (sp == "open") vs.spacing = VoicingSpec::Spacing::Open;
        else if (sp == "spread") vs.spacing = VoicingSpec::Spacing::Spread;
        else return c.fail("chords.spacing must be close|open|spread");
        const std::string ba = gets(*ch, "bass", "root");
        if (ba == "root") vs.bass = VoicingSpec::Bass::Root;
        else if (ba == "pedal") vs.bass = VoicingSpec::Bass::Pedal;
        else if (ba == "free") vs.bass = VoicingSpec::Bass::Free;
        else if (ba == "none") vs.bass = VoicingSpec::Bass::None;
        else return c.fail("chords.bass must be root|pedal|free|none");
        const std::string inv = gets(*ch, "inversion", "any");
        if (inv == "any") vs.inversion = -1;
        else if (inv == "root") vs.inversion = 0;
        else if (inv == "first") vs.inversion = 1;
        else if (inv == "second") vs.inversion = 2;
        else if (inv == "third") vs.inversion = 3;
        else return c.fail("chords.inversion must be any|root|first|second|third");
        vs.maxMove = clampv(geti(*ch, "maxMove", 7), 0, 24);
        vs.commonTonePermille = clampv(permille(getd(*ch, "commonTones", 0.8)), 0, 1000);
        vs.allowCrossing = getb(*ch, "crossing", false);
        vs.parallelPermille = clampv(permille(getd(*ch, "parallels", 0.6)), 0, 1000);
        if (auto* cd = ch->get("chord")) {
            if (cd->isString()) {
                if (cd->asString() != "harmony") {
                    if (!parseChordShape(cd->asString(), cc.shape)) return c.fail("chords.chord must be \"harmony\", a chord shape (triad, seventh, ninth, sus2, sus4, add9, six, power, quartal, quartal4) or a list of semitones above the root");
                    cc.ownShape = true;
                }
            } else if (cd->isArray()) {
                for (const auto& x : cd->items()) cc.custom.mask |= static_cast<uint16_t>(1u << floorMod(static_cast<int>(x.asInt()), 12));
                cc.custom.mask |= 1u;   // the root
            } else return c.fail("bad chords.chord");
        }
        cc.tensionPermille = clampv(permille(getd(*ch, "tension", 0.0)), 0, 1000);
        cc.retriggerBars = clampv(geti(*ch, "retriggerBars", 0), 0, 1000);
        if (auto* br = ch->get("bassRange")) {
            if (!br->isArray() || br->size() != 2 || !readNote((*br)[0], vs.bassLow) || !readNote((*br)[1], vs.bassHigh) || vs.bassLow > vs.bassHigh)
                return c.fail("chords.bassRange must be [low, high]");
            cc.bassRangeGiven = true;
        }
        if (auto* f = ch->get("fit")) {                      // free (default) … strict, or an amount
            if (f->isString() && f->asString() == "free") cc.fitPermille = 0;
            else if (f->isString() && f->asString() == "strict") cc.fitPermille = 1000;
            else if (f->isNumber()) cc.fitPermille = clampv(permille(f->asDouble()), 0, 1000);
            else return c.fail("chords.fit: free, strict, or an amount 0 … 1");
        }
        if (auto* co = ch->get("collection")) {              // {"voice": id} or {"scale": name}; a bare string is a voice id
            if (co->isString()) cc.fitVoiceId = co->asString();
            else if (co->isObject() && co->get("voice") && co->get("voice")->isString()) cc.fitVoiceId = co->get("voice")->asString();
            else if (co->isObject() && co->get("scale") && co->get("scale")->isString()) {
                cc.fitScale = static_cast<int16_t>(ScaleLibrary::builtin().indexOf(co->get("scale")->asString()));
                if (cc.fitScale < 0) return c.fail("chords.collection: unknown scale '" + co->get("scale")->asString() + "'");
            } else return c.fail("chords.collection: a voice id, {\"voice\": id} or {\"scale\": name}");
        }
        if (auto* ps = ch->get("parts")) {
            if (!ps->isArray() || ps->size() > static_cast<std::size_t>(kMaxVoicing)) return c.fail("chords.parts: up to 8 rhythm strings, bottom voice first");
            for (const auto& x : ps->items()) {
                if (!x.isString() || x.asString().empty() || x.asString().size() > 64 || x.asString().find_first_not_of("x.-") != std::string::npos)
                    return c.fail("chords.parts: each part is a rhythm string of x . - (up to 64 steps)");
                auto& part = cc.parts[static_cast<std::size_t>(cc.nParts++)];
                for (char ch2 : x.asString()) part.push_back(ch2);
            }
        }
    }
    auto spanOf = [&](const Json& o, const char* key, MusicalTime& out) {
        auto* x = o.get(key);
        if (!x) return true;
        return x->isString() && parseSpan(x->asString(), barLen, out);
    };
    // A duration in steps: a number of steps, or a note value that is a whole number of steps.
    auto stepsOf = [&](const Json& x, int& out) {
        if (x.isNumber()) { out = static_cast<int>(x.asInt()); return out >= 1 && out <= 4096; }
        if (x.isString() && !x.asString().empty() && x.asString().find_first_not_of("0123456789") == std::string::npos) {
            out = std::atoi(x.asString().c_str());
            return out >= 1 && out <= 4096;
        }
        MusicalTime d;
        if (!x.isString() || !parseDuration(x.asString(), d) || d % v.stepLen != 0) return false;
        out = static_cast<int>(d / v.stepLen);
        return out >= 1 && out <= 4096;
    };
    if (auto* is = j.get("isorhythm")) {
        auto& ic = v.iso;
        if (auto* col = is->get("color")) {
            if (col->isArray()) {
                for (const auto& x : col->items()) {
                    PitchStep ps;
                    if (!parsePitchItem(x, ps, c)) return false;
                    if (ic.color.full()) return c.fail("isorhythm.color: at most 128 entries");
                    ic.color.push_back(ps);
                }
            } else if (col->isObject()) {
                ic.colorGenerate = clampv(geti(*col, "generate", 0), 0, kMaxSteps);
                ic.colorFrom = gets(*col, "from", "");
                if (!ic.colorGenerate && ic.colorFrom.empty()) return c.fail("isorhythm.color object needs \"generate\" or \"from\"");
            } else return c.fail("isorhythm.color must be a list or an object");
        }
        if (auto* ta = is->get("talea")) {
            if (ta->isArray()) {
                for (const auto& x : ta->items()) {
                    RhythmStep r{RhythmStep::Type::Trigger, 1};
                    Json item = x;
                    if (x.isString() && !x.asString().empty() && x.asString()[0] == 'r') { r.type = RhythmStep::Type::Rest; item = Json::string(x.asString().substr(1)); }
                    int n;
                    if (!stepsOf(item, n)) return c.fail("isorhythm.talea: each value is a number of steps or a note value that is a whole number of steps (\"r\" prefix for a rest)");
                    r.duration = static_cast<uint16_t>(n);
                    if (ic.talea.full()) return c.fail("isorhythm.talea: at most 128 values");
                    ic.talea.push_back(r);
                }
            } else if (ta->isObject()) {
                if (auto* e = ta->get("euclid")) {
                    if (!e->isArray() || e->size() != 2) return c.fail("isorhythm.talea.euclid must be [pulses, steps]");
                    ic.euclidPulses = static_cast<int>((*e)[0].asInt()); ic.euclidSteps = static_cast<int>((*e)[1].asInt());
                    ic.euclidRotation = geti(*ta, "rotation", 0);
                }
                ic.taleaFrom = gets(*ta, "from", "");
                if (ic.euclidPulses < 0 && ic.taleaFrom.empty()) return c.fail("isorhythm.talea object needs \"euclid\" or \"from\"");
            } else return c.fail("isorhythm.talea must be a list or an object");
        }
        if (ic.color.empty() && !ic.colorGenerate && ic.colorFrom.empty()) return c.fail("isorhythm needs a color");
        if (ic.talea.empty() && ic.euclidPulses < 0 && ic.taleaFrom.empty()) return c.fail("isorhythm needs a talea");
        ic.colorRotation = geti(*is, "colorRotation", 0);
        ic.taleaRotation = geti(*is, "taleaRotation", 0);
        if (auto* ac = is->get("accents")) {
            if (ac->isArray()) {
                ic.accentsGraded = true;
                for (const auto& x : ac->items()) {
                    if (!x.isNumber() || x.asInt() < 1 || x.asInt() > 127) return c.fail("isorhythm.accents: graded accents are velocities 1–127");
                    if (!ic.accents.full()) ic.accents.push_back(static_cast<uint8_t>(x.asInt()));
                }
            } else if (ac->isString()) {
                for (char ch : ac->asString()) if (!ic.accents.full()) ic.accents.push_back(ch == 'x' || ch == 'X' ? 1 : 0);
            } else return c.fail("isorhythm.accents is a string such as \"x..x.\" or a list of velocities");
        }
        if (auto* sc2 = is->get("scale")) {   // rhythmic augmentation / diminution of the whole voice
            if (!sc2->isArray() || sc2->size() != 2 || (*sc2)[0].asInt() <= 0 || (*sc2)[1].asInt() <= 0 || (*sc2)[0].asInt() > 16 || (*sc2)[1].asInt() > 16)
                return c.fail("isorhythm.scale must be [num, den], each 1 … 16, e.g. [2, 1] for augmentation");
            v.rateNum *= (*sc2)[1].asInt(); v.rateDen *= (*sc2)[0].asInt();
        }
    } else if (v.engine == EngineType::Isorhythm) return c.fail("engine 'isorhythm' requires an \"isorhythm\" block");

    if (auto* pe = j.get("pendulum")) {
        auto& pc = v.pend;
        pc.center = geti(*pe, "center", 0);
        pc.amplitude = clampv(geti(*pe, "amplitude", 3), 0, 64);
        pc.minAmp = clampv(geti(*pe, "min", 1), 0, 64);
        pc.maxAmp = clampv(geti(*pe, "max", std::max(7, pc.amplitude)), pc.minAmp, 64);
        std::string side = gets(*pe, "side", "both");
        if (side == "both") pc.side = PendulumConfig::Side::Both;
        else if (side == "above") pc.side = PendulumConfig::Side::Above;
        else if (side == "below") pc.side = PendulumConfig::Side::Below;
        else return c.fail("pendulum.side must be both|above|below");
        std::string st = gets(*pe, "start", "up");
        if (st != "up" && st != "down") return c.fail("pendulum.start must be up|down");
        pc.startDir = st == "up" ? 1 : -1;
        pc.stride = clampv(geti(*pe, "stride", 1), 1, 12);
        std::string env = gets(*pe, "envelope", "constant");
        using E = PendulumConfig::Envelope;
        if (env == "constant") pc.envelope = E::Constant;
        else if (env == "expand") pc.envelope = E::Expand;
        else if (env == "contract") pc.envelope = E::Contract;
        else if (env == "breathe") pc.envelope = E::Breathe;
        else if (env == "damped") pc.envelope = E::Damped;
        else return c.fail("pendulum.envelope must be constant|expand|contract|breathe|damped");
        pc.growth = clampv(geti(*pe, "growth", 1), 1, 12);
        pc.dampPermille = clampv(permille(getd(*pe, "damping", 0.8)), 1, 999);
        pc.restart = getb(*pe, "restart", true);
        pc.repeatExtremes = clampv(geti(*pe, "repeatExtremes", 0), 0, 16);
        pc.holdCenter = clampv(geti(*pe, "holdCenter", 0), 0, 16);
        if (auto* cm = pe->get("centerMotion")) {
            pc.centerEvery = clampv(geti(*cm, "every", 0), 0, 1000);
            pc.centerStep = geti(*cm, "step", 0);
            if (auto* path = cm->get("path")) for (const auto& x : path->items()) if (!pc.centerPath.full()) pc.centerPath.push_back(static_cast<int16_t>(x.asInt()));
        }
        if (auto* tm = pe->get("timing")) {
            if (!tm->isString() || (tm->asString() != "even" && tm->asString() != "pendulum")) return c.fail("pendulum.timing must be even|pendulum");
            pc.physicalTiming = tm->asString() == "pendulum";
        }
        pc.slowest = clampv(geti(*pe, "slowest", 3), 1, 16);
        std::string sw = gets(*pe, "swing", "period");
        if (sw != "period" && sw != "half") return c.fail("pendulum.swing must be period|half");
        pc.fullPeriod = sw == "period";
    }

    if (auto* ad = j.get("additive")) {
        auto& ac = v.add;
        auto* ph = ad->get("phrase");
        if (!ph || !ph->isArray() || ph->size() == 0) return c.fail("additive.phrase must be a non-empty list (null for a rest)");
        for (const auto& x : ph->items()) {
            PitchStep ps;
            if (!x.isNull() && !parsePitchItem(x, ps, c)) return false;
            if (ac.phrase.full()) return c.fail("additive.phrase: at most 128 elements");
            ac.phrase.push_back(ps);
        }
        if (auto* du = ad->get("durations")) for (const auto& x : du->items()) {
            int n; if (!stepsOf(x, n)) return c.fail("additive.durations: steps or note values that are whole numbers of steps");
            if (!ac.durations.full()) ac.durations.push_back(static_cast<uint16_t>(n));
        }
        using M = AdditiveConfig::Mode; using O = AdditiveConfig::Order; using P = AdditiveConfig::Process;
        std::string mode = gets(*ad, "mode", "expand");
        if (mode == "expand") ac.mode = M::Expand; else if (mode == "reveal") ac.mode = M::Reveal;
        else if (mode == "extend") ac.mode = M::Extend; else if (mode == "fill") ac.mode = M::Fill;
        else return c.fail("additive.mode must be expand|reveal|extend|fill");
        if (auto* ord = ad->get("order")) {
            if (ord->isArray()) { ac.order = O::List; for (const auto& x : ord->items()) if (!ac.listOrder.full()) ac.listOrder.push_back(static_cast<uint8_t>(clampv(static_cast<int>(x.asInt()), 0, 127))); }
            else {
                std::string o = ord->isString() ? ord->asString() : "";
                if (o == "start") ac.order = O::Start; else if (o == "end") ac.order = O::End;
                else if (o == "center") ac.order = O::Center; else if (o == "random") ac.order = O::Random;
                else if (o == "probability") ac.order = O::Probability;
                else return c.fail("additive.order must be start|end|center|random|probability or a list of element indices");
            }
        }
        std::string pr = gets(*ad, "process", "add");
        if (pr == "add") ac.process = P::Add; else if (pr == "subtract") ac.process = P::Subtract;
        else if (pr == "add-subtract") ac.process = P::AddSubtract; else if (pr == "subtract-add") ac.process = P::SubtractAdd;
        else return c.fail("additive.process must be add|subtract|add-subtract|subtract-add");
        ac.loop = getb(*ad, "loop", false);
        if (auto* rp = ad->get("repeats")) {
            if (rp->isNumber()) ac.repeats.push_back(static_cast<uint16_t>(clampv(static_cast<int>(rp->asInt()), 1, 1000)));
            else for (const auto& x : rp->items()) if (!ac.repeats.full()) ac.repeats.push_back(static_cast<uint16_t>(clampv(static_cast<int>(x.asInt()), 1, 1000)));
        }
        ac.perStage = clampv(geti(*ad, "perStage", 1), 1, 128);
        ac.probPermille = clampv(permille(getd(*ad, "probability", 0.5)), 1, 1000);
        ac.minimum = clampv(geti(*ad, "minimum", ac.mode == M::Reveal ? 1 : 1), 0, 128);
        ac.maxRepeat = clampv(geti(*ad, "maxRepeat", 3), 1, 16);
        ac.fillOffset = clampv(geti(*ad, "fillOffset", 1), 1, 127);
        std::string so = gets(*ad, "subtractOrder", "reverse");
        if (so != "reverse" && so != "same") return c.fail("additive.subtractOrder must be reverse|same");
        ac.subtractReverse = so == "reverse";
    } else if (v.engine == EngineType::Additive) return c.fail("engine 'additive' requires an \"additive\" block");

    if (auto* mk = j.get("markov")) {
        auto& m = v.markov;
        if (!mk->isObject()) return c.fail("markov: an object");
        m.order = geti(*mk, "order", 2);
        m.rhythmOrder = geti(*mk, "rhythmOrder", 1);
        if (m.order < 1 || m.order > 2 || m.rhythmOrder < 1 || m.rhythmOrder > 2) return c.fail("markov.order / rhythmOrder: 1 or 2");
        m.length = geti(*mk, "length", 16);
        if (m.length < 1 || m.length > kMaxSteps) return c.fail("markov.length: 1–" + std::to_string(kMaxSteps) + " events");
        m.changePermille = clampv(permille(getd(*mk, "change", 1.0)), 0, 1000);
        m.noveltyPermille = clampv(permille(getd(*mk, "novelty", 0.0)), 0, 1000);
        if (auto* f = mk->get("from")) {
            if (!f->isString() || f->asString().empty()) return c.fail("markov.from: a voice id");
            m.learnFromId = f->asString();
        }
        if (auto* li = mk->get("listen")) m.listen = li->asBool(true);
        if (auto* mo = mk->get("model")) {
            // What a voice had learned, as Save writes it: { "pitch": [[context, [[state, count], …]], …],
            // "rhythm": […], "learned": n }. Taken instead of the written phrases.
            auto table = [&](const Json* t, MarkovTable& out) {
                if (!t) return true;
                if (!t->isArray()) return c.fail("markov.model: tables are lists of [context, [[state, count], …]]");
                for (const auto& row : t->items()) {
                    if (!row.isArray() || row.size() != 2 || !row[1].isArray()) return c.fail("markov.model: a row is [context, [[state, count], …]]");
                    MarkovRow r;
                    r.ctx = static_cast<uint16_t>(clampv(static_cast<int>(row[0].asInt()), 0, 0xFFFF));
                    for (const auto& sc : row[1].items()) {
                        if (!sc.isArray() || sc.size() != 2) return c.fail("markov.model: counts are [state, count]");
                        const int st = static_cast<int>(sc[0].asInt()), n = clampv(static_cast<int>(sc[1].asInt()), 0, 0xFFFF);
                        if (st < 0 || st >= kMarkovStates) return c.fail("markov.model: a state is 0–31");
                        r.n[static_cast<std::size_t>(st)] = static_cast<uint16_t>(n);
                        r.total += static_cast<uint32_t>(n);
                    }
                    if (!out.rows.push_back(r)) return c.fail("markov.model: at most 256 contexts a table");
                }
                return true;
            };
            if (!mo->isObject() || !table(mo->get("pitch"), m.model.pitch) || !table(mo->get("rhythm"), m.model.rhythm)) return c.fail("markov.model: { pitch, rhythm, learned }");
            m.model.learned = static_cast<uint32_t>(std::max(0, geti(*mo, "learned", 0)));
            m.hasModel = true;
        }
        if (auto* le = mk->get("learn")) {
            // Phrases: { "notes": [degrees, null for a rest], "durations": [steps or note values] }, or MIDI-file
            // material as the loader writes it: { "midi": [pitches, null], "ticks": [lengths], "ppq": n }.
            if (!le->isArray()) return c.fail("markov.learn: a list of phrases");
            for (const auto& ph : le->items()) {
                const Json* no = ph.get("notes");
                const Json* mi = ph.get("midi");
                const Json& ns = no ? *no : (mi ? *mi : Json::null());
                if (!ns.isArray() || ns.size() == 0) return c.fail("markov.learn: each phrase has \"notes\" (scale degrees, null a rest) or \"midi\"");
                const Json* du = ph.get(mi ? "ticks" : "durations");
                if (du && (!du->isArray() || du->size() != ns.size())) return c.fail(mi ? "markov.learn.ticks: one per note" : "markov.learn.durations: one per note");
                const int ppq = geti(ph, "ppq", 480);
                if (mi && ppq < 1) return c.fail("markov.learn.ppq: ticks per quarter note");
                for (std::size_t k = 0; k < ns.size(); ++k) {
                    MarkovEvent e;
                    e.start = k == 0;
                    e.midi = mi != nullptr;
                    if (ns[k].isNull()) e.rest = true;
                    else if (ns[k].isNumber()) e.pitch = static_cast<int16_t>(clampv(static_cast<int>(ns[k].asInt()), mi ? 0 : -42, mi ? 127 : 42));
                    else if (ns[k].isString()) { int midi; if (!parseNoteName(ns[k].asString(), midi)) return c.fail("markov.learn: bad note name '" + ns[k].asString() + "'"); e.pitch = static_cast<int16_t>(midi); e.midi = true; }
                    else return c.fail("markov.learn: notes are degrees, note names or null");
                    int n = 1;
                    if (du && mi) {
                        const MusicalTime t = static_cast<MusicalTime>((*du)[k].asInt()) * kQuarter / ppq;
                        n = static_cast<int>((t + v.stepLen / 2) / v.stepLen);
                        if (n < 1) n = 1;
                    } else if (du && !stepsOf((*du)[k], n)) return c.fail("markov.learn.durations: steps or note values, whole numbers of steps");
                    e.steps = static_cast<uint8_t>(clampv(n, 1, kMarkovMaxSteps));
                    if (!m.corpus.push_back(e)) return c.fail("markov.learn: at most " + std::to_string(kMarkovCorpus) + " notes and rests in all");
                }
            }
        }
    } else if (v.engine == EngineType::Markov) {
        // no block: an empty model (the voice's own weighted choice until it learns something)
    }

    if (auto* ce = j.get("cellular")) {
        auto& cc = v.cell;
        if (!ce->isObject()) return c.fail("cellular: an object");
        if (auto* k = ce->get("type")) {
            if (k->asString() == "elementary") cc.kind = CellularConfig::Kind::Elementary;
            else if (k->asString() == "life") cc.kind = CellularConfig::Kind::Life;
            else return c.fail("cellular.type: \"elementary\" or \"life\"");
        }
        cc.rule = geti(*ce, "rule", 90);
        if (cc.rule < 0 || cc.rule > 255) return c.fail("cellular.rule: 0–255 (Wolfram's numbering)");
        if (auto* r = ce->get("lifeRule")) {
            // "B3/S23": counts of live neighbours that give birth, and that let a cell survive
            if (!r->isString()) return c.fail("cellular.lifeRule: e.g. \"B3/S23\"");
            const std::string rs = r->asString();
            uint16_t b = 0, sv = 0; uint16_t* cur = nullptr;
            for (char ch : rs) {
                if (ch == 'B' || ch == 'b') cur = &b;
                else if (ch == 'S' || ch == 's') cur = &sv;
                else if (ch >= '0' && ch <= '8' && cur) *cur = static_cast<uint16_t>(*cur | (1u << (ch - '0')));
                else if (ch != '/' && ch != ' ') return c.fail("cellular.lifeRule: e.g. \"B3/S23\"");
            }
            cc.birth = b; cc.survive = sv;
        }
        cc.width = geti(*ce, "width", 16);
        if (cc.width < 1 || cc.width > std::min(64, kMaxSteps)) return c.fail("cellular.width: 1–64 cells");
        cc.rows = geti(*ce, "rows", 8);
        if (cc.rows < 1 || cc.rows > kMaxCellRows) return c.fail("cellular.rows: 1–16");
        cc.every = geti(*ce, "every", 1);
        if (cc.every < 1 || cc.every > 64) return c.fail("cellular.every: 1–64 cycles per generation");
        cc.maxNotes = geti(*ce, "maxNotes", 3);
        if (cc.maxNotes < 1 || cc.maxNotes > kMaxChord) return c.fail("cellular.maxNotes: 1–8");
        if (auto* w = ce->get("wrap")) cc.wrap = w->asBool(true);
        if (auto* r = ce->get("reseed")) cc.reseed = r->asBool(true);
        cc.densityPermille = clampv(permille(getd(*ce, "density", 0.35)), 0, 1000);
        if (auto* st = ce->get("start")) {
            if (st->isString() && st->asString() == "centre") cc.start = CellularConfig::Start::Centre;
            else if (st->isString() && st->asString() == "random") cc.start = CellularConfig::Start::Random;
            else if (st->isString() || st->isArray()) {
                // written: "..x..x.." for one row, or a list of such rows (the first the lowest)
                cc.start = CellularConfig::Start::Written;
                FixedVector<std::string, kMaxCellRows> rows;
                if (st->isString()) rows.push_back(st->asString());
                else for (const auto& x : st->items()) { if (!x.isString() || !rows.push_back(x.asString())) return c.fail("cellular.start: up to 16 rows of x and ."); }
                for (std::size_t r = 0; r < rows.size(); ++r) {
                    uint64_t bits = 0;
                    if (rows[r].size() > 64) return c.fail("cellular.start: at most 64 cells a row");
                    for (std::size_t i = 0; i < rows[r].size(); ++i) {
                        const char ch = rows[r][i];
                        if (ch == 'x' || ch == 'X' || ch == '1') bits |= 1ull << i;
                        else if (ch != '.' && ch != '-' && ch != '0') return c.fail("cellular.start: cells are x (alive) or . (dead)");
                    }
                    cc.written[r] = bits;
                }
            } else return c.fail("cellular.start: \"centre\", \"random\", or rows of x and .");
        }
        if (auto* d = ce->get("degrees")) {
            if (!d->isArray() || d->size() == 0 || d->size() > kMaxCellRows) return c.fail("cellular.degrees: 1–16 scale degrees");
            for (const auto& x : d->items()) cc.degrees.push_back(static_cast<int16_t>(clampv(static_cast<int>(x.asInt()), -42, 42)));
        }
    }

    if (auto* mo = j.get("motif")) {
        auto& mc = v.motif;
        FixedVector<uint16_t, kMaxMotif> durs;
        if (auto* du = mo->get("durations")) for (const auto& x : du->items()) {
            int n; if (!stepsOf(x, n) || n < 1 || n > kMaxMotifDur) return c.fail("motif.durations: steps or note values, whole numbers of steps (1–64)");
            if (!durs.full()) durs.push_back(static_cast<uint16_t>(n));
            if (!mc.durations.full()) mc.durations.push_back(static_cast<uint16_t>(n));
        }
        // One motif: notes (+ durations). Several: "motifs": [ { "notes": …, "durations": … }, … ].
        auto readNotes = [&](const Json* ns, const FixedVector<uint16_t, kMaxMotif>& ds, MotifSeq& out) {
            if (!ns->isArray() || ns->size() == 0 || ns->size() > static_cast<std::size_t>(kMaxMotif)) return c.fail("motif.notes: a list of 1–48 scale degrees (null for a rest)");
            std::size_t i = 0;
            for (const auto& x : ns->items()) {
                MotifNote n;
                if (x.isNull()) n.rest = true;
                else if (x.isNumber()) n.degree = static_cast<int16_t>(clampv(static_cast<int>(x.asInt()), -63, 63));
                else return c.fail("motif.notes: scale degrees (whole numbers) or null");
                n.dur = ds.empty() ? 1 : ds[i % ds.size()];
                out.push_back(n);
                ++i;
            }
            if (motifNotes(out) == 0) return c.fail("motif.notes: at least one note");
            return true;
        };
        if (auto* ns = mo->get("notes")) { MotifSeq m; if (!readNotes(ns, durs, m)) return false; mc.motifs.push_back(m); }
        if (auto* ms = mo->get("motifs")) {
            if (!mc.motifs.empty()) return c.fail("motif: give notes or motifs, not both");
            if (!ms->isArray() || ms->size() == 0 || ms->size() > static_cast<std::size_t>(kMaxMotifs)) return c.fail("motif.motifs: 1–4 motifs, each { \"notes\": […], \"durations\": […] }");
            for (const auto& o : ms->items()) {
                FixedVector<uint16_t, kMaxMotif> ds = durs;
                if (auto* du = o.get("durations")) {
                    ds.clear();
                    for (const auto& x : du->items()) { int n; if (!stepsOf(x, n) || n < 1 || n > kMaxMotifDur) return c.fail("motif.motifs.durations: steps or note values (1–64 steps)"); if (!ds.full()) ds.push_back(static_cast<uint16_t>(n)); }
                }
                auto* ns = o.get("notes");
                if (!ns) return c.fail("motif.motifs: each needs notes");
                MotifSeq m; if (!readNotes(ns, ds, m)) return false; mc.motifs.push_back(m);
            }
        }
        mc.generate = clampv(geti(*mo, "generate", 5), 1, kMaxMotif);
        mc.generateCount = clampv(geti(*mo, "count", 1), 1, kMaxMotifs);
        if (auto* fh = mo->get("finalHold")) { int n; if (!stepsOf(*fh, n) || n > kMaxMotifDur) return c.fail("motif.finalHold: steps or a note value (at most 64 steps)"); mc.finalSteps = n; }
        if (auto* in = mo->get("intro")) {
            int n = 0;
            if (!(in->isNumber() && in->asInt() == 0) && !stepsOf(*in, n)) return c.fail("motif.intro: steps or a note value, e.g. \"12/4\" for four bars of 3/4");
            mc.introSteps = n;
        }
        if (auto* fo = mo->get("form")) {
            // "A A B B A' A'": letters name motifs, a prime a varied restatement
            if (!fo->isString()) return c.fail("motif.form: a string such as \"A A B B A' A'\"");
            const std::string f = fo->asString();
            const int nm = mc.motifs.empty() ? mc.generateCount : static_cast<int>(mc.motifs.size());
            for (std::size_t i = 0; i < f.size();) {
                const char ch = f[i];
                if (ch == ' ' || ch == ',') { ++i; continue; }
                if (ch < 'A' || ch > 'D' || ch - 'A' >= nm) return c.fail("motif.form: letters A–D, one per motif given (or generated with count)");
                MotifFormItem it; it.motif = static_cast<int8_t>(ch - 'A'); ++i;
                if (i < f.size() && f[i] == '\'') { it.varied = true; ++i; }
                else if (f.compare(i, 3, "\u2032") == 0) { it.varied = true; i += 3; }
                if (mc.form.full()) return c.fail("motif.form: at most 32 statements");
                mc.form.push_back(it);
            }
            if (mc.form.empty()) return c.fail("motif.form: at least one statement");
        }
        if (auto* tx = mo->get("textures")) {
            if (!tx->isArray() || tx->size() == 0 || tx->size() > 8) return c.fail("motif.textures: 1–8 scorings, each { \"chord\": [degrees], \"velocity\": 1–127 }");
            for (const auto& o : tx->items()) {
                MotifTexture t;
                if (auto* ch = o.get("chord")) {
                    if (!ch->isArray() || ch->size() > 8) return c.fail("motif.textures.chord: up to 8 scale degrees relative to the line (0 the line)");
                    for (const auto& x : ch->items()) t.chord.push_back(static_cast<int16_t>(clampv(static_cast<int>(x.asInt()), -42, 42)));
                }
                if (o.get("velocity")) t.velocity = clampv(geti(o, "velocity", 64), 1, 127);
                mc.textures.push_back(t);
            }
            v.mono = false;
        }
        if (auto* w = mo->get("weights")) {
            if (!w->isObject()) return c.fail("motif.weights: an object such as { \"transposition\": 3, \"fragmentation\": 1 }");
            mc.weights.fill(0);                                // only the developments named
            for (const auto& [k, x] : w->members()) {
                MotifOp op;
                if (!parseMotifOp(k, op)) return c.fail("motif.weights: repetition|transposition|augmentation|diminution|extension|fragmentation|ornamentation|inversion|modal|reharmonization");
                mc.weights[static_cast<std::size_t>(op)] = static_cast<uint16_t>(clampv(static_cast<int>(x.asInt()), 0, 100));
            }
        }
        if (auto* ms = mo->get("modes")) {                    // modal reinterpretation: scales on the same tonic
            if (!ms->isArray() || ms->size() > 8) return c.fail("motif.modes: up to 8 scale names");
            for (const auto& x : ms->items()) {
                const int idx = x.isString() ? ScaleLibrary::builtin().indexOf(x.asString()) : -1;
                if (idx < 0) return c.fail("motif.modes: unknown scale");
                mc.modes.push_back(static_cast<int16_t>(idx));
            }
        }
        if (auto* rd = mo->get("readings")) {                 // reharmonization: which chord members a note may be
            if (!rd->isArray()) return c.fail("motif.readings: a list of root, third, fifth");
            mc.readings = 0;
            for (const auto& x : rd->items()) {
                const std::string s2 = x.isString() ? x.asString() : "";
                if (s2 == "root") mc.readings |= 1; else if (s2 == "third") mc.readings |= 2; else if (s2 == "fifth") mc.readings |= 4;
                else return c.fail("motif.readings: root, third or fifth");
            }
            if (!mc.readings) return c.fail("motif.readings: at least one");
        }
        mc.consonant = getb(*mo, "consonant", false);
        mc.developPermille = clampv(permille(getd(*mo, "develop", 0.6)), 0, 1000);
        mc.driftPermille = clampv(permille(getd(*mo, "drift", 0.0)), 0, 1000);
        mc.returnEvery = clampv(geti(*mo, "returnEvery", 0), 0, 1000);
        mc.locked = getb(*mo, "locked", false);
        mc.transposeMax = clampv(geti(*mo, "transpose", 3), 0, 7);
        if (auto* si = mo->get("silence")) {
            int lo = 0, hi = 0;
            auto steps0 = [&](const Json& x, int& o) { if (x.isNumber() && x.asInt() == 0) { o = 0; return true; } return stepsOf(x, o); };
            if (si->isArray() && si->size() == 2) { if (!steps0((*si)[0], lo) || !steps0((*si)[1], hi)) return c.fail("motif.silence: steps or note values"); }
            else if (!steps0(*si, lo)) return c.fail("motif.silence: steps, a note value, or [shortest, longest]");
            else hi = lo;
            if (lo < 0 || hi < lo || hi > 256) return c.fail("motif.silence: 0–256 steps, shortest first");
            mc.restMin = lo; mc.restMax = hi;
        }
        if (auto* re = mo->get("response")) {
            auto* ch = re->get("chord");
            if (!ch || !ch->isArray() || ch->size() == 0 || ch->size() > 8) return c.fail("motif.response.chord: 1–8 scale degrees relative to the phrase's last note");
            for (const auto& x : ch->items()) mc.response.push_back(static_cast<int16_t>(clampv(static_cast<int>(x.asInt()), -42, 42)));
            if (auto* st = re->get("length")) { int n; if (!stepsOf(*st, n) || n < 1) return c.fail("motif.response.length: steps or a note value"); mc.responseSteps = n; }
            mc.responseVelocityPermille = clampv(permille(getd(*re, "velocity", 0.7)), 10, 2000);
            const std::string fr = gets(*re, "from", "last");
            if (fr != "last" && fr != "tonic") return c.fail("motif.response.from must be last|tonic");
            mc.responseFromTonic = fr == "tonic";
            v.mono = false;
        }
    } else if (v.engine == EngineType::Motif) return c.fail("engine 'motif' requires a \"motif\" block");

    if (auto* cn = j.get("canon")) {
        auto& cc = v.canon;
        cc.sourceId = gets(*cn, "source", "");
        if (cc.sourceId.empty()) return c.fail("canon.source is required");
        std::string mode = gets(*cn, "mode", "events");
        if (mode == "events") cc.mode = CanonConfig::Mode::Events;
        else if (mode == "pattern") cc.mode = CanonConfig::Mode::Pattern;
        else return c.fail("canon.mode must be events|pattern");
        if (!spanOf(*cn, "delay", cc.delay) || cc.delay < 0) return c.fail("canon.delay: a note value or \"n bars\" / \"n beats\"");
        cc.eventOffset = clampv(geti(*cn, "eventOffset", 0), 0, 63);
        cc.transpose = clampv(geti(*cn, "transpose", 0), -48, 48) + 12 * clampv(geti(*cn, "octave", 0), -4, 4);
        cc.interval = clampv(geti(*cn, "interval", 0), -28, 28);
        std::string inv = gets(*cn, "inversion", "none");
        if (inv == "none") cc.inversion = CanonConfig::Inversion::None;
        else if (inv == "chromatic") cc.inversion = CanonConfig::Inversion::Chromatic;
        else if (inv == "diatonic") cc.inversion = CanonConfig::Inversion::Diatonic;
        else return c.fail("canon.inversion must be none|chromatic|diatonic");
        if (auto* ax = cn->get("axis")) { int m; if (!readNote(*ax, m)) return c.fail("bad canon.axis"); cc.axis = m; }
        cc.retrograde = getb(*cn, "retrograde", false);
        if (auto* sc2 = cn->get("scale")) {
            if (!sc2->isArray() || sc2->size() != 2 || (*sc2)[0].asInt() <= 0 || (*sc2)[1].asInt() <= 0 || (*sc2)[0].asInt() > 16 || (*sc2)[1].asInt() > 16)
                return c.fail("canon.scale must be [num, den], each 1 … 16, e.g. [2, 1] for augmentation");
            cc.scaleNum = (*sc2)[0].asInt(); cc.scaleDen = (*sc2)[1].asInt();
        }
        if (cc.mode == CanonConfig::Mode::Events && (cc.retrograde || cc.scaleNum != cc.scaleDen))
            return c.fail("retrograde and rhythmic scaling need the whole source phrase: use \"mode\": \"pattern\"");
        if (cc.mode == CanonConfig::Mode::Pattern && cc.eventOffset) return c.fail("eventOffset applies to events mode");
        cc.probPermille = clampv(permille(getd(*cn, "probability", 1.0)), 0, 1000);
        if (auto* pa = cn->get("partial")) {
            if (!pa->isString()) return c.fail("canon.partial is a string such as \"xx.x\" over source events");
            for (char ch : pa->asString()) if (!cc.partial.full()) cc.partial.push_back(ch == 'x' || ch == 'X' ? 1 : 0);
        }
        std::string tm = gets(*cn, "timing", "performed");
        if (tm != "logical" && tm != "performed") return c.fail("canon.timing must be logical|performed");
        cc.followPerformed = tm == "performed";
        std::string rg = gets(*cn, "register", "keep");
        if (rg == "keep") cc.range = CanonConfig::Range::Keep;
        else if (rg == "fold") cc.range = CanonConfig::Range::Fold;
        else if (rg == "rest") cc.range = CanonConfig::Range::Rest;
        else return c.fail("canon.register must be keep|fold|rest");
        cc.live = gets(*cn, "follow", "live") != "snapshot";
    } else if (v.engine == EngineType::Canon) return c.fail("engine 'canon' requires a \"canon\" block");

    if (auto* cp = j.get("counterpoint")) {
        auto& cc = v.cp;
        cc.nSources = 0;
        auto addSource = [&](const Json& x) {
            if (!x.isString() || x.asString().empty()) return false;
            if (cc.nSources >= kMaxCpSources) return false;
            cc.sourceIds[static_cast<std::size_t>(cc.nSources++)] = x.asString();
            return true;
        };
        if (auto* s1 = cp->get("source")) { if (!addSource(*s1)) return c.fail("counterpoint.source must be a voice id"); }
        if (auto* ss = cp->get("sources")) {
            if (!ss->isArray()) return c.fail("counterpoint.sources must be a list of voice ids");
            for (const auto& x : ss->items()) if (!addSource(x)) return c.fail("counterpoint.sources: up to 4 voice ids");
        }
        if (cc.nSources == 0) return c.fail("counterpoint needs a \"source\" (or \"sources\")");
        std::string rh = gets(*cp, "rhythm", "against");
        if (rh == "against") cc.rhythm = CounterpointConfig::Rhythm::Against;
        else if (rh == "own") cc.rhythm = CounterpointConfig::Rhythm::Own;
        else return c.fail("counterpoint.rhythm must be against|own");
        cc.ratio = geti(*cp, "ratio", 1);
        if (cc.ratio < 1 || cc.ratio > 4) return c.fail("counterpoint.ratio must be 1 … 4 notes per source note");
        std::string st = gets(*cp, "strictness", "moderate");
        if (!parseStrictness(st.c_str(), cc.rules.strictness)) return c.fail("counterpoint.strictness must be strict|moderate|loose|free");
        if (auto* po = cp->get("position")) {
            std::string ps = po->isString() ? po->asString() : "";
            if (ps == "above") cc.rules.position = 1;
            else if (ps == "below") cc.rules.position = -1;
            else if (ps == "either") cc.rules.position = 0;
            else if (ps != "auto") return c.fail("counterpoint.position must be auto|above|below|either");
            cc.positionGiven = ps != "auto";
        }
        cc.rules.maxLeap = geti(*cp, "maxLeap", 12);
        if (cc.rules.maxLeap < 1 || cc.rules.maxLeap > 24) return c.fail("counterpoint.maxLeap must be 1 … 24 semitones");
        cc.rules.maxSpacing = clampv(geti(*cp, "spacing", 19), 1, 48);
        if (auto* ct = cp->get("chordTones")) {
            if (!ct->isNumber() || ct->asDouble() < 0) return c.fail("counterpoint.chordTones: a weight ≥ 0 (1 = no preference)");
            cc.rules.chordTonePermille = clampv(permille(ct->asDouble()), 0, 100000);
            cc.chordTonesGiven = true;
        }
        const double ch = getd(*cp, "choice", 0.7);
        if (ch < 0 || ch > 1) return c.fail("counterpoint.choice must be 0 (always the best note) … 1 (weighted choice)");
        cc.rules.choicePermille = permille(ch);
        std::string du = gets(*cp, "duration", "source");
        if (du != "source" && du != "gate") return c.fail("counterpoint.duration must be source|gate");
        cc.durationSource = du == "source";
        std::string ti = gets(*cp, "timing", "performed");
        if (ti != "performed" && ti != "logical") return c.fail("counterpoint.timing must be performed|logical");
        cc.followPerformed = ti == "performed";
        std::string op = gets(*cp, "opening", "composition");
        if (op == "composition") cc.opening = CounterpointConfig::Opening::Composition;
        else if (op == "cycle") cc.opening = CounterpointConfig::Opening::Cycle;
        else if (op == "none") cc.opening = CounterpointConfig::Opening::None;
        else return c.fail("counterpoint.opening must be composition|cycle|none");
        cc.velocityPermille = clampv(permille(getd(*cp, "velocity", 1.0)), 0, 4000);
    } else if (v.engine == EngineType::Counterpoint) return c.fail("engine 'counterpoint' requires a \"counterpoint\" block");

    if (auto* ph = j.get("phasing")) {
        auto& pc = v.phasing;
        std::string mode = gets(*ph, "mode", "continuous");
        if (mode == "continuous") pc.mode = PhasingConfig::Mode::Continuous;
        else if (mode == "discrete") pc.mode = PhasingConfig::Mode::Discrete;
        else return c.fail("phasing.mode must be continuous|discrete");
        pc.offsetSteps = geti(*ph, "offset", 0);
        if (auto* sh = ph->get("shift")) {
            if (sh->isNumber()) pc.shift = v.stepLen * sh->asInt();
            else if (!spanOf(*ph, "shift", pc.shift)) return c.fail("phasing.shift: steps, a note value or \"n beats\"");
            if (pc.shift <= 0) return c.fail("phasing.shift must be positive (use direction to go behind)");
        }
        std::string dir = gets(*ph, "direction", "ahead");
        if (dir != "ahead" && dir != "behind") return c.fail("phasing.direction must be ahead|behind");
        pc.direction = dir == "ahead" ? 1 : -1;
        if (!spanOf(*ph, "transition", pc.transition) || !spanOf(*ph, "hold", pc.hold) || !spanOf(*ph, "start", pc.start))
            return c.fail("phasing times are note values or \"n bars\" / \"n beats\"");
        pc.transitions = clampv(geti(*ph, "transitions", 1), 1, 100000);
        std::string curve = gets(*ph, "curve", "linear");
        if (curve != "linear" && curve != "smooth") return c.fail("phasing.curve must be linear|smooth");
        pc.smooth = curve == "smooth";
        pc.manual = getb(*ph, "manual", false);
        std::string after = gets(*ph, "after", "stabilize");
        using A = PhasingConfig::After;
        if (after == "stabilize") pc.after = A::Stabilize;
        else if (after == "continue") pc.after = A::Continue;
        else if (after == "return") pc.after = A::Return;
        else if (after == "cycle") pc.after = A::Cycle;
        else return c.fail("phasing.after must be stabilize|continue|return|cycle");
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
                else if (q == "chord") tc.followChord = true;   // the harmony's current chord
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
        std::string ord = gets(*t, "order", "cycle");
        if (ord != "cycle" && ord != "random") return c.fail("tintinnabuli.order must be cycle|random");
        if (ord == "random" && !tc.extended) return c.fail("order \"random\" requires \"extended\": true");
        tc.randomOrder = ord == "random";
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

bool parseHarmony(const Json& h, SceneConfig& sc, std::string* err);
bool parseModulation(const Json* m, const Json* macros, SceneConfig& sc, std::string* err);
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
    sc.beatUnit = geti(j, "beatUnit", 4) == 8 ? 8 : 4;
    if (auto* t = j.get("tonic")) { if (!t->isString() || !parsePitchClass(t->asString(), sc.tonic)) { if (err) *err = "bad tonic"; return false; } }
    sc.scale = gets(j, "scale", "major");
    {
        std::string k = std::to_string(sc.tonic) + "/" + sc.scale + "/";
        if (auto* hm = j.get("harmony")) k += hm->dump();
        if (auto* cf = j.get("chordFollow")) k += cf->dump();
        sc.keyHash = fnv1a64(k);
    }
    if (auto* cf = j.get("chordFollow")) {
        int f;
        if (!parseFollow(*cf, f, false)) { if (err) *err = "scene chordFollow must be root|tones|key|fixed"; return false; }
        sc.chordFollow = static_cast<int8_t>(f);
    }
    if (!ScaleLibrary::builtin().find(sc.scale)) { if (err) *err = "unknown scale '" + sc.scale + "'"; return false; }
    if (auto* ports = j.get("ports")) {
        for (std::size_t i = 0; i < ports->size() && i < kMaxPortsMidi; ++i)
            if (!parseOverlapPolicy(gets((*ports)[i], "overlap", "retrigger"), sc.overlap[i])) { if (err) *err = "overlap must be retrigger|merge|steal"; return false; }
    }
    if (auto* g = j.get("gravity")) {                        // Harmonic Gravity (docs/SATIE.md)
        int amount = -1, anchor = -1, apc = -1, pull = -1, stable = -1;
        std::string m;
        if (!parseGravity(*g, amount, anchor, apc, pull, stable, m)) { if (err) *err = "gravity: " + m; return false; }
        if (stable >= 0) sc.gravity.stableMask = static_cast<uint16_t>(stable);
        GravityConfig& gc = sc.gravity;
        gc.amountPermille = amount;
        if (anchor >= 0) { gc.anchor = static_cast<uint8_t>(anchor); gc.anchorPc = static_cast<int8_t>(apc); }
        if (pull >= 0) gc.pullPermille = pull;
        if (g->isObject() && g->get("harmony")) gc.harmonyPermille = clampv(permille(getd(*g, "harmony", 0.0)), 0, 1000);
    }
    if (auto* ch = j.get("chromaticism")) {                  // contextual chromaticism: scene-wide amount and tension budget
        if (ch->isNumber()) sc.chromatic.amountPermille = clampv(permille(ch->asDouble()), 0, 1000);
        else if (ch->isObject()) {
            sc.chromatic.amountPermille = clampv(permille(getd(*ch, "amount", 0.0)), 0, 1000);
            if (auto* b = ch->get("budget")) sc.chromatic.budgetPermille = clampv(permille(b->asDouble()), 0, 1000);
        } else { if (err) *err = "chromaticism: 0 … 1 or { amount, budget }"; return false; }
    }
    if (auto* h = j.get("harmony")) { if (!parseHarmony(*h, sc, err)) return false; }
    if (!parseModulation(j.get("modulation"), j.get("macros"), sc, err)) return false;
    if (auto* fo = j.get("form")) {                          // long-form development (docs/FORM.md)
        auto fail = [&](const std::string& m) { if (err) *err = "form: " + m; return false; };
        const Json* secs = fo->isArray() ? fo : fo->get("sections");
        if (!secs || !secs->isArray() || secs->size() == 0) return fail("a list of sections, or { \"sections\": [...], \"end\": \"loop\" | \"hold\" | \"stop\" }");
        if (fo->isObject()) {
            const std::string end = gets(*fo, "end", "loop");
            if (end == "loop") sc.form.end = FormConfig::End::Loop;
            else if (end == "hold") sc.form.end = FormConfig::End::Hold;
            else if (end == "stop") sc.form.end = FormConfig::End::Stop;
            else return fail("end: loop | hold | stop");
        }
        for (const auto& x : secs->items()) {
            if (!x.isObject()) return fail("each section is an object");
            FormSection s;
            s.name = gets(x, "name", std::to_string(sc.form.sections.size() + 1));
            s.bars = geti(x, "bars", 8);
            if (s.bars < 1 || s.bars > 4096) return fail("section '" + s.name + "': bars 1–4096");
            if (auto* r = x.get("ramp")) {
                if (!r->isNumber() || r->asInt() < 0) return fail("section '" + s.name + "': ramp is a number of bars (0: at once)");
                s.rampBars = static_cast<int>(r->asInt());
            }
            if (auto* m = x.get("macros")) {
                if (!m->isObject()) return fail("section '" + s.name + "': macros is an object, e.g. { \"density\": 0.3 }");
                for (const auto& [name, val] : m->members()) {
                    const int k = macroIndex(name);
                    if (k < 0) return fail("section '" + s.name + "': unknown macro '" + name + "'");
                    if (!val.isNumber()) return fail("section '" + s.name + "': macro " + name + ": 0 … 1");
                    s.macros[static_cast<std::size_t>(k)] = static_cast<int16_t>(clampv(permille(val.asDouble()), 0, 1000));
                }
            }
            auto ids = [&](const char* key, std::vector<std::string>& out) {
                const Json* a = x.get(key);
                if (!a) return true;
                if (a->isString()) { out.push_back(a->asString()); return true; }
                if (!a->isArray()) return false;
                for (const auto& y : a->items()) { if (!y.isString()) return false; out.push_back(y.asString()); }
                return true;
            };
            if (!ids("mute", s.muteIds) || !ids("unmute", s.unmuteIds)) return fail("section '" + s.name + "': mute / unmute: voice ids");
            if (auto* k = x.get("key")) {
                if (!k->isObject()) return fail("section '" + s.name + "': key is { \"tonic\": \"F\", \"scale\": \"lydian\" }");
                int pc = sc.tonic;
                if (auto* t = k->get("tonic")) { if (!t->isString() || !parsePitchClass(t->asString(), pc)) return fail("section '" + s.name + "': bad tonic"); }
                const int si = ScaleLibrary::builtin().indexOf(gets(*k, "scale", sc.scale));
                if (si < 0) return fail("section '" + s.name + "': unknown scale");
                s.tonic = pc; s.scale = si;
            }
            sc.form.sections.push_back(std::move(s));
        }
    }
    if (auto* au = j.get("automation")) {                    // macro lanes that loop (docs/AUTOMATION.md)
        auto fail = [&](const std::string& m) { if (err) *err = "automation: " + m; return false; };
        if (!au->isArray()) return fail("a list of lanes: { \"macro\": \"density\", \"bars\": 4, \"points\": [[0, 0.3], [2, 0.8]] }");
        const MusicalTime barLen = sc.barTime();
        uint16_t seen = 0;
        for (const auto& x : au->items()) {
            if (!x.isObject()) return fail("each lane is an object");
            AutomationLaneConfig l;
            const std::string name = gets(x, "macro", "");
            l.macro = macroIndex(name);
            if (l.macro < 0) return fail("unknown macro '" + name + "'");
            if ((seen >> l.macro) & 1u) return fail("one lane per macro ('" + name + "' twice)");
            seen = static_cast<uint16_t>(seen | (1u << l.macro));
            l.bars = geti(x, "bars", 4);
            if (l.bars < 1 || l.bars > 256) return fail(name + ": bars 1–256");
            const Json* ps = x.get("points");
            if (!ps || !ps->isArray() || ps->size() == 0) return fail(name + ": points [[bar, value], …] (bars from the loop's start, from 0)");
            for (const auto& p : ps->items()) {
                if (!p.isArray() || p.size() != 2 || !p[0].isNumber() || !p[1].isNumber()) return fail(name + ": each point is [bar, value]");
                const double b = p[0].asDouble();
                if (b < 0 || b >= l.bars) return fail(name + ": a point's bar is from 0 to less than bars");
                l.points.push_back({static_cast<MusicalTime>(b * static_cast<double>(barLen) + 0.5), static_cast<int16_t>(clampv(permille(p[1].asDouble()), 0, 1000))});
            }
            if (l.points.size() > static_cast<std::size_t>(kAutoPoints)) return fail(name + ": at most 256 points");
            std::stable_sort(l.points.begin(), l.points.end(), [](const AutoPoint& a, const AutoPoint& b) { return a.at < b.at; });
            if (l.points.front().at > 0) {                   // before the first point: where the loop left off
                if (l.points.size() == static_cast<std::size_t>(kAutoPoints)) return fail(name + ": at most 255 points when none is at 0");
                l.points.insert(l.points.begin(), AutoPoint{0, l.points.back().value});
            }
            sc.automation.push_back(std::move(l));
        }
    }
    if (auto* cl = j.get("cc")) {                            // controller output (Phase 5)
        auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
        if (!cl->isArray()) return fail("cc is a list of controller lanes");
        for (const auto& x : cl->items()) {
            CcLaneConfig l;
            const std::string type = gets(x, "type", "cc");
            const bool hiRes = getb(x, "hiRes", false);
            if (type == "cc") l.kind = hiRes ? CcKind::Control14 : CcKind::Control;
            else if (type == "pitchbend") l.kind = CcKind::PitchBend;
            else if (type == "pressure") l.kind = CcKind::Pressure;
            else return fail("cc.type is cc, pitchbend or pressure");
            if (l.kind == CcKind::Control || l.kind == CcKind::Control14) {
                l.cc = geti(x, "cc", -1);
                if (l.cc < 0 || l.cc > 119) return fail("cc: controller numbers are 0 … 119 (120 … 127 are channel mode messages)");
                if (l.kind == CcKind::Control14 && l.cc > 31) return fail("cc: 14-bit controllers are 0 … 31 (the fine part is cc + 32)");
            }
            const std::string from = gets(x, "from", "");
            int src = -1;
            for (std::size_t k = 0; k < sc.mod.sources.size(); ++k) if (sc.mod.sources[k].id == from) src = static_cast<int>(k);
            if (src >= 0) l.source = static_cast<int8_t>(src);
            else if (int mk = macroIndex(from); mk >= 0) l.source = static_cast<int8_t>(-1 - mk);
            else return fail("cc lane from unknown source '" + from + "' (a modulation source or a macro)");
            l.voiceId = gets(x, "voice", "");
            l.port = static_cast<uint8_t>(clampv(geti(x, "port", 0), 0, kMaxPortsMidi - 1));
            l.channel = static_cast<uint8_t>(clampv(geti(x, "channel", 1), 1, 16) - 1);
            const int top = (l.kind == CcKind::Control14 || l.kind == CcKind::PitchBend) ? 16383 : 127;
            l.lo = 0; l.hi = top;
            if (auto* r = x.get("range")) {
                if (!r->isArray() || r->size() != 2) return fail("cc.range is [low, high]");
                l.lo = static_cast<int>((*r)[0].asInt()); l.hi = static_cast<int>((*r)[1].asInt());
                if (l.lo < 0 || l.hi < 0 || l.lo > top || l.hi > top) return fail("cc.range: 0 … " + std::to_string(top));
            }
            l.rateHz = geti(x, "rate", 30);
            if (l.rateHz < 1 || l.rateHz > 200) return fail("cc.rate: 1 … 200 values a second");
            sc.cc.push_back(l);
        }
        sc.ccPortRate = clampv(geti(j, "ccRate", 500), 10, 1000);
    }
    if (auto* in = j.get("input")) {                         // live MIDI input (Phase 5b)
        auto fail = [&](const std::string& m) { if (err) *err = "input: " + m; return false; };
        if (!in->isObject()) return fail("must be an object");
        InputConfig& ic = sc.input;
        if (auto* h = in->get("harmony")) {
            if (!h->isObject()) return fail("harmony must be an object");
            InputHarmonyConfig& ih = ic.harmony;
            ih.active = getb(*h, "active", true);
            const std::string m = gets(*h, "mode", "chord");
            if (m == "chord") ih.mode = InputHarmonyConfig::Mode::Chord;
            else if (m == "key") ih.mode = InputHarmonyConfig::Mode::Key;
            else return fail("harmony.mode must be chord|key");
            if (!readInputChannel(*h, "channel", ih.channel)) return fail("harmony.channel: 1 … 16 or \"any\"");
            if (!readInputPort(*h, ih.port)) return fail("harmony.port: a port number or \"any\"");
            if (!readNoteRange(*h, ih.low, ih.high)) return fail("harmony.range is [low, high]");
            if (!readQuantize(gets(*h, "quantize", "bar"), ih.quantize)) return fail("harmony.quantize must be now|beat|bar|chord|phrase");
            ih.gatherMs = clampv(geti(*h, "gather", 40), 0, 500);
            ih.holdTimeline = getb(*h, "holdTimeline", true);
            ih.detectScale = getb(*h, "detectScale", true);
        }
        if (auto* cl = in->get("cc")) {
            if (!cl->isArray()) return fail("cc is a list of bindings");
            for (const auto& x : cl->items()) {
                CcBindingConfig b;
                b.cc = geti(x, "cc", -1);
                if (b.cc < 0 || b.cc > 119) return fail("cc: controller numbers are 0 … 119");
                if (!readInputChannel(x, "channel", b.channel)) return fail("cc.channel: 1 … 16 or \"any\"");
                if (!readInputPort(x, b.port)) return fail("cc.port: a port number or \"any\"");
                const std::string to = gets(x, "to", "");
                double lo = 0, hi = 1;
                if (int mk = macroIndex(to); mk >= 0) { b.target = InputTarget::Macro; b.macro = static_cast<int8_t>(mk); }
                else if (to == "harmonyTension") b.target = InputTarget::HarmonyTension;
                else if (to == "harmonyRate") b.target = InputTarget::HarmonyRate;
                else if (to == "turingKnob") { b.target = InputTarget::TuringKnob; b.voiceId = gets(x, "voice", ""); lo = -1; }
                else if (to == "hold") b.target = InputTarget::Hold;
                else if (to == "gravity") b.target = InputTarget::Gravity;
                else if (to == "chromaticism") b.target = InputTarget::Chromaticism;
                else return fail("cc.to: a macro name, harmonyTension, harmonyRate, gravity, turingKnob or hold");
                if (auto* r = x.get("range")) {
                    if (!r->isArray() || r->size() != 2 || !(*r)[0].isNumber() || !(*r)[1].isNumber()) return fail("cc.range is [low, high]");
                    lo = (*r)[0].asDouble(); hi = (*r)[1].asDouble();
                }
                const double floor = b.target == InputTarget::TuringKnob ? -1 : 0;
                if (lo < floor || hi < floor || lo > 1 || hi > 1) return fail(b.target == InputTarget::TuringKnob ? "cc.range: −1 … 1" : "cc.range: 0 … 1");
                b.lo = static_cast<int>(lo * 1000 + (lo < 0 ? -0.5 : 0.5)); b.hi = static_cast<int>(hi * 1000 + (hi < 0 ? -0.5 : 0.5));
                b.pickup = getb(x, "pickup", true);
                ic.cc.push_back(b);
            }
        }
        if (auto* nl = in->get("notes")) {
            if (!nl->isArray()) return fail("notes is a list of pads");
            for (const auto& x : nl->items()) {
                NoteTriggerConfig n;
                const Json* nt = x.get("note");
                if (!nt || !readNote(*nt, n.note)) return fail("notes: each pad needs a note (a name or 0 … 127)");
                if (!readInputChannel(x, "channel", n.channel)) return fail("notes.channel: 1 … 16 or \"any\"");
                if (!readInputPort(x, n.port)) return fail("notes.port: a port number or \"any\"");
                const std::string d = gets(x, "do", "");
                if (d == "advance") n.action = InputAction::Advance;
                else if (d == "hold") n.action = InputAction::Hold;
                else if (d == "sustain") n.action = InputAction::Sustain;
                else if (d == "resolve") n.action = InputAction::Resolve;
                else if (d == "mutate") n.action = InputAction::Mutate;
                else if (d == "undo") n.action = InputAction::Undo;
                else if (d == "capture") n.action = InputAction::Capture;
                else return fail("notes.do must be advance|hold|sustain|resolve|mutate|undo|capture");
                n.voiceId = gets(x, "voice", "");
                if ((n.action == InputAction::Mutate || n.action == InputAction::Undo || n.action == InputAction::Capture) && n.voiceId.empty())
                    return fail("notes: \"" + d + "\" needs a voice");
                if (!readQuantize(gets(x, "quantize", "bar"), n.quantize)) return fail("notes.quantize must be now|beat|bar|chord|phrase");
                ic.notes.push_back(n);
            }
        }
    }
    if (auto* d = j.get("delay")) {                          // the delay unit the music is played through
        auto fail = [&](const char* m) { if (err) *err = m; return false; };
        if (!d->isObject()) return fail("delay must be an object");
        DelayConfig& dc = sc.delay;
        dc.active = getb(*d, "active", true);
        const Json* tm = d->get("time");
        if (!tm || !readDelayTime(*tm, sc.bpm, sc.barTime(), dc.time, dc.timeMs10)) return fail("delay.time: a note value such as \"3/16\", or milliseconds");
        dc.feedbackPermille = clampv(permille(getd(*d, "feedback", 0.45)), 0, 990);
        dc.levelPermille = clampv(permille(getd(*d, "level", 0.6)), 0, 1000);
        dc.thresholdPermille = clampv(permille(getd(*d, "threshold", 0.05)), 1, 1000);
        if (auto* vs2 = d->get("voices")) {
            if (!vs2->isArray()) return fail("delay.voices is a list of voice ids");
            for (const auto& x : vs2->items()) dc.voiceIds.push_back(x.asString());
        }
    }
    auto* vs = j.get("voices");
    if (!vs || !vs->isArray() || vs->size() == 0) { if (err) *err = "scene needs a non-empty \"voices\" array"; return false; }
    for (const auto& x : vs->items()) {
        VoiceConfig v;
        // "copyOf": duplicate another voice's settings; keys given here override them.
        // By default the copy shares the original's random streams, so its pattern is identical.
        if (auto* co = x.get("copyOf")) {
            const Json* orig = nullptr;
            for (const auto& y : vs->items()) if (co->isString() && gets(y, "id", "") == co->asString()) orig = &y;
            if (!orig || orig->get("copyOf")) { if (err) *err = "voice '" + gets(x, "id", "") + "': copyOf must name a voice that is not itself a copy"; return false; }
            Json merged = *orig;
            for (const auto& [k, val] : x.members()) if (k != "copyOf" && k != "streams") merged.set(k, val);
            if (!x.get("phasing") && orig->get("phasing")) merged.set("phasing", Json::object());   // phasing is never copied
            if (!parseVoice(merged, sc, v, err)) return false;
            if (!x.get("phasing")) v.phasing = PhasingConfig{};
            if (gets(x, "streams", "shared") == "shared") v.streamId = gets(*orig, "id", "");
        } else if (!parseVoice(x, sc, v, err)) return false;
        if (auto* tk = x.get("take")) {                // a captured take, written into the scene: played from the start
            SceneConfig::Take t; t.voice = static_cast<int>(sc.voices.size());
            const int bars = static_cast<int>(geti(*tk, "bars", 0));
            auto* ns = tk->get("notes");
            if (bars < 1 || bars > 64 || !ns || !ns->isArray() || ns->size() > static_cast<std::size_t>(kMaxTake)) {
                if (err) *err = "voice '" + v.id + "': take needs \"bars\" (1–64) and up to 256 \"notes\"";
                return false;
            }
            t.period = sc.barTime() * bars;
            for (const auto& n : ns->items()) {            // [onset, length, pitch, velocity]; times in ticks (6720 a quarter, fractions allowed)
                if (n.size() != 4) { if (err) { *err = "voice '" + v.id + "': take notes are [onset, length, pitch, velocity] in ticks"; } return false; }
                TakeNote tn;
                tn.on = std::llround(n[0].asDouble() * static_cast<double>(kTick));      // fractions of a tick are kept
                tn.len = std::max<MusicalTime>(1, std::llround(n[1].asDouble() * static_cast<double>(kTick)));
                tn.pitch = static_cast<uint8_t>(clampv(static_cast<int>(n[2].asInt()), 0, 127)); tn.vel = static_cast<uint8_t>(clampv(static_cast<int>(n[3].asInt()), 1, 127));
                if (tn.on < -kQuarter / 8 || tn.on >= t.period) { if (err) { *err = "voice '" + v.id + "': a take note starts outside the take"; } return false; }
                t.notes.push_back(tn);
            }
            for (std::size_t i = 1; i < t.notes.size(); ++i)
                for (std::size_t k = i; k > 0 && t.notes[k - 1].on > t.notes[k].on; --k) std::swap(t.notes[k - 1], t.notes[k]);
            sc.takes.push_back(std::move(t));
        }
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

// The harmonic timeline (spec §8).
// Modulation sources and routes, and the macros (Phase 4).
// A macro's modulator: { "shape": "sine", "period": "4 bars", "depth": 0.5 } (docs/MACRO_MODULATION.md).
bool parseMacroLfo(const Json& lf, MusicalTime bar, MacroMod& mm, std::string& why) {
    if (!lf.isObject()) { why = "must be an object"; return false; }
    const std::string sh = gets(lf, "shape", "sine");
    if (sh == "sine") mm.shape = ModShape::Sine;
    else if (sh == "triangle") mm.shape = ModShape::Triangle;
    else if (sh == "ramp" || sh == "ramp-up") mm.shape = ModShape::RampUp;
    else if (sh == "ramp-down") mm.shape = ModShape::RampDown;
    else if (sh == "square") mm.shape = ModShape::Square;
    else if (sh == "random" || sh == "stepped" || sh == "sample-hold") mm.shape = ModShape::Stepped;
    else if (sh == "smooth") mm.shape = ModShape::Smooth;
    else { why = "shape is sine, triangle, ramp, ramp-down, square, random or smooth"; return false; }
    mm.period = 4 * bar;
    if (auto* pd = lf.get("period")) {
        if (!pd->isString() || !parseSpan(pd->asString(), bar, mm.period) || mm.period <= 0) { why = "period such as \"4 bars\" or \"1/4\""; return false; }
    }
    if (mm.period < kQuarter / 4 || mm.period > 4096 * bar || mm.period % kMacroModUnit != 0) { why = "period 1/16 … 4096 bars"; return false; }
    const double d = getd(lf, "depth", 0.5);
    if (d < -1 || d > 1) { why = "depth is -1 … 1"; return false; }
    mm.depthPermille = permille(d);
    return true;
}

bool parseModulation(const Json* m, const Json* macros, SceneConfig& sc, std::string* err) {
    auto fail = [&](const std::string& what) { if (err) *err = what; return false; };
    ModulationConfig& mc = sc.mod;
    const MusicalTime bar = sc.barTime();
    auto span = [&](const Json& x, MusicalTime& out) { return x.isString() && parseSpan(x.asString(), bar, out); };
    auto readRoute = [&](const Json& r, ModRoute& out, const char* where) {
        if (!r.isObject()) return fail(std::string(where) + ": each route is an object");
        if (!parseParam(gets(r, "to", ""), out.dest))
            return fail(std::string(where) + ": unknown parameter '" + gets(r, "to", "") + "' (density, velocity, gate, swing, humanize, ratchet, "
                        "mutation, turingKnob, pulses, octave, strictness, choice, harmonyTension, harmonyRate)");
        const double d = getd(r, "depth", 0.5);
        if (d < -1 || d > 1) return fail(std::string(where) + ": depth is -1 … 1");
        out.depthPermille = permille(d);
        out.voiceId = gets(r, "voice", "");
        out.unipolar = getb(r, "unipolar", false);
        return true;
    };
    if (m) {
        if (!m->isObject()) return fail("modulation must be an object");
        if (auto* ss = m->get("sources")) {
            if (!ss->isArray()) return fail("modulation.sources must be an array");
            for (const auto& x : ss->items()) {
                ModSource s;
                s.id = gets(x, "id", "");
                if (s.id.empty()) return fail("modulation source without id");
                for (const auto& o : mc.sources) if (o.id == s.id) return fail("duplicate modulation source '" + s.id + "'");
                const std::string where = "modulation source '" + s.id + "'";
                const std::string sh = gets(x, "shape", "sine");
                if (sh == "sine") s.shape = ModShape::Sine;
                else if (sh == "triangle") s.shape = ModShape::Triangle;
                else if (sh == "ramp" || sh == "ramp-up") s.shape = ModShape::RampUp;
                else if (sh == "ramp-down") s.shape = ModShape::RampDown;
                else if (sh == "square") s.shape = ModShape::Square;
                else if (sh == "random" || sh == "stepped" || sh == "sample-hold") s.shape = ModShape::Stepped;
                else if (sh == "smooth") s.shape = ModShape::Smooth;
                else if (sh == "envelope") s.shape = ModShape::Envelope;
                else if (sh == "drawn") s.shape = ModShape::Drawn;
                else return fail(where + ": shape is sine, triangle, ramp, ramp-down, square, random, smooth, envelope or drawn");
                if (s.shape == ModShape::Drawn) {
                    // "points": [[at, value], …]: at a fraction of the period (0 … <1, rising), value −1 … 1
                    auto* pts = x.get("points");
                    if (!pts || !pts->isArray() || pts->size() == 0) return fail(where + ": a drawn shape needs points [[at, value], …]");
                    if (pts->size() > static_cast<std::size_t>(kMaxDrawnPoints)) return fail(where + ": at most 32 points");
                    int last = -1;
                    for (const auto& p : pts->items()) {
                        if (!p.isArray() || p.size() != 2 || !p[0].isNumber() || !p[1].isNumber()) return fail(where + ": each point is [at, value]");
                        const double at = p[0].asDouble(), val = p[1].asDouble();
                        if (at < 0 || at >= 1) return fail(where + ": a point's place is 0 … below 1 (a fraction of the period)");
                        if (val < -1 || val > 1) return fail(where + ": a point's value is -1 … 1");
                        const int a16 = static_cast<int>(at * 65536.0);
                        if (a16 <= last) return fail(where + ": points in order of place, none at the same place");
                        last = a16;
                        s.drawnAt[s.drawnCount] = static_cast<uint16_t>(a16);
                        s.drawnValue[s.drawnCount] = static_cast<int16_t>(permille(val));
                        ++s.drawnCount;
                    }
                }
                if (s.shape != ModShape::Envelope) {
                    if (auto* pd = x.get("period")) { if (!span(*pd, s.period) || s.period <= 0) return fail(where + ": period such as \"4 bars\" or \"1/8\""); }
                    else s.period = 4 * bar;
                    if (s.period < noteValue(1, 16) || s.period > 4096 * bar) return fail(where + ": period 1/16 … 4096 bars");
                    if (auto* ph = x.get("phase")) {
                        if (ph->isNumber()) s.phase = static_cast<MusicalTime>(ph->asDouble() * static_cast<double>(s.period));
                        else if (!span(*ph, s.phase)) return fail(where + ": phase is a fraction of the period or a duration");
                    }
                } else {
                    if (auto* ev = x.get("every")) {
                        s.trigger = EnvTrigger::Period;
                        if (!span(*ev, s.period) || s.period <= 0) return fail(where + ": every is a duration");
                    } else {
                        s.triggerVoiceId = gets(x, "trigger", "");
                        if (s.triggerVoiceId.empty()) return fail(where + ": an envelope needs a trigger voice or \"every\"");
                        const std::string on = gets(x, "on", "notes");
                        if (on == "notes") s.trigger = EnvTrigger::Notes;
                        else if (on == "phrase") s.trigger = EnvTrigger::Phrase;
                        else return fail(where + ": on is notes or phrase");
                    }
                    for (auto [key, dst] : {std::pair<const char*, MusicalTime*>{"attack", &s.attack}, {"hold", &s.hold}, {"decay", &s.decay}})
                        if (auto* d = x.get(key); d && !span(*d, *dst)) return fail(where + ": " + key + " is a duration");
                    if (!x.get("decay")) s.decay = bar;
                }
                mc.sources.push_back(s);
            }
        }
        if (auto* rs = m->get("routes")) {
            if (!rs->isArray()) return fail("modulation.routes must be an array");
            for (const auto& r : rs->items()) {
                ModRoute route;
                const std::string from = gets(r, "from", "");
                int src = -1;
                for (std::size_t k = 0; k < mc.sources.size(); ++k) if (mc.sources[k].id == from) src = static_cast<int>(k);
                if (src >= 0) route.source = static_cast<int8_t>(src);
                else if (int mk = macroIndex(from); mk >= 0) route.source = static_cast<int8_t>(-1 - mk);
                else return fail("modulation route from unknown source '" + from + "'");
                if (!readRoute(r, route, "modulation route")) return false;
                mc.routes.push_back(route);
            }
        }
    }
    if (macros) {
        if (!macros->isObject()) return fail("macros must be an object");
        for (const auto& [name, val] : macros->members()) {
            const int k = macroIndex(name);
            if (k < 0) return fail("unknown macro '" + name + "' (memory, density, complexity, evolution, tension, space, motion)");
            const Json* v = &val;
            if (val.isObject()) {
                v = val.get("value");
                if (auto* ts = val.get("targets")) {
                    if (!ts->isArray()) return fail("macro " + name + ": targets must be an array");
                    mc.macroCustom[static_cast<std::size_t>(k)] = true;
                    for (const auto& t : ts->items()) {
                        ModRoute route; route.source = static_cast<int8_t>(-1 - k);
                        if (!readRoute(t, route, ("macro " + name).c_str())) return false;
                        mc.routes.push_back(route);
                    }
                }
            }
            if (val.isObject()) if (auto* lf = val.get("lfo")) {
                const std::string where = "macro " + name + ".lfo";
                if (!lf->isObject()) return fail(where + " must be an object");
                std::string why;
                if (!parseMacroLfo(*lf, bar, mc.macroMods[static_cast<std::size_t>(k)], why)) return fail(where + ": " + why);
            }
            if (v) {
                if (!v->isNumber() || v->asDouble() < 0 || v->asDouble() > 1) return fail("macro " + name + ": value is 0 … 1");
                mc.macros[static_cast<std::size_t>(k)] = permille(v->asDouble());
            }
        }
    }
    return true;
}

bool parseHarmony(const Json& h, SceneConfig& sc, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = "harmony: " + m; return false; };
    if (!h.isObject()) return fail("must be an object");
    HarmonyConfig& hc = sc.harmony;
    const MusicalTime barLen = sc.barTime();
    const auto& lib = ScaleLibrary::builtin();
    auto span = [&](const Json& x, MusicalTime& out) {
        if (x.isNumber()) { out = barLen * x.asInt(); return out > 0; }
        return x.isString() && parseSpan(x.asString(), barLen, out) && out > 0;
    };
    auto degreeOf = [&](const Json& x, int8_t& out) {    // a pedal: "I" … "VII" or a 1-based degree
        ChordSymbol cs;
        if (x.isNumber()) { if (x.asInt() < 1 || x.asInt() > 12) return false; out = static_cast<int8_t>(x.asInt() - 1); return true; }
        if (!x.isString() || !parseChordSymbol(x.asString(), cs) || cs.accidental != 0) return false;
        out = cs.degree;
        return true;
    };
    const auto* prog = h.get("progression");
    std::string mode = gets(h, "mode", prog ? "progression" : "static");
    hc.phraseBars = geti(h, "phrase", 4);
    if (hc.phraseBars < 1 || hc.phraseBars > 64) return fail("phrase: 1 … 64 bars");
    using M = HarmonyConfig::Mode;
    if (mode == "static") hc.mode = M::Static;
    else if (mode == "progression") hc.mode = M::Progression;
    else if (mode == "weighted") hc.mode = M::Weighted;
    else if (mode == "fifths") hc.mode = M::Fifths;
    else if (mode == "relative") hc.mode = M::Relative;
    else if (mode == "modal-drift") hc.mode = M::ModalDrift;
    else if (mode == "common-tone") hc.mode = M::CommonTone;
    else return fail("mode must be static|progression|weighted|fifths|relative|modal-drift|common-tone");
    if (auto* r = h.get("rhythm")) {
        MusicalTime d;
        if (r->isArray()) { for (const auto& x : r->items()) { if (!span(x, d)) return fail("rhythm: durations such as \"2 bars\" or \"3 beats\""); hc.rhythm.push_back(d); } }
        else if (span(*r, d)) hc.rhythm.push_back(d);
        else return fail("rhythm: a duration such as \"2 bars\", or a list of them");
    }
    if (auto* c = h.get("chord")) { if (!c->isString() || !parseChordShape(c->asString(), hc.shape)) return fail("chord must be a shape: triad, seventh, ninth, sus2, sus4, add9, six, power, quartal, quartal4"); }
    hc.tensionPermille = clampv(permille(getd(h, "tension", 0.0)), 0, 1000);
    hc.resolutionPermille = clampv(permille(getd(h, "resolution", 0.0)), 0, 1000);
    hc.ratePermille = clampv(permille(getd(h, "rate", 1.0)), 125, 8000);
    if (auto* st = h.get("start")) { int8_t d; if (!degreeOf(*st, d)) return fail("start must be a roman numeral or a degree"); hc.startDegree = d; }
    if (auto* pd = h.get("pedal")) { if (!degreeOf(*pd, hc.pedal)) return fail("pedal must be a roman numeral such as \"I\" or \"V\", or a degree"); }
    hc.loop = getb(h, "loop", true);
    hc.weights = functionalWeights();
    if (auto* w = h.get("weights")) {
        if (w->isString()) {
            if (w->asString() == "uniform") for (int a = 0; a < 7; ++a) for (int b = 0; b < 7; ++b) hc.weights[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)] = a == b ? 0 : 10;
            else if (w->asString() != "functional") return fail("weights must be \"functional\", \"uniform\" or a 7 × 7 table");
        } else if (w->isArray() && w->size() == 7) {
            for (std::size_t a = 0; a < 7; ++a) {
                if (!(*w)[a].isArray() || (*w)[a].size() != 7) return fail("weights: 7 rows of 7 numbers (from I…vii to I…vii)");
                for (std::size_t b = 0; b < 7; ++b) hc.weights[a][b] = static_cast<uint16_t>(clampv(static_cast<int>((*w)[a][b].asInt()), 0, 10000));
            }
        } else return fail("weights must be \"functional\", \"uniform\" or a 7 × 7 table");
    }
    hc.commonTonePermille = clampv(permille(getd(h, "commonTones", 0.5)), 0, 10000);
    const std::string dir = gets(h, "direction", "down");
    if (dir != "down" && dir != "up") return fail("direction must be down|up");
    hc.fifthsUp = dir == "up";
    const std::string mv = gets(h, "move", "chord");
    if (mv != "chord" && mv != "key") return fail("move must be chord|key");
    hc.fifthsKeys = mv == "key";
    hc.stayPermille = clampv(permille(getd(h, "stay", 0.5)), 0, 1000);
    if (hc.mode == M::ModalDrift) {
        if (auto* ms = h.get("modes")) {
            for (const auto& x : ms->items()) {
                int i = x.isString() ? lib.indexOf(x.asString()) : -1;
                if (i < 0) return fail("modes: unknown scale");
                hc.modes.push_back(static_cast<int16_t>(i));
            }
        } else for (const char* k : {"lydian", "ionian", "mixolydian", "dorian", "aeolian", "phrygian"}) hc.modes.push_back(static_cast<int16_t>(lib.indexOf(k)));
        if (hc.modes.empty()) return fail("modes must not be empty");
    }
    if (hc.mode == M::Progression) {
        if (!prog || !prog->isArray() || prog->size() == 0) return fail("progression must be a non-empty list");
        for (const auto& x : prog->items()) {
            HarmonyItem it;
            const Json* chord = x.isString() ? &x : x.get("chord");
            if (chord) {
                if (!chord->isString() || !parseChordSymbol(chord->asString(), it.chord))
                    return fail("cannot read chord '" + (chord->isString() ? chord->asString() : std::string("?")) + "' (roman numerals such as I, ii7, V, bVII, IVsus4, viiø7)");
            } else it.hasChord = false;
            if (x.isObject()) {
                if (auto* k = x.get("key")) { int pc; if (!k->isString() || !parsePitchClass(k->asString(), pc)) return fail("bad key"); it.tonic = pc; }
                if (auto* s = x.get("scale")) { int i = s->isString() ? lib.indexOf(s->asString()) : -1; if (i < 0) return fail("unknown scale"); it.scaleIndex = i; }
                if (auto* t = x.get("type")) { if (!t->isString() || !parseChordShape(t->asString(), it.shape)) return fail("bad chord type"); it.shapeGiven = true; }
                if (auto* pd = x.get("pedal")) { if (!degreeOf(*pd, it.pedal)) return fail("bad pedal"); }
                if (auto* iv = x.get("inversion")) {
                    const std::string k = iv->isString() ? iv->asString() : "";
                    const int n = iv->isNumber() ? static_cast<int>(iv->asInt()) : k == "root" ? 0 : k == "first" ? 1 : k == "second" ? 2 : k == "third" ? 3 : -2;
                    if (n < -1 || n > 3) return fail("inversion must be root|first|second|third (or 0 … 3)");
                    it.inversion = static_cast<int8_t>(n);
                }
                if (auto* bs = x.get("bass")) { if (!degreeOf(*bs, it.bass)) return fail("bass must be a roman numeral or a degree"); }
                if (auto* d = x.get("duration")) { if (!span(*d, it.dur)) return fail("duration: \"2 bars\", \"3 beats\" or a number of bars"); }
                else if (auto* b = x.get("bars")) { if (!span(*b, it.dur)) return fail("bars must be positive"); }
                if (!it.hasChord && it.tonic < 0 && it.scaleIndex < 0 && it.pedal == kNoPedal) return fail("each progression entry needs a chord, a key, a scale or a pedal");
            } else if (!x.isString()) return fail("progression entries are chord symbols or objects");
            hc.items.push_back(it);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Variants, merge patches, adding voices (the preset browser)
namespace {

Json withoutKey(const Json& o, std::string_view key) {
    Json r = Json::object();
    for (const auto& [k, v] : o.members()) if (k != key) r.set(k, v);
    return r;
}
std::string idOf(const Json& v) { const Json* id = v.get("id"); return id && id->isString() ? id->asString() : std::string(); }

// A Markov voice's "learnFile": the MIDI file's top line, written into the scene as "learn" phrases.
bool inlineLearnFiles(Json& j, const std::string& dir, std::string* err) {
    const Json* vs = j.get("voices");
    if (!vs || !vs->isArray()) return true;
    Json voices = Json::array();
    bool changed = false;
    for (const auto& v : vs->items()) {
        const Json* mk = v.get("markov");
        const Json* lf = mk ? mk->get("learnFile") : nullptr;
        if (!lf) { voices.push(v); continue; }
        std::string file; int track = -1, channel = -1;
        if (lf->isString()) file = lf->asString();
        else if (lf->isObject() && lf->get("file") && lf->get("file")->isString()) {
            file = lf->get("file")->asString();
            track = geti(*lf, "track", -1); channel = geti(*lf, "channel", -1);
        } else { if (err) *err = "markov.learnFile: a MIDI file, or { \"file\", \"track\", \"channel\" }"; return false; }
        const std::string full = (!file.empty() && file[0] == '/') ? file : dir + file;
        std::string bytes;
        if (!readFile(full, bytes)) { if (err) *err = "markov.learnFile: cannot read " + full; return false; }
        SmfData d;
        if (!readSmf(std::vector<uint8_t>(bytes.begin(), bytes.end()), d, err)) { if (err) *err = full + ": " + *err; return false; }
        const auto phrases = smfTopLine(d, track, channel, static_cast<int64_t>(d.ppq) * 8);
        if (phrases.empty()) { if (err) *err = "markov.learnFile: no notes in " + full + (track >= 0 || channel >= 0 ? " (on that track / channel)" : ""); return false; }
        Json learn = mk->get("learn") && mk->get("learn")->isArray() ? *mk->get("learn") : Json::array();
        for (const auto& ph : phrases) {
            Json midi = Json::array(), ticks = Json::array();
            for (const auto& [pitch, t] : ph) { midi.push(pitch < 0 ? Json::null() : Json::integer(pitch)); ticks.push(Json::integer(t)); }
            Json o = Json::object(); o.set("midi", midi); o.set("ticks", ticks); o.set("ppq", Json::integer(d.ppq));
            learn.push(o);
        }
        Json m2 = withoutKey(*mk, "learnFile");
        m2.set("learn", learn);
        Json v2 = v; v2.set("markov", m2);
        voices.push(v2);
        changed = true;
    }
    if (changed) j.set("voices", voices);
    return true;
}

bool resolveDepth(const std::string& path, Json& out, std::string* err, int depth) {
    if (depth > 4) { if (err) *err = path + ": \"basedOn\" nests more than four deep"; return false; }
    std::string text;
    if (!readFile(path, text)) { if (err) *err = "cannot read " + path; return false; }
    Json j;
    if (!Json::parse(text, j, err)) return false;
    std::string dir;
    const auto slash = path.find_last_of('/');
    if (slash != std::string::npos) dir = path.substr(0, slash + 1);
    if (!inlineLearnFiles(j, dir, err)) return false;
    const Json* b = j.get("basedOn");
    if (!b) { out = std::move(j); return true; }
    if (!b->isString() || b->asString().empty()) { if (err) *err = path + ": \"basedOn\" must name a scene file"; return false; }
    std::string base = b->asString();
    if (!base.empty() && base[0] == '/') dir.clear();
    if (base.size() < 5 || base.compare(base.size() - 5, 5, ".json") != 0) base += ".json";
    Json parent;
    if (!resolveDepth(dir + base, parent, err, depth + 1)) return false;
    out = mergePatch(parent, withoutKey(j, "basedOn"));
    return true;
}

Json patchVoices(const Json& target, const Json& patch) {
    if (!patch.isArray()) return patch;
    Json r = Json::array();
    if (target.isArray()) for (const auto& v : target.items()) {
        const std::string id = idOf(v);
        const Json* pv = nullptr;
        for (const auto& q : patch.items()) if (!id.empty() && idOf(q) == id) pv = &q;
        if (!pv) { r.push(v); continue; }
        const Json* rm = pv->get("remove");
        if (rm && rm->asBool()) continue;
        r.push(mergePatch(v, *pv));
    }
    for (const auto& q : patch.items()) {
        const std::string id = idOf(q);
        bool known = false;
        if (target.isArray()) for (const auto& v : target.items()) if (!id.empty() && idOf(v) == id) known = true;
        const Json* rm = q.get("remove");
        if (!known && !(rm && rm->asBool())) r.push(q);
    }
    return r;
}

bool sameJson(const Json& a, const Json& b) { return a.dump(0) == b.dump(0); }

Json diffObjects(const Json& base, const Json& scene);
Json diffVoices(const Json& base, const Json& scene) {
    Json r = Json::array();
    for (const auto& v : scene.items()) {
        const std::string id = idOf(v);
        const Json* bv = nullptr;
        if (base.isArray()) for (const auto& q : base.items()) if (!id.empty() && idOf(q) == id) bv = &q;
        if (!bv) { r.push(v); continue; }
        if (sameJson(*bv, v)) continue;
        Json d = diffObjects(*bv, v);
        Json e = Json::object();
        e.set("id", Json::string(id));
        for (const auto& [k, x] : d.members()) if (k != "id") e.set(k, x);
        r.push(std::move(e));
    }
    if (base.isArray()) for (const auto& q : base.items()) {
        const std::string id = idOf(q);
        bool kept = false;
        for (const auto& v : scene.items()) if (idOf(v) == id) kept = true;
        if (!kept && !id.empty()) { Json e = Json::object(); e.set("id", Json::string(id)); e.set("remove", Json::boolean(true)); r.push(std::move(e)); }
    }
    return r;
}
Json diffObjects(const Json& base, const Json& scene) {
    Json r = Json::object();
    for (const auto& [k, v] : scene.members()) {
        const Json* b = base.get(k);
        if (b && sameJson(*b, v)) continue;
        if (b && k == "voices" && v.isArray()) { Json d = diffVoices(*b, v); if (d.size()) r.set(k, std::move(d)); continue; }
        if (b && b->isObject() && v.isObject()) { r.set(k, diffObjects(*b, v)); continue; }
        r.set(k, v);
    }
    for (const auto& [k, b] : base.members()) if (!scene.get(k)) r.set(k, Json::null());
    return r;
}

Json renameStrings(const Json& j, const std::vector<std::pair<std::string, std::string>>& map) {
    switch (j.type()) {
        case Json::Type::String:
            for (const auto& [a, b] : map) if (j.asString() == a) return Json::string(b);
            return j;
        case Json::Type::Array: { Json r = Json::array(); for (const auto& x : j.items()) r.push(renameStrings(x, map)); return r; }
        case Json::Type::Object: { Json r = Json::object(); for (const auto& [k, x] : j.members()) r.set(k, renameStrings(x, map)); return r; }
        default: return j;
    }
}

} // namespace

Json mergePatch(const Json& target, const Json& patch) {
    if (!patch.isObject()) return patch;
    Json r = target.isObject() ? target : Json::object();
    for (const auto& [k, v] : patch.members()) {
        if (v.isNull()) { r = withoutKey(r, k); continue; }
        const Json* t = r.get(k);
        if (k == "voices") r.set(k, patchVoices(t ? *t : Json::array(), v));
        else r.set(k, mergePatch(t ? *t : Json::null(), v));
    }
    return r;
}

Json variantPatch(const Json& base, const Json& scene, const std::string& baseName) {
    Json d = diffObjects(base, scene);
    Json r = Json::object();
    r.set("basedOn", Json::string(baseName));
    for (const auto& [k, v] : d.members()) r.set(k, v);
    return r;
}

bool addVoices(const Json& scene, const Json& other, Json& out, std::vector<std::string>* renamed, std::string* err) {
    const Json* sv = scene.get("voices");
    const Json* ov = other.get("voices");
    const std::size_t ns = sv && sv->isArray() ? sv->size() : 0, no = ov && ov->isArray() ? ov->size() : 0;
    if (ns + no > static_cast<std::size_t>(kMaxVoices)) {
        if (err) *err = "adding " + std::to_string(no) + " voices to " + std::to_string(ns) + " would exceed " + std::to_string(kMaxVoices);
        return false;
    }
    std::vector<std::string> taken;
    std::vector<std::pair<int, int>> used;   // (port, channel 1–16)
    auto portCh = [](const Json& v) {
        const Json* p = v.get("port"); const Json* c = v.get("channel");
        return std::pair<int, int>{p ? static_cast<int>(p->asInt()) : 0, c ? static_cast<int>(c->asInt()) : 1};
    };
    for (std::size_t i = 0; i < ns; ++i) { taken.push_back(idOf((*sv)[i])); used.push_back(portCh((*sv)[i])); }
    std::vector<std::pair<std::string, std::string>> map;
    for (std::size_t i = 0; i < no; ++i) {
        const std::string id = idOf((*ov)[i]);
        if (id.empty()) continue;
        std::string nid = id;
        for (int k = 2; std::find(taken.begin(), taken.end(), nid) != taken.end(); ++k) nid = id + std::to_string(k);
        taken.push_back(nid);
        if (nid != id) { map.emplace_back(id, nid); if (renamed) renamed->push_back(id + "→" + nid); }
    }
    out = scene;
    Json voices = sv && sv->isArray() ? *sv : Json::array();
    for (std::size_t i = 0; i < no; ++i) {
        Json v = map.empty() ? (*ov)[i] : renameStrings((*ov)[i], map);
        if (!map.empty()) {   // only the id and references are renamed: names and other strings stay
            const Json* nm = (*ov)[i].get("name");
            if (nm) v.set("name", *nm);
        }
        auto [port, ch] = portCh(v);
        if (std::find(used.begin(), used.end(), std::pair<int, int>{port, ch}) != used.end()) {
            int free = 0;
            for (int c = 1; c <= 16 && !free; ++c) if (std::find(used.begin(), used.end(), std::pair<int, int>{port, c}) == used.end()) free = c;
            if (free) {
                if (renamed) renamed->push_back(idOf(v) + ": channel " + std::to_string(ch) + "→" + std::to_string(free));
                v.set("channel", Json::integer(free));
                ch = free;
            }
        }
        used.emplace_back(port, ch);
        voices.push(std::move(v));
    }
    out.set("voices", std::move(voices));
    return true;
}

bool resolveSceneFile(const std::string& path, Json& out, std::string* err) { return resolveDepth(path, out, err, 0); }

bool loadSceneFile(const std::string& path, SceneConfig& out, Json* raw, std::string* err) {
    Json j;
    if (!resolveSceneFile(path, j, err)) return false;
    if (raw) *raw = j;
    return parseScene(j, out, err);
}

// ===========================================================================
// Runtime state
std::string stateCheck(const Json& o);

struct EngineAccess {
    static Engine& e(Engine& x) { return x; }
    static VoiceTable& voices(Engine& x) { return *x.voices_; }
    static const VoiceTable& voices(const Engine& x) { return *x.voices_; }
    static Json save(const Engine& e);
    static bool load(Engine& e, const Json& j, std::string* err);
};

namespace {

Json ints(std::initializer_list<int64_t> l) { Json a = Json::array(); for (auto q : l) a.push(Json::integer(q)); return a; }
Json mbJson(const ModBase& b) {
    return ints({b.density, b.velOffset, b.gateScale, b.swing, b.human, b.knob, b.pulses, b.octave, b.strictness, b.choice, b.aware, b.echoFeedback,
                 static_cast<int64_t>(b.ratchet), static_cast<int64_t>(b.mutation)});
}
bool mbFrom(const Json& a, ModBase& b) {
    if (a.size() != 14) return false;
    auto at = [&](std::size_t k) { return static_cast<int>(a[k].asInt()); };
    b = ModBase{at(0), at(1), at(2), at(3), at(4), at(5), at(6), at(7), at(8), at(9), at(10), at(11),
                static_cast<Prob>(a[12].asInt()), static_cast<Prob>(a[13].asInt())};
    return true;
}

Json ctxJson(const HarmonicContext& h) {
    Json o = Json::object();
    o.set("tonic", Json::integer(h.tonic));
    o.set("scale", Json::string(ScaleLibrary::builtin().at(h.scaleIndex).key));
    o.set("chordRoot", Json::integer(h.chordRootDegree));
    Json degs = Json::array();
    for (int i = 0; i < h.chordSize && i < 7; ++i) degs.push(Json::integer(h.chordDegs[static_cast<std::size_t>(i)]));
    o.set("chordDegrees", degs);
    if (h.chordPcs) { o.set("chordPcs", Json::integer(h.chordPcs)); o.set("chordRootPc", Json::integer(h.chordRootPc)); }
    if (h.pedalDegree != kNoPedal) o.set("pedal", Json::integer(h.pedalDegree));
    if (h.inversion >= 0) o.set("inversion", Json::integer(h.inversion));
    if (h.bassDegree != kNoPedal) o.set("bass", Json::integer(h.bassDegree));
    o.set("epoch", Json::integer(h.epoch));
    return o;
}
HarmonicContext ctxFrom(const Json& o) {
    HarmonicContext h = makeContext(geti(o, "tonic", 0), gets(o, "scale", "major"));
    h.chordRootDegree = static_cast<int8_t>(geti(o, "chordRoot", 0));
    if (auto* d = o.get("chordDegrees")) {
        h.chordDegs = {};
        h.chordSize = static_cast<uint8_t>(std::min<std::size_t>(d->size(), 7));
        for (std::size_t i = 0; i < h.chordSize; ++i) h.chordDegs[i] = static_cast<int8_t>((*d)[i].asInt());
    }
    h.chordPcs = static_cast<uint16_t>(geti(o, "chordPcs", 0));
    h.chordRootPc = static_cast<int8_t>(geti(o, "chordRootPc", -1));
    h.pedalDegree = static_cast<int8_t>(geti(o, "pedal", kNoPedal));
    h.inversion = static_cast<int8_t>(geti(o, "inversion", -1));
    h.bassDegree = static_cast<int8_t>(geti(o, "bass", kNoPedal));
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

// A written ornament: [state, kind, n, accents, target, offsets ×4, at ×4, len ×4].
Json writtenOrnJson(const WrittenOrn& w) {
    Json a = Json::array();
    for (int x : {static_cast<int>(w.state), static_cast<int>(w.kind), static_cast<int>(w.n), static_cast<int>(w.accents), static_cast<int>(w.target)}) a.push(Json::integer(x));
    for (auto x : w.offset) a.push(Json::integer(x));
    for (auto x : w.at) a.push(Json::integer(x));
    for (auto x : w.len) a.push(Json::integer(x));
    return a;
}
WrittenOrn writtenOrnFrom(const Json& a) {
    WrittenOrn w;
    if (a.size() != 17) return w;
    w.state = static_cast<uint8_t>(clampv(static_cast<int>(a[0].asInt()), 0, 2));
    w.kind = static_cast<uint8_t>(clampv(static_cast<int>(a[1].asInt()), 0, static_cast<int>(OrnKind::Count) - 1));
    w.n = static_cast<uint8_t>(clampv(static_cast<int>(a[2].asInt()), 0, 4));
    w.accents = static_cast<uint8_t>(a[3].asInt()); w.target = static_cast<int8_t>(clampv(static_cast<int>(a[4].asInt()), -128, 127));
    for (std::size_t k = 0; k < 4; ++k) {
        w.offset[k] = static_cast<int8_t>(clampv(static_cast<int>(a[5 + k].asInt()), -127, 127));
        w.at[k] = static_cast<uint8_t>(clampv(static_cast<int>(a[9 + k].asInt()), 0, 255));
        w.len[k] = static_cast<uint8_t>(clampv(static_cast<int>(a[13 + k].asInt()), 0, 255));
    }
    return w;
}
Json pitchStepJson(const PitchStep& s) {
    Json a = Json::array();
    for (const auto& r : s.notes) {
        Json n = Json::array();
        n.push(Json::integer(static_cast<int>(r.kind))); n.push(Json::integer(r.degree)); n.push(Json::integer(r.octave)); n.push(Json::integer(r.alteration));
        a.push(n);
    }
    if (s.orn.state == 0) return a;
    Json o = Json::object();                                 // with a written ornament: { notes, orn }
    o.set("notes", a); o.set("orn", writtenOrnJson(s.orn));
    return o;
}
PitchStep pitchStepFrom(const Json& j) {
    PitchStep s;
    const Json* ap = &j;
    if (j.isObject()) {
        if (auto* o = j.get("orn")) s.orn = writtenOrnFrom(*o);
        ap = j.get("notes");
        if (!ap) return s;
    }
    const Json& a = *ap;
    for (const auto& n : a.items()) {
        if (n.size() < 4) continue;
        PitchRef r;
        r.kind = static_cast<PitchRef::Kind>(n[0].asInt()); r.degree = static_cast<int16_t>(n[1].asInt());
        r.octave = static_cast<int8_t>(n[2].asInt()); r.alteration = static_cast<int8_t>(n[3].asInt());
        s.notes.push_back(r);
    }
    return s;
}
Json rhythmJson(const RhythmStep& r) {
    Json a = Json::array(); a.push(Json::integer(static_cast<int>(r.type))); a.push(Json::integer(r.duration));
    if (r.ratchet > 1) a.push(Json::integer(r.ratchet));
    return a;
}
RhythmStep rhythmFrom(const Json& a) {
    RhythmStep r;
    if (a.size() >= 2) { r.type = static_cast<RhythmStep::Type>(a[0].asInt()); r.duration = static_cast<uint16_t>(a[1].asInt()); }
    if (a.size() >= 3) r.ratchet = static_cast<uint8_t>(clampv(static_cast<int>(a[2].asInt()), 1, 8));
    return r;
}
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
    if (e.scene_.form.active()) {
        Json f = Json::array();
        for (auto q : {static_cast<int64_t>(e.formSec_), static_cast<int64_t>(e.formPasses_), e.formT0_, e.formNext_, static_cast<int64_t>(e.formFree_), static_cast<int64_t>(e.formEnded_)}) f.push(Json::integer(q));
        for (int k = 0; k < kMacroCount; ++k) f.push(Json::integer(e.formA_[static_cast<std::size_t>(k)]));
        o.set("form", f);
    }
    {   // automation lanes that hold anything
        Json a = Json::array();
        for (int k = 0; k < kMacroCount; ++k) {
            const auto& l = e.auto_[static_cast<std::size_t>(k)];
            if (l.state == Engine::AutoState::Empty && l.pts.empty()) continue;
            Json x = Json::array();
            for (auto q : {static_cast<int64_t>(k), static_cast<int64_t>(l.state), static_cast<int64_t>(l.before), l.len, l.t0, l.recT0, l.recLen,
                           l.loop, static_cast<int64_t>(l.gap), static_cast<int64_t>(l.cur), static_cast<int64_t>(l.held), static_cast<int64_t>(l.moved),
                           static_cast<int64_t>(l.pts.size()), static_cast<int64_t>(l.rec.size())}) x.push(Json::integer(q));
            for (const auto& p : l.pts) { x.push(Json::integer(p.at)); x.push(Json::integer(p.value)); }
            for (const auto& p : l.rec) { x.push(Json::integer(p.at)); x.push(Json::integer(p.value)); }
            a.push(x);
        }
        if (a.size()) o.set("automation", a);
    }
    o.set("nextToken", Json::integer(e.nextToken_));
    o.set("seq", Json::integer(e.seq_));
    o.set("harmony", ctxJson(e.global_));
    {   // the harmonic timeline and its live control
        const HarmonyState& h = e.hstate_;
        o.set("timeline", ints({h.index, h.rhythmIndex, h.root, h.drift, h.relative ? 1 : 0, h.seventh ? 1 : 0, h.tonic, h.scaleIndex,
                                h.baseTonic, h.baseScaleIndex, h.next, static_cast<int64_t>(e.hrng_.counter()),
                                h.hold ? 1 : 0, h.tensionPermille, h.ratePermille, h.manual ? 1 : 0, h.manualChord, h.resolveNext ? 1 : 0,
                                h.chordStart, h.chordDur, h.sinceTonic}));
        o.set("gravity", Json::integer(e.gravityLive_));
        o.set("harmonicResolution", Json::integer(e.harmonicResLive_));
        o.set("chromatic", ints({e.chromaticLive_, e.budgetLive_, e.ornUsed_, e.ornUsedAt_}));
        Json acts = Json::array();
        for (const auto& a : e.hactions_) acts.push(ints({a.at, static_cast<int64_t>(a.kind), a.a, a.b, a.fromInput ? 1 : 0}));
        o.set("harmonyActions", acts);
    }
    {   // modulation: macro values and envelope triggers (the sources themselves are functions of time)
        Json mo = Json::object();
        Json mac = Json::array(); for (int k = 0; k < kMacroCount; ++k) mac.push(Json::integer(e.macros_[static_cast<std::size_t>(k)]));
        mo.set("macros", mac);
        Json lfo = Json::array();
        for (const auto& m : e.macroMod_) lfo.push(ints({static_cast<int64_t>(m.shape), m.period, m.depthPermille}));
        mo.set("macroMods", lfo);
        Json env = Json::array(); for (std::size_t k = 0; k < e.scene_.mod.sources.size(); ++k) env.push(Json::integer(e.envTrig_[k]));
        mo.set("envelopes", env);
        o.set("modulation", mo);
        Json occ = Json::array();                             // the occupancy map: the slots that hold anything
        for (int64_t sl = e.occBase_; sl < e.occBase_ + Engine::kOccSlots; ++sl) {
            const auto& x = e.occ_[static_cast<std::size_t>(sl % Engine::kOccSlots)];
            if (x.energy || x.pcs) occ.push(ints({sl, x.energy, x.pcs}));
        }
        Json oc = Json::object();
        oc.set("base", Json::integer(e.occBase_));
        oc.set("slots", occ);
        o.set("occupancy", oc);
        Json lanes = Json::array();
        for (const auto& l : e.cc_) lanes.push(ints({l.next, l.last}));
        o.set("ccLanes", lanes);
        Json pf = Json::array(); for (auto t : e.ccPortFree_) pf.push(Json::integer(t));
        o.set("ccPortFree", pf);
        o.set("ccTurn", Json::integer(e.ccTurn_));
    }
    {   // live input: what waits, what is held, the bindings as learned
        Json in = Json::object();
        Json ib = Json::array();
        for (const auto& x : e.inbox_) ib.push(ints({x.time, x.port, x.status, x.d1, x.d2}));
        in.set("inbox", ib);
        Json held = Json::array(); for (auto w : e.inHeld_) held.push(Json::string(hex64(w)));
        in.set("held", held);
        in.set("lastChord", Json::integer(e.inLastChord_));
        in.set("learn", ints({e.learn_.active ? 1 : 0, static_cast<int64_t>(e.learn_.target), e.learn_.arg}));
        Json bs = Json::array();
        for (const auto& b : e.binds_)
            bs.push(ints({b.cc, b.channel, b.port, static_cast<int64_t>(b.target), b.arg, b.lo, b.hi, b.pickup ? 1 : 0, b.caught ? 1 : 0, b.last}));
        in.set("bindings", bs);
        o.set("input", in);
    }
    Json vs = Json::array();
    for (int i = 0; i < e.nVoices_; ++i) {
        const Voice& v = voices(e)[static_cast<std::size_t>(i)];
        Json x = Json::object();
        x.set("id", Json::string(v.cfg.id));
        Json live = Json::object();
        live.set("muted", Json::boolean(v.cfg.muted));
        live.set("turingKnob", Json::integer(v.mb.knob));         // as set, not as modulated
        live.set("turingBitLocks", Json::string(hex64(v.cfg.turing.bitLocks)));
        live.set("euclidPulses", Json::integer(v.mb.pulses));
        x.set("live", live);
        Json rng = Json::object();
        rng.set("generate", Json::integer(static_cast<int64_t>(v.rGen.counter())));
        if (v.rFit.counter()) rng.set("fit", Json::integer(static_cast<int64_t>(v.rFit.counter())));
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
        for (int64_t val : {static_cast<int64_t>(v.tintCount), static_cast<int64_t>(v.tintPosIdx), static_cast<int64_t>(v.heldPitch), static_cast<int64_t>(v.heldToken), static_cast<int64_t>(v.tintPrev), static_cast<int64_t>(v.heldSrc)}) tint.push(Json::integer(val));
        x.set("tint", tint);
        Json dh = Json::array();
        for (std::size_t k = 0; k < v.droneHeld.size(); ++k) { Json d = Json::array(); d.push(Json::integer(v.droneHeld[k])); d.push(Json::integer(v.droneTokens[k])); dh.push(d); }
        x.set("droneHeld", dh);
        if (!v.liveHeld.empty()) {
            Json lh = Json::array();
            for (const auto& n : v.liveHeld) lh.push(ints({n.in, n.out, n.token}));
            x.set("liveHeld", lh);
        }
        x.set("droneEpoch", Json::integer(v.droneEpoch));
        {   // Phase 2 state
            Json p2 = Json::object();
            p2.set("pendulum", ints({v.pendPos, v.pendDir, v.pendHold, v.pendCenter, v.pendCenterIdx, v.pendBreathe,
                                     v.pendAmpPermille, static_cast<int64_t>(v.pendSwings), v.pendStarted ? 1 : 0}));
            Json ac = Json::array(); for (auto q : v.addCount) ac.push(Json::integer(q));
            p2.set("addCount", ac);
            p2.set("additive", ints({static_cast<int64_t>(v.addStage), static_cast<int64_t>(v.addRepeat), v.addPhase}));
            Json pend = Json::array();
            for (const auto& e : v.canonPending) pend.push(ints({e.time, e.on, e.off, e.pitch, e.velocity, e.lineage}));
            p2.set("canonPending", pend);
            Json hist = Json::array(); for (std::size_t k = 0; k < v.canonHistory.size(); ++k) hist.push(Json::integer(v.canonHistory[k]));
            p2.set("canonHistory", hist);
            p2.set("canonCount", Json::integer(static_cast<int64_t>(v.canonCount)));
            Json cp = Json::array();
            for (int m : v.chordPrev) cp.push(Json::integer(m));
            p2.set("chordPrev", cp);
            p2.set("chordStep", Json::integer(static_cast<int64_t>(v.chordStep)));
            p2.set("follow", Json::integer(v.cfg.followMode));
            p2.set("counterpoint", ints({v.cp.prev, v.cp.lastInterval, v.cp.prevSource, v.cp.prevDissonant ? 1 : 0, v.cp.parallelRun,
                                         v.cpSrc[0], v.cpSrc[1], v.cpSrc[2], v.cpSrc[3], static_cast<int64_t>(v.rChoice.counter())}));
            p2.set("mod", ints({std::max<int64_t>(v.modBar, -1), v.cfg.octave, static_cast<int>(v.cfg.cp.rules.strictness), v.cfg.euclid.pulses}));
            p2.set("perform", ints({v.humanWalk, static_cast<int64_t>(v.rHuman.counter()), static_cast<int64_t>(v.rRatchet.counter()), static_cast<int64_t>(v.rFill.counter())}));
            p2.set("ornament", ints({static_cast<int64_t>(v.rOrn.counter()), v.ornPrev, v.ornEpoch, v.ornTargetAt, v.ornTargetPitch}));
            if (const auto& rl = e.resLive_[static_cast<std::size_t>(v.index)]; rl[0] >= 0 || rl[1] >= 0) p2.set("resolutionLive", ints({rl[0], rl[1]}));
            {   // what was heard at each step, ready to commit
                Json h = Json::array();
                for (std::size_t i = 0; i < v.ornHeard.size(); ++i) if (v.ornHeard[i].state) { Json e = writtenOrnJson(v.ornHeard[i]); Json x = Json::array(); x.push(Json::integer(static_cast<int64_t>(i))); x.push(e); h.push(x); }
                if (h.size()) p2.set("ornHeard", h);
            }
            if (v.cfg.engine == EngineType::Motif) {
                auto seq = [](const MotifSeq& m) { Json a = Json::array(); for (const auto& n : m) a.push(ints({n.degree, n.dur, n.rest ? 1 : 0})); return a; };
                Json mo = Json::object();
                mo.set("state", ints({static_cast<int64_t>(v.rMotif.counter()), static_cast<int64_t>(v.motifPhrase), v.motifLastOp, v.motifReturn ? 1 : 0,
                                      v.cfg.motif.locked ? 1 : 0, v.cfg.motif.developPermille, v.cfg.motif.silencePermille, v.motifAway}));
                Json o = Json::array(), cu = Json::array();
                for (const auto& m : v.motifOrig) o.push(seq(m));
                for (const auto& m : v.motifCur) cu.push(seq(m));
                mo.set("original", o); mo.set("current", cu); mo.set("phrase", seq(v.motifPhraseSeq));
                mo.set("variant", seq(v.motifVariant)); mo.set("slot", Json::integer(v.motifSlot));
                if (v.motifMode >= 0 || v.motifVariantMode >= 0) mo.set("modes", ints({v.motifMode, v.motifVariantMode}));
                auto harm = [](const FixedVector<int8_t, kMaxMotif>& h) { Json a = Json::array(); for (auto x : h) a.push(Json::integer(x)); return a; };
                if (!v.motifHarm.empty()) mo.set("harm", harm(v.motifHarm));
                if (!v.motifVariantHarm.empty()) mo.set("variantHarm", harm(v.motifVariantHarm));
                p2.set("motif", mo);
            }
            if (v.cfg.engine == EngineType::Markov) {
                auto table = [](const MarkovTable& t) {
                    Json a = Json::array();
                    for (const auto& r : t.rows) {
                        Json row = Json::array();
                        row.push(Json::integer(r.ctx));
                        for (int k = 0; k < kMarkovStates; ++k) if (r.n[static_cast<std::size_t>(k)]) { row.push(Json::integer(k)); row.push(Json::integer(r.n[static_cast<std::size_t>(k)])); }
                        a.push(row);
                    }
                    return a;
                };
                auto hist = [](const MarkovHist& h) { return ints({h.p1, h.p2, h.r1, h.r2}); };
                Json mk = Json::object();
                mk.set("state", ints({static_cast<int64_t>(v.rMarkov.counter()), v.mkSeen, v.mkListening ? 1 : 0, v.cfg.markov.changePermille, static_cast<int64_t>(v.mk.learned)}));
                mk.set("gen", hist(v.mkGen)); mk.set("hear", hist(v.mkHear));
                mk.set("pend", ints({v.mkPend.on, v.mkPend.len, v.mkPend.pitch, v.mkPend.vel, v.mkShift, v.mkShiftSet ? 1 : 0}));
                mk.set("pitch", table(v.mk.pitch)); mk.set("rhythm", table(v.mk.rhythm));
                p2.set("markov", mk);
            }
            if (v.cfg.engine == EngineType::Cellular) {
                Json ca = Json::object();
                ca.set("state", ints({static_cast<int64_t>(v.rCell.counter()), v.caGen, v.caReseeds}));
                Json rows = Json::array(), seen = Json::array();
                for (int r = 0; r < kMaxCellRows; ++r) rows.push(Json::integer(static_cast<int64_t>(v.caRows[static_cast<std::size_t>(r)])));
                for (std::size_t k = 0; k < v.caSeen.size(); ++k) seen.push(Json::integer(static_cast<int64_t>(v.caSeen[k])));
                ca.set("rows", rows); ca.set("seen", seen);
                p2.set("cellular", ca);
            }
            p2.set("phasing", ints({v.phaseNext, v.phaseDone, v.phaseStage, v.phaseDir, v.phaseSeg, v.phaseT0}));
            {   // takes: what was heard (to capture from), the captured take, and where it is playing
                auto note = [&](const TakeNote& n) { return ints({n.on, n.len, static_cast<int64_t>(n.token), n.pitch, n.vel}); };
                Json tk = Json::object(), h = Json::array(), ns = Json::array();
                for (std::size_t i = 0; i < v.heard.size(); ++i) h.push(note(v.heard[i]));
                for (const auto& n : v.take) ns.push(note(n));
                if (h.size()) tk.set("heard", h);
                if (ns.size() || v.takePeriod) { tk.set("notes", ns); tk.set("state", ints({v.takePeriod, v.takeStart, static_cast<int64_t>(v.takeCycle), v.takeNext, v.takePlaying ? 1 : 0})); }
                if (h.size() || ns.size() || v.takePeriod) p2.set("take", tk);
            }
            x.set("p2", p2);
        }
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
    if (const int ph = e.txPhase_.load()) {                  // a transition under way
        Json t = Json::object();
        t.set("phase", Json::integer(ph));
        t.set("times", ints({e.txT0_, e.txTs_, e.txT1_}));
        Json ma = Json::array(), mb = Json::array();
        for (int k = 0; k < kMacroCount; ++k) { ma.push(Json::integer(e.txMacroA_[static_cast<std::size_t>(k)])); mb.push(Json::integer(e.txMacroB_[static_cast<std::size_t>(k)])); }
        t.set("macrosFrom", ma); t.set("macrosTo", mb);
        Json pv = Json::array();
        for (int i = 0; i < e.nVoices_; ++i) {
            const Voice& v = voices(e)[static_cast<std::size_t>(i)];
            Json x = Json::object();
            x.set("id", Json::string(v.cfg.id));
            x.set("flags", ints({v.txFade, v.txLerp ? 1 : 0, v.txSwitch ? 1 : 0}));
            x.set("from", mbJson(v.txA)); x.set("to", mbJson(v.txB));
            pv.push(x);
        }
        t.set("voices", pv);
        o.set("transition", t);
    }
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
        for (int64_t val : {static_cast<int64_t>(p), static_cast<int64_t>(ch), static_cast<int64_t>(n), static_cast<int64_t>(en.count), static_cast<int64_t>(en.token), static_cast<int64_t>(en.voice)}) a.push(Json::integer(val));
        own.push(a);
    }
    o.set("owners", own);
    o.set("check", Json::string(stateCheck(o)));
    return o;
}

// A saved state's own checksum: the hash of everything else in it, written compactly. A state damaged on its way
// back (a file cut short, edited, or garbled) is refused whole rather than restored to values it never held.
std::string stateCheck(const Json& o) {
    Json rest = Json::object();
    for (const auto& [k, v] : o.members()) if (k != "check") rest.set(k, v);
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(fnv1a64(rest.dump(0))));
    return b;
}

bool EngineAccess::load(Engine& e, const Json& o, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    if (!o.isObject()) return fail("runtime state must be an object");
    if (auto* ck = o.get("check"); ck && (!ck->isString() || ck->asString() != stateCheck(o)))
        return fail("the saved state is damaged (its checksum does not match)");   // states saved before checksums have none
    if (auto* tr = o.get("transition")) {                    // in the middle of a transition: rebuild where it stood
        if (!e.next_ || e.txPhase_.load() != 0) return fail("the state is in the middle of a scene transition: prepare the target scene (prepareTransition) before restoring it");
        auto* tm = tr->get("times");
        if (!tm || tm->size() != 3) return fail("bad transition state");
        e.txT0_ = (*tm)[0].asInt(); e.txTs_ = (*tm)[1].asInt(); e.txT1_ = (*tm)[2].asInt();
        const int ph = geti(*tr, "phase", 1);
        if (auto* m = tr->get("macrosFrom")) for (std::size_t k = 0; k < m->size() && k < static_cast<std::size_t>(kMacroCount); ++k) e.txMacroA_[k] = static_cast<int>((*m)[k].asInt());
        if (auto* m = tr->get("macrosTo")) for (std::size_t k = 0; k < m->size() && k < static_cast<std::size_t>(kMacroCount); ++k) e.txMacroB_[k] = static_cast<int>((*m)[k].asInt());
        if (ph >= 3) e.txAdopt(e.txTs_, false);
        if (auto* pv = tr->get("voices")) for (const auto& x : pv->items()) {
            const int i = e.voiceIndex(gets(x, "id", ""));
            const Json* f = x.get("flags");
            if (i < 0 || !f || f->size() != 3) return fail("transition state names unknown voice '" + gets(x, "id", "") + "'");
            Voice* v = &voices(e)[static_cast<std::size_t>(i)];
            if (v->txSwitch && (*f)[2].asInt() == 0) { e.txSwitchVoice(*v, e.txTs_, false); v = &voices(e)[static_cast<std::size_t>(i)]; }   // it had switched
            v->txFade = static_cast<int8_t>((*f)[0].asInt()); v->txLerp = (*f)[1].asInt() != 0; v->txSwitch = (*f)[2].asInt() != 0;
            if (auto* a = x.get("from")) mbFrom(*a, v->txA);
            if (auto* b = x.get("to")) mbFrom(*b, v->txB);
        }
        e.txPhase_.store(ph);
    }
    auto* vs = o.get("voices");
    if (!vs || vs->size() != static_cast<std::size_t>(e.nVoices_)) return fail("runtime state does not match this scene's voices");
    e.now_ = o.get("now") ? o.get("now")->asInt() : 0;
    if (auto* f = o.get("form"); f && f->isArray() && f->size() == 6 + static_cast<std::size_t>(kMacroCount)) {
        e.formSec_ = static_cast<int>((*f)[0].asInt()); e.formPasses_ = static_cast<int>((*f)[1].asInt());
        e.formT0_ = (*f)[2].asInt(); e.formNext_ = (*f)[3].asInt();
        e.formFree_ = static_cast<uint16_t>((*f)[4].asInt()); e.formEnded_ = (*f)[5].asInt() != 0;
        if (e.formSec_ >= static_cast<int>(e.scene_.form.sections.size())) return fail("form state does not match the scene");
        for (int k = 0; k < kMacroCount; ++k) e.formA_[static_cast<std::size_t>(k)] = static_cast<int>((*f)[6 + static_cast<std::size_t>(k)].asInt());
    }
    for (auto& l : e.auto_) l = Engine::AutoLaneRT{};
    if (auto* a = o.get("automation"); a && a->isArray()) {
        for (const auto& x : a->items()) {
            if (!x.isArray() || x.size() < 14) return fail("automation state");
            auto I = [&](std::size_t i) { return x[i].asInt(); };
            const int k = static_cast<int>(I(0));
            const std::size_t np = static_cast<std::size_t>(I(12)), nr = static_cast<std::size_t>(I(13));
            if (k < 0 || k >= kMacroCount || I(1) < 0 || I(1) > 4 || I(2) < 0 || I(2) > 4 || np > kAutoPoints || nr > kAutoPoints || x.size() != 14 + 2 * (np + nr))
                return fail("automation state");
            auto& l = e.auto_[static_cast<std::size_t>(k)];
            l.state = static_cast<Engine::AutoState>(I(1)); l.before = static_cast<Engine::AutoState>(I(2));
            l.len = I(3); l.t0 = I(4); l.recT0 = I(5); l.recLen = I(6); l.loop = I(7);
            l.gap = I(8); l.cur = static_cast<int16_t>(I(9)); l.held = I(10) != 0; l.moved = I(11) != 0;
            for (std::size_t i = 0; i < np; ++i) l.pts.push_back({I(14 + 2 * i), static_cast<int16_t>(I(15 + 2 * i))});
            for (std::size_t i = 0; i < nr; ++i) l.rec.push_back({I(14 + 2 * (np + i)), static_cast<int16_t>(I(15 + 2 * (np + i)))});
            if ((l.state == Engine::AutoState::Playing || l.state == Engine::AutoState::Stopped) && (l.pts.empty() || l.len <= 0)) return fail("automation state");
            if (l.state == Engine::AutoState::Recording && l.rec.empty()) return fail("automation state");
        }
    }
    e.autoNext_ = e.now_;                              // the lanes find their place at the first instant
    e.nextToken_ = static_cast<uint32_t>(geti(o, "nextToken", 1));
    e.seq_ = static_cast<uint32_t>(o.get("seq") ? o.get("seq")->asInt() : 0);
    if (auto* h = o.get("harmony")) e.global_ = ctxFrom(*h);
    if (auto* t = o.get("timeline"); t && t->size() >= 12) {
        HarmonyState& h = e.hstate_;
        auto at = [&](std::size_t k) { return (*t)[k].asInt(); };
        h.index = static_cast<int>(at(0)); h.rhythmIndex = static_cast<int>(at(1)); h.root = static_cast<int>(at(2)); h.drift = static_cast<int>(at(3));
        h.relative = at(4) != 0; h.seventh = at(5) != 0; h.tonic = static_cast<int>(at(6)); h.scaleIndex = static_cast<int>(at(7));
        h.baseTonic = static_cast<int>(at(8)); h.baseScaleIndex = static_cast<int>(at(9)); h.next = at(10);
        e.hrng_.setCounter(static_cast<uint64_t>(at(11)));
        if (t->size() >= 20) {
            h.hold = at(12) != 0; h.tensionPermille = static_cast<int>(at(13)); h.ratePermille = static_cast<int>(at(14));
            h.manual = at(15) != 0; h.manualChord = static_cast<int32_t>(at(16)); h.resolveNext = at(17) != 0;
            h.chordStart = at(18); h.chordDur = at(19);
        }
        if (t->size() >= 21) h.sinceTonic = static_cast<int>(at(20));
    }
    if (auto* g = o.get("gravity")) e.gravityLive_ = static_cast<int>(g->asInt());
    e.harmonicResLive_ = -1;
    if (auto* g = o.get("harmonicResolution")) e.harmonicResLive_ = static_cast<int>(g->asInt());
    if (auto* c = o.get("chromatic"); c && c->size() >= 4) {
        e.chromaticLive_ = static_cast<int>((*c)[0].asInt()); e.budgetLive_ = static_cast<int>((*c)[1].asInt());
        e.ornUsed_ = static_cast<int>((*c)[2].asInt()); e.ornUsedAt_ = (*c)[3].asInt();
    }
    e.hactions_.clear();
    if (auto* oc = o.get("occupancy")) {
        e.occ_.fill(Engine::OccSlot{});
        if (auto* b = oc->get("base")) e.occBase_ = b->asInt();
        if (auto* sl = oc->get("slots")) for (const auto& x : sl->items()) {
            if (x.size() != 3) continue;
            const int64_t k = x[0].asInt();
            if (k < e.occBase_ || k >= e.occBase_ + Engine::kOccSlots) continue;
            e.occ_[static_cast<std::size_t>(k % Engine::kOccSlots)] = {static_cast<int32_t>(x[1].asInt()), static_cast<uint16_t>(x[2].asInt())};
        }
    }
    if (auto* lanes = o.get("ccLanes"))
        for (std::size_t k = 0; k < lanes->size() && k < e.cc_.size(); ++k)
            if ((*lanes)[k].size() == 2) { e.cc_[k].next = (*lanes)[k][0].asInt(); e.cc_[k].last = static_cast<int>((*lanes)[k][1].asInt()); }
    if (auto* ct = o.get("ccTurn")) e.ccTurn_ = static_cast<uint32_t>(ct->asInt());
    if (auto* pf = o.get("ccPortFree"))
        for (std::size_t k = 0; k < pf->size() && k < e.ccPortFree_.size(); ++k) e.ccPortFree_[k] = (*pf)[k].asInt();
    if (auto* mo = o.get("modulation")) {
        if (auto* mac = mo->get("macros")) for (std::size_t k = 0; k < mac->size() && k < static_cast<std::size_t>(kMacroCount); ++k) e.macros_[k] = static_cast<int>((*mac)[k].asInt());
        if (auto* lfo = mo->get("macroMods"))
            for (std::size_t k = 0; k < lfo->size() && k < static_cast<std::size_t>(kMacroCount); ++k)
                if ((*lfo)[k].size() == 3) {
                    MacroMod& m = e.macroMod_[k];
                    m.shape = static_cast<ModShape>(std::clamp<int64_t>((*lfo)[k][0].asInt(), 0, static_cast<int>(ModShape::Smooth)));
                    m.period = std::max<int64_t>(0, (*lfo)[k][1].asInt());
                    m.depthPermille = static_cast<int>(std::clamp<int64_t>((*lfo)[k][2].asInt(), -1000, 1000));
                }
        if (auto* env = mo->get("envelopes")) for (std::size_t k = 0; k < env->size() && k < e.scene_.mod.sources.size(); ++k) e.envTrig_[k] = (*env)[k].asInt();
    }
    if (auto* acts = o.get("harmonyActions"))
        for (const auto& a : acts->items()) {
            if (a.size() < 4 || e.hactions_.size() >= e.hactions_.capacity()) continue;
            e.hactions_.push_back({a.items()[0].asInt(), static_cast<CommandType>(a.items()[1].asInt()),
                                   static_cast<int32_t>(a.items()[2].asInt()), static_cast<int32_t>(a.items()[3].asInt()),
                                   a.size() > 4 && a.items()[4].asInt() != 0});
        }
    if (auto* in = o.get("input")) {
        e.inbox_.clear();
        if (auto* ib = in->get("inbox"))
            for (const auto& x : ib->items())
                if (x.size() == 5 && !e.inbox_.full())
                    e.inbox_.push_back({x[0].asInt(), static_cast<uint8_t>(x[1].asInt()), static_cast<uint8_t>(x[2].asInt()), static_cast<uint8_t>(x[3].asInt()), static_cast<uint8_t>(x[4].asInt())});
        if (auto* hd = in->get("held"))
            for (std::size_t k = 0; k < hd->size() && k < e.inHeld_.size(); ++k) readU64((*hd)[k], e.inHeld_[k]);
        if (auto* lc = in->get("lastChord")) e.inLastChord_ = lc->asInt();
        if (auto* l = in->get("learn"); l && l->size() == 3)
            e.learn_ = {(*l)[0].asInt() != 0, static_cast<InputTarget>((*l)[1].asInt()), static_cast<int8_t>((*l)[2].asInt())};
        if (auto* bs = in->get("bindings")) {
            e.binds_.clear();
            for (const auto& b : bs->items()) {
                if (b.size() != 10 || e.binds_.full()) continue;
                e.binds_.push_back({static_cast<uint8_t>(b[0].asInt()), static_cast<int8_t>(b[1].asInt()), static_cast<int8_t>(b[2].asInt()),
                                    static_cast<InputTarget>(b[3].asInt()), static_cast<int8_t>(b[4].asInt()), static_cast<int>(b[5].asInt()),
                                    static_cast<int>(b[6].asInt()), b[7].asInt() != 0, b[8].asInt() != 0, static_cast<int>(b[9].asInt())});
            }
        }
    }
    if (auto* h = o.get("harmonyPending")) {          // an older saved state: a key change waiting for its bar
        const HarmonicContext k = ctxFrom(*h);
        e.hactions_.push_back({num(*h, "time"), CommandType::SetHarmony, k.tonic, k.scaleIndex});
    }
    for (std::size_t i = 0; i < vs->size(); ++i) {
        const Json& x = (*vs)[i];
        int idx = e.voiceIndex(gets(x, "id", ""));
        if (idx < 0) return fail("runtime state names unknown voice '" + gets(x, "id", "") + "'");
        Voice& v = voices(e)[static_cast<std::size_t>(idx)];
        if (auto* l = x.get("live")) {
            v.cfg.muted = getb(*l, "muted", v.cfg.muted);
            v.cfg.turing.knob = v.mb.knob = geti(*l, "turingKnob", v.cfg.turing.knob);
            if (auto* b = l->get("turingBitLocks")) readU64(*b, v.cfg.turing.bitLocks);
            v.cfg.euclid.pulses = v.mb.pulses = geti(*l, "euclidPulses", v.cfg.euclid.pulses);
        }
        if (auto* r = x.get("rng")) {
            v.rGen.setCounter(static_cast<uint64_t>(num(*r, "generate")));
            if (auto* fc = r->get("fit")) v.rFit.setCounter(static_cast<uint64_t>(fc->asInt()));
            v.rMutWhen.setCounter(static_cast<uint64_t>(num(*r, "mutationWhen")));
            v.rMutWhat.setCounter(static_cast<uint64_t>(num(*r, "mutationWhat")));
            v.rProb.setCounter(static_cast<uint64_t>(num(*r, "probability")));
            v.rTuring.setCounter(static_cast<uint64_t>(num(*r, "turing")));
        }
        if (auto* c = x.get("clock"); c && c->size() == 5) {
            v.clock.anchorMaster = (*c)[0].asInt(); v.clock.anchorVoice = (*c)[1].asInt();
            v.clock.rateNum = (*c)[2].asInt(); v.clock.rateDen = (*c)[3].asInt(); v.clock.shift = (*c)[4].asInt();
            if (v.clock.rateNum <= 0 || v.clock.rateDen <= 0) return fail("bad voice clock");
        }
        if (auto* p = x.get("positions"); p && p->size() == 5) {
            auto pos = [&](std::size_t k) { return static_cast<int>(std::clamp<int64_t>((*p)[k].asInt(), 0, 1 << 30)); };   // never negative
            v.rpos = pos(0); v.ppos = pos(1); v.vpos = pos(2); v.apos = pos(3); v.prpos = pos(4);
        }
        v.stepIndex = num(x, "stepIndex");
        if (auto* ec = x.get("eventCount")) v.eventCount = static_cast<uint32_t>(ec->asInt());
        v.nextVoiceTime = num(x, "nextVoiceTime");
        v.lastStepMaster = num(x, "lastStepMaster");
        v.cycles = num(x, "cycles");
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
            if (t->size() > 5) v.heldSrc = static_cast<int>((*t)[5].asInt());
        }
        if (auto* p2 = x.get("p2")) {
            if (auto* a = p2->get("pendulum"); a && a->size() == 9) {
                v.pendPos = static_cast<int>((*a)[0].asInt()); v.pendDir = static_cast<int>((*a)[1].asInt());
                v.pendHold = static_cast<int>((*a)[2].asInt()); v.pendCenter = static_cast<int>((*a)[3].asInt());
                v.pendCenterIdx = static_cast<int>((*a)[4].asInt()); v.pendBreathe = static_cast<int>((*a)[5].asInt());
                v.pendAmpPermille = static_cast<int32_t>((*a)[6].asInt()); v.pendSwings = static_cast<uint32_t>((*a)[7].asInt());
                v.pendStarted = (*a)[8].asInt() != 0;
            }
            if (auto* a = p2->get("addCount")) { v.addCount.clear(); for (const auto& q : a->items()) v.addCount.push_back(static_cast<uint8_t>(q.asInt())); }
            if (auto* a = p2->get("additive"); a && a->size() == 3) {
                v.addStage = static_cast<uint32_t>((*a)[0].asInt()); v.addRepeat = static_cast<uint32_t>((*a)[1].asInt());
                v.addPhase = static_cast<uint8_t>((*a)[2].asInt());
            }
            v.canonPending.clear();
            if (auto* a = p2->get("canonPending")) for (const auto& e : a->items()) {
                if (e.size() != 6 || v.canonPending.full()) continue;
                v.canonPending.push_back({e[0].asInt(), e[1].asInt(), e[2].asInt(), static_cast<int16_t>(e[3].asInt()),
                                          static_cast<uint8_t>(e[4].asInt()), static_cast<uint8_t>(e[5].asInt())});
            }
            v.canonHistory.clear();
            if (auto* a = p2->get("canonHistory")) for (const auto& q : a->items()) v.canonHistory.push(static_cast<int16_t>(q.asInt()));
            if (auto* a = p2->get("canonCount")) v.canonCount = static_cast<uint32_t>(a->asInt());
            v.chordPrev.clear();
            if (auto* a = p2->get("chordPrev")) for (const auto& q : a->items()) v.chordPrev.push_back(static_cast<int>(q.asInt()));
            if (auto* a = p2->get("chordStep")) v.chordStep = static_cast<uint32_t>(a->asInt());
            if (auto* a = p2->get("follow")) e.applyFollow(v.cfg, static_cast<int>(a->asInt()));
            if (auto* a = p2->get("counterpoint"); a && a->size() >= 10) {
                auto at = [&](std::size_t k) { return a->items()[k].asInt(); };
                v.cp.prev = static_cast<int>(at(0)); v.cp.lastInterval = static_cast<int>(at(1)); v.cp.prevSource = static_cast<int>(at(2));
                v.cp.prevDissonant = at(3) != 0; v.cp.parallelRun = static_cast<int>(at(4));
                for (std::size_t k = 0; k < 4; ++k) v.cpSrc[k] = static_cast<int16_t>(at(5 + k));
                v.rChoice.setCounter(static_cast<uint64_t>(at(9)));
            }
            if (auto* a = p2->get("mod"); a && a->size() >= 4) {    // values held until their next boundary
                v.modBar = (*a)[0].asInt() < 0 ? INT64_MIN : (*a)[0].asInt();
                v.cfg.octave = static_cast<int>((*a)[1].asInt());
                v.cfg.cp.rules.strictness = static_cast<Strictness>(clampv(static_cast<int>((*a)[2].asInt()), 0, 3));
                v.cfg.euclid.pulses = static_cast<int>((*a)[3].asInt());
            }
            if (auto* a = p2->get("perform"); a && a->size() >= 3) {
                v.humanWalk = static_cast<int32_t>((*a)[0].asInt());
                v.rHuman.setCounter(static_cast<uint64_t>((*a)[1].asInt()));
                v.rRatchet.setCounter(static_cast<uint64_t>((*a)[2].asInt()));
                if (a->size() >= 4) v.rFill.setCounter(static_cast<uint64_t>((*a)[3].asInt()));
            }
            if (auto* mo = p2->get("motif")) {
                auto seq = [](const Json* a, MotifSeq& m) {
                    m.clear();
                    if (a) for (const auto& e : a->items()) if (e.size() == 3) m.push_back({static_cast<int16_t>(e[0].asInt()), static_cast<uint16_t>(e[1].asInt()), e[2].asInt() != 0});
                };
                if (auto* st = mo->get("state"); st && st->size() == 8) {
                    v.rMotif.setCounter(static_cast<uint64_t>((*st)[0].asInt())); v.motifPhrase = static_cast<uint32_t>((*st)[1].asInt());
                    v.motifLastOp = static_cast<int8_t>((*st)[2].asInt()); v.motifReturn = (*st)[3].asInt() != 0;
                    v.cfg.motif.locked = (*st)[4].asInt() != 0; v.cfg.motif.developPermille = static_cast<int>((*st)[5].asInt());
                    v.cfg.motif.silencePermille = static_cast<int>((*st)[6].asInt()); v.motifAway = static_cast<int>((*st)[7].asInt());
                }
                auto seqs = [&](const Json* a, FixedVector<MotifSeq, kMaxMotifs>& ms) {
                    if (!a) return;
                    ms.clear();
                    for (const auto& e : a->items()) if (!ms.full()) { MotifSeq m; seq(&e, m); ms.push_back(m); }
                };
                seqs(mo->get("original"), v.motifOrig); seqs(mo->get("current"), v.motifCur);
                seq(mo->get("phrase"), v.motifPhraseSeq); seq(mo->get("variant"), v.motifVariant);
                v.motifMode = v.motifVariantMode = -1; v.motifHarm.clear(); v.motifVariantHarm.clear();
                if (auto* md = mo->get("modes"); md && md->size() == 2) { v.motifMode = static_cast<int8_t>((*md)[0].asInt()); v.motifVariantMode = static_cast<int8_t>((*md)[1].asInt()); }
                auto harm = [](const Json* a, FixedVector<int8_t, kMaxMotif>& h) { if (a) for (const auto& x : a->items()) if (!h.full()) h.push_back(static_cast<int8_t>(x.asInt())); };
                harm(mo->get("harm"), v.motifHarm); harm(mo->get("variantHarm"), v.motifVariantHarm);
                v.motifSlot = static_cast<int8_t>(clampv(static_cast<int>(geti(*mo, "slot", 0)), 0, std::max(0, static_cast<int>(v.motifOrig.size()) - 1)));
            }
            v.heard.clear(); v.take.clear(); v.takePeriod = v.takeStart = 0; v.takeCycle = 0; v.takeNext = 0; v.takePlaying = false;
            if (auto* mk = p2->get("markov")) {
                auto table = [](const Json* a, MarkovTable& t) {
                    t.clear();
                    if (a) for (const auto& row : a->items()) {
                        if (row.size() < 1 || t.rows.full()) continue;
                        MarkovRow r; r.ctx = static_cast<uint16_t>(row[0].asInt());
                        for (std::size_t k = 1; k + 1 < row.size(); k += 2) {
                            const int i = static_cast<int>(row[k].asInt());
                            if (i < 0 || i >= kMarkovStates) continue;
                            r.n[static_cast<std::size_t>(i)] = static_cast<uint16_t>(row[k + 1].asInt());
                            r.total += r.n[static_cast<std::size_t>(i)];
                        }
                        t.rows.push_back(r);
                    }
                };
                auto hist = [](const Json* a, MarkovHist& h) {
                    if (a && a->size() == 4) { h.p1 = static_cast<int8_t>((*a)[0].asInt()); h.p2 = static_cast<int8_t>((*a)[1].asInt()); h.r1 = static_cast<int8_t>((*a)[2].asInt()); h.r2 = static_cast<int8_t>((*a)[3].asInt()); }
                };
                if (auto* st = mk->get("state"); st && st->size() == 5) {
                    v.rMarkov.setCounter(static_cast<uint64_t>((*st)[0].asInt())); v.mkSeen = (*st)[1].asInt(); v.mkListening = (*st)[2].asInt() != 0;
                    v.cfg.markov.changePermille = static_cast<int>((*st)[3].asInt()); v.mk.learned = static_cast<uint32_t>((*st)[4].asInt());
                }
                hist(mk->get("gen"), v.mkGen); hist(mk->get("hear"), v.mkHear);
                if (auto* pe = mk->get("pend"); pe && pe->size() == 6) {
                    v.mkPend.on = (*pe)[0].asInt(); v.mkPend.len = (*pe)[1].asInt(); v.mkPend.pitch = static_cast<uint8_t>((*pe)[2].asInt()); v.mkPend.vel = static_cast<uint8_t>((*pe)[3].asInt());
                    v.mkShift = static_cast<int8_t>((*pe)[4].asInt()); v.mkShiftSet = (*pe)[5].asInt() != 0;
                }
                table(mk->get("pitch"), v.mk.pitch); table(mk->get("rhythm"), v.mk.rhythm);
            }
            if (auto* ca = p2->get("cellular")) {
                if (auto* st = ca->get("state"); st && st->size() == 3) { v.rCell.setCounter(static_cast<uint64_t>((*st)[0].asInt())); v.caGen = static_cast<uint32_t>((*st)[1].asInt()); v.caReseeds = static_cast<uint32_t>((*st)[2].asInt()); }
                if (auto* rs = ca->get("rows")) for (std::size_t r = 0; r < rs->size() && r < static_cast<std::size_t>(kMaxCellRows); ++r) v.caRows[r] = static_cast<uint64_t>((*rs)[r].asInt());
                v.caSeen.clear();
                if (auto* se = ca->get("seen")) for (const auto& x : se->items()) v.caSeen.push(static_cast<uint64_t>(x.asInt()));
            }
            if (auto* tk = p2->get("take")) {
                auto note = [](const Json& a) { TakeNote n; if (a.size() == 5) { n.on = a[0].asInt(); n.len = a[1].asInt(); n.token = static_cast<uint32_t>(a[2].asInt()); n.pitch = static_cast<uint8_t>(a[3].asInt()); n.vel = static_cast<uint8_t>(a[4].asInt()); } return n; };
                if (auto* h = tk->get("heard")) for (const auto& a : h->items()) v.heard.push(note(a));
                if (auto* ns = tk->get("notes")) for (const auto& a : ns->items()) if (!v.take.full()) v.take.push_back(note(a));
                if (auto* s = tk->get("state"); s && s->size() == 5) {
                    v.takePeriod = (*s)[0].asInt(); v.takeStart = (*s)[1].asInt(); v.takeCycle = static_cast<uint32_t>((*s)[2].asInt());
                    v.takeNext = static_cast<uint16_t>(std::min<int64_t>((*s)[3].asInt(), v.take.empty() ? 0 : static_cast<int64_t>(v.take.size()) - 1));
                    v.takePlaying = (*s)[4].asInt() != 0;
                }
            }
            v.ornHeard.fill(WrittenOrn{});
            if (auto* rl = p2->get("resolutionLive"); rl && rl->size() == 2) {
                for (int k = 0; k < 2; ++k) e.resLive_[static_cast<std::size_t>(v.index)][static_cast<std::size_t>(k)] = static_cast<int>((*rl)[static_cast<std::size_t>(k)].asInt());
                e.applyResolutionLive(v);
            }
            if (auto* h = p2->get("ornHeard")) for (const auto& x : h->items())
                if (x.size() == 2) { const int i = static_cast<int>(x[0].asInt()); if (i >= 0 && i < kMaxSteps) v.ornHeard[static_cast<std::size_t>(i)] = writtenOrnFrom(x[1]); }
            if (auto* a = p2->get("ornament"); a && a->size() >= 5) {
                v.rOrn.setCounter(static_cast<uint64_t>((*a)[0].asInt()));
                v.ornPrev = static_cast<int>((*a)[1].asInt()); v.ornEpoch = static_cast<int32_t>((*a)[2].asInt());
                v.ornTargetAt = (*a)[3].asInt(); v.ornTargetPitch = static_cast<int>((*a)[4].asInt());
            }
            if (auto* a = p2->get("phasing"); a && a->size() >= 4) {
                v.phaseNext = (*a)[0].asInt(); v.phaseDone = static_cast<int32_t>((*a)[1].asInt());
                v.phaseStage = static_cast<uint8_t>((*a)[2].asInt()); v.phaseDir = static_cast<int8_t>((*a)[3].asInt());
                if (a->size() >= 6) { v.phaseSeg = static_cast<uint8_t>((*a)[4].asInt()); v.phaseT0 = (*a)[5].asInt(); }
            }
        }
        v.droneHeld.clear(); v.droneTokens.clear();
        if (auto* d = x.get("droneHeld")) for (const auto& a : d->items()) if (a.size() == 2 && !v.droneHeld.full() && !v.droneTokens.full()) { v.droneHeld.push_back(static_cast<int8_t>(a[0].asInt())); v.droneTokens.push_back(static_cast<uint32_t>(a[1].asInt())); }
        v.liveHeld.clear();
        if (auto* lh = x.get("liveHeld"))
            for (const auto& a : lh->items())
                if (a.size() == 3 && !v.liveHeld.full()) v.liveHeld.push_back({static_cast<uint8_t>(a[0].asInt()), static_cast<uint8_t>(a[1].asInt()), static_cast<uint32_t>(a[2].asInt())});
        v.droneEpoch = geti(x, "droneEpoch", 0);
        if (auto* m = x.get("memory")) {
            const Json* og = m->get("original"); const Json* cu = m->get("current");
            if (!og || !cu) return fail("a voice's memory needs its original and current patterns");
            Pattern orig = patternFrom(*og);
            v.mem.establish(orig);
            v.mem.currentMutable() = patternFrom(*cu);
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
        if (a[5].asInt() < 0 || a[5].asInt() >= kMaxPortsMidi || a[6].asInt() < 0 || a[6].asInt() > 15 || a[7].asInt() < 0 || a[7].asInt() > 127 ||
            a[9].asInt() < -1 || a[9].asInt() >= 2 * kMaxVoices) return fail("bad pending event");
        if (!e.heap_.push(pe)) return fail("too many pending events");
    }
    e.owners_ = NoteOwnership{};
    e.owners_.policy = e.scene_.overlap;
    if (auto* ow = o.get("owners")) for (const auto& a : ow->items()) {
        // [port, channel, note, count, token] and, from December 2026, the voice that sounded it
        if ((a.size() != 5 && a.size() != 6) || a[0].asInt() < 0 || a[0].asInt() >= kMaxPortsMidi || a[1].asInt() < 0 || a[1].asInt() > 15 ||
            a[2].asInt() < 0 || a[2].asInt() > 127 || (a.size() == 6 && (a[5].asInt() < -1 || a[5].asInt() >= 2 * kMaxVoices)))
            return fail("bad note owner");
        auto& en = e.owners_.entry(static_cast<int>(a[0].asInt()), static_cast<int>(a[1].asInt()), static_cast<int>(a[2].asInt()));
        en.count = static_cast<uint16_t>(a[3].asInt()); en.token = static_cast<uint32_t>(a[4].asInt());
        en.voice = a.size() == 6 ? static_cast<int8_t>(a[5].asInt()) : -1;
    }
    return true;
}

Json saveRuntimeState(const Engine& e) { return EngineAccess::save(e); }

Json takeJson(const Engine& e, int voice) {
    if (voice < 0 || voice >= static_cast<int>(e.scene().voices.size())) return Json();
    const Voice& v = e.voice(voice);
    if (v.takePeriod <= 0) return Json();
    Json t = Json::object(), ns = Json::array();
    t.set("bars", Json::integer(v.takePeriod / e.barLength()));
    auto ticks = [](MusicalTime x) { return x % kTick == 0 ? Json::integer(x / kTick) : Json::number(static_cast<double>(x) / static_cast<double>(kTick)); };
    for (const auto& n : v.take) { Json a = Json::array(); a.push(ticks(n.on)); a.push(ticks(n.len)); a.push(Json::integer(n.pitch)); a.push(Json::integer(n.vel)); ns.push(a); }
    t.set("notes", ns);
    return t;
}
bool loadRuntimeState(Engine& e, const Json& j, std::string* err) { return EngineAccess::load(e, j, err); }

} // namespace genseq

namespace genseq {
bool parsePerformance(const Json& j, const Engine& e, std::vector<TimedCommand>& out, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = "performance: " + m; return false; };
    if (!j.isArray()) return fail("a list of commands");
    for (const auto& x : j.items()) {
        if (!x.isObject()) return fail("each command is an object");
        const double bar = getd(x, "bar", 1.0), beat = getd(x, "beat", 1.0);
        if (bar < 1 || beat < 1) return fail("bar and beat count from 1");
        TimedCommand tc;
        tc.at = static_cast<MusicalTime>((bar - 1) * static_cast<double>(e.barLength()) + (beat - 1) * static_cast<double>(kQuarter) + 0.5);
        const std::string q = gets(x, "quantize", "now");
        HarmonyQuantize hq;
        if (q == "now") hq = HarmonyQuantize::Now;
        else if (q == "beat") hq = HarmonyQuantize::Beat;
        else if (q == "bar") hq = HarmonyQuantize::Bar;
        else if (q == "chord") hq = HarmonyQuantize::Chord;
        else if (q == "phrase") hq = HarmonyQuantize::Phrase;
        else return fail("quantize must be now|beat|bar|chord|phrase");
        const std::string d = gets(x, "do", "");
        if (d == "advance") tc.cmd = cmdHarmonyAdvance(hq);
        else if (d == "hold") tc.cmd = cmdHarmonyHold(hq);
        else if (d == "resume") tc.cmd = cmdHarmonyResume(hq);
        else if (d == "resolve") tc.cmd = cmdHarmonyResolve(hq);
        else if (d == "select") { if (!cmdHarmonySelect(gets(x, "chord", ""), hq, tc.cmd)) return fail("cannot read chord '" + gets(x, "chord", "") + "'"); }
        else if (d == "tension") tc.cmd = cmdHarmonyTension(getd(x, "value", -1.0));
        else if (d == "resolution") {                   // { "do": "resolution", "part": "melodic|harmonic|ornamental", "value": 0.3, "voice": "mel" }
            const std::string part = gets(x, "part", "");
            const int k = part == "melodic" ? 0 : part == "harmonic" ? 1 : part == "ornamental" ? 2 : -1;
            if (k < 0) return fail("resolution.part must be melodic, harmonic or ornamental");
            int v = -1;
            if (x.get("voice")) { v = e.voiceIndex(gets(x, "voice", "")); if (v < 0) return fail("resolution: unknown voice"); }
            tc.cmd = cmdResolution(static_cast<ResolutionPart>(k), getd(x, "value", -1.0), v);
        }
        else if (d == "gravity") tc.cmd = cmdGravity(getd(x, "value", -1.0));
        else if (d == "chromaticism") tc.cmd = cmdChromaticism(getd(x, "value", -1.0));
        else if (d == "tensionBudget") tc.cmd = x.get("value") && x.get("value")->isString() && x.get("value")->asString() == "none" ? cmdTensionBudget(-2) : cmdTensionBudget(getd(x, "value", -1.0));
        else if (d == "macro") {
            const int k = macroIndex(gets(x, "macro", ""));
            const double val = getd(x, "value", 0.5);
            if (k < 0) return fail("unknown macro '" + gets(x, "macro", "") + "'");
            if (val < 0 || val > 1) return fail("macro value 0 … 1");
            tc.cmd = cmdSetMacro(static_cast<Macro>(k), val);
        }
        else if (d == "rate") { const double r = getd(x, "value", 1.0); if (r < 0.125 || r > 8) return fail("rate 0.125 … 8"); tc.cmd = cmdHarmonyRate(r); }
        else if (d == "key") {
            int pc = e.harmony().tonic;
            if (auto* t = x.get("tonic")) { if (!t->isString() || !parsePitchClass(t->asString(), pc)) return fail("bad tonic"); }
            const int si = ScaleLibrary::builtin().indexOf(gets(x, "scale", "major"));
            if (si < 0) return fail("unknown scale");
            tc.cmd = cmdSetKey(pc, si, hq);
        } else if (d == "follow") {
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0) return fail("unknown voice '" + gets(x, "voice", "") + "'");
            int f;
            const Json* m = x.get("mode");
            if (!m || !parseFollow(*m, f, false)) return fail("follow mode must be root|tones|key|fixed");
            tc.cmd = cmdChordFollow(v, static_cast<ChordFollow>(f));
        } else if (d == "take" || d == "takeRelease" || d == "takeAgain") {   // capture the last bars as a take; release; play it again
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0) return fail(d + " needs a voice");
            const int bars = static_cast<int>(geti(x, "bars", 1));
            if (d == "take" && (bars < 1 || bars > 64)) return fail("take: bars 1–64");
            tc.cmd = cmdTake(v, d == "take" ? bars : d == "takeRelease" ? 0 : -1);
        } else if (d == "markovForget" || d == "markovClear" || d == "markovLearn" || d == "markovListen") {
            // forget what was learned since the start; forget everything; learn the last bars of a voice now; listen on/off
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0) return fail(d + " needs a voice");
            if (d == "markovLearn") {
                const int f = e.voiceIndex(gets(x, "from", ""));
                if (f < 0) return fail("markovLearn needs \"from\": a voice");
                const int bars = static_cast<int>(geti(x, "bars", 4));
                if (bars < 1 || bars > 64) return fail("markovLearn: bars 1–64");
                tc.cmd = cmdMarkov(v, MarkovOp::Learn, f, bars);
            } else if (d == "markovListen") tc.cmd = cmdMarkov(v, MarkovOp::Listen, getd(x, "value", 1) != 0 ? 1 : 0);
            else tc.cmd = cmdMarkov(v, d == "markovForget" ? MarkovOp::Forget : MarkovOp::Clear);
        } else if (d == "form") {                        // go to a section of the long form at the next bar line
            const Json* to = x.get("section");
            int k = -1;
            if (to && to->isNumber()) k = static_cast<int>(to->asInt()) - 1;
            else if (to && to->isString()) {
                const auto& secs = e.scene().form.sections;
                for (std::size_t i = 0; i < secs.size(); ++i) if (secs[i].name == to->asString()) k = static_cast<int>(i);
                if (k < 0) return fail("form: unknown section '" + to->asString() + "'");
            }
            tc.cmd = cmdFormGoto(k);
        } else if (d == "macroLfo") {                    // { "do": "macroLfo", "macro": "density" | "all", "shape", "period", "depth" }; depth 0: off
            const std::string m = gets(x, "macro", "all");
            const int k = m == "all" ? -1 : macroIndex(m);
            if (m != "all" && k < 0) return fail("macroLfo: unknown macro '" + m + "' (or \"all\")");
            MacroMod mm; std::string why;
            if (!parseMacroLfo(x, e.scene().barTime(), mm, why)) return fail("macroLfo: " + why);
            tc.cmd = cmdMacroMod(k, mm.shape, mm.period, mm.depthPermille / 1000.0);
        } else if (d == "autoRecord" || d == "autoStop" || d == "autoPlay" || d == "autoClear") {   // automation lanes
            const std::string m = gets(x, "macro", "all");
            const int k = m == "all" ? -1 : macroIndex(m);
            if (m != "all" && k < 0) return fail(d + ": unknown macro '" + m + "' (or \"all\")");
            if (d == "autoRecord") {
                const int bars = static_cast<int>(geti(x, "bars", 4));
                if (bars < 1 || bars > 256) return fail("autoRecord: bars 1–256");
                tc.cmd = cmdAutoRecord(k, bars);
            } else tc.cmd = cmdAutoLane(k, d == "autoStop" ? AutoOp::Stop : d == "autoPlay" ? AutoOp::Play : AutoOp::Clear);
        } else if (d == "record") {                      // the last bars a voice sounded become a voice's pattern
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0) return fail("record needs a voice");
            const std::string from = gets(x, "from", "");
            const int f = from.empty() ? -1 : e.voiceIndex(from);
            if (!from.empty() && f < 0) return fail("record: unknown voice '" + from + "'");
            const int bars = static_cast<int>(geti(x, "bars", 2));
            if (bars < 1 || bars > 64) return fail("record: bars 1–64");
            tc.cmd = cmdRecordPattern(v, f, bars);
        } else if (d == "ornamentCommit" || d == "ornamentFree") {
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0) return fail(d + " needs a voice");
            tc.cmd = cmdOrnamentCommit(v, d == "ornamentCommit");
        } else if (d == "motifLock" || d == "motifFree" || d == "motifReturn") {
            const int v = e.voiceIndex(gets(x, "voice", ""));
            if (v < 0 || e.scene().voices[static_cast<std::size_t>(v)].engine != EngineType::Motif) return fail(d + " needs a motif voice");
            tc.cmd = d == "motifReturn" ? cmdMotifReturn(v) : cmdMotifLock(v, d == "motifLock");
        } else if (d == "play") {                       // notes on an input: a live voice, the keyboard harmony, a pad
            std::vector<int> notes;
            const Json* n = x.get("note");
            if (!n) return fail("play needs a note (or a list of notes)");
            if (n->isArray()) { for (const auto& y : n->items()) { int m; if (!readNote(y, m)) return fail("bad note"); notes.push_back(m); } }
            else { int m; if (!readNote(*n, m)) return fail("bad note"); notes.push_back(m); }
            MusicalTime len = kQuarter;
            if (auto* l = x.get("length")) { if (!l->isString() || !parseSpan(l->asString(), e.barLength(), len) || len <= 0) return fail("play.length: a note value such as \"1/4\""); }
            const int vel = geti(x, "velocity", 96), ch = geti(x, "channel", 1), port = geti(x, "port", 0);
            if (vel < 1 || vel > 127 || ch < 1 || ch > 16 || port < 0 || port >= kMaxPortsMidi) return fail("play: velocity 1 … 127, channel 1 … 16");
            const MusicalTime spread = static_cast<MusicalTime>(getd(x, "spread", 0.0) * static_cast<double>(kQuarter) * e.scene().bpm / 60000.0);   // ms between a chord's notes
            for (std::size_t k = 0; k < notes.size(); ++k) {
                const MusicalTime on = tc.at + spread * static_cast<MusicalTime>(k);
                out.push_back({on, {}, true, {on, static_cast<uint8_t>(port), static_cast<uint8_t>(0x90 | (ch - 1)), static_cast<uint8_t>(notes[k]), static_cast<uint8_t>(vel)}});
                out.push_back({tc.at + len, {}, true, {tc.at + len, static_cast<uint8_t>(port), static_cast<uint8_t>(0x80 | (ch - 1)), static_cast<uint8_t>(notes[k]), 0}});
            }
            continue;
        } else if (d == "transition") {                 // to another scene file
            tc.scenePath = gets(x, "scene", "");
            if (tc.scenePath.empty()) return fail("transition needs a scene file");
            tc.tx.quantize = static_cast<int32_t>(hq);
            if (!x.get("quantize")) tc.tx.quantize = static_cast<int32_t>(HarmonyQuantize::Bar);
            tc.tx.alignBars = geti(x, "align", 0);
            tc.tx.bars = geti(x, "bars", 4);
            if (tc.tx.bars < 0 || tc.tx.bars > 256 || tc.tx.alignBars < 0 || tc.tx.alignBars > 64) return fail("transition: bars 0 … 256, align 0 … 64");
            const double sw = getd(x, "switch", 0.5);
            if (sw < 0 || sw > 1) return fail("transition.switch: 0 … 1");
            tc.tx.switchPermille = static_cast<int>(sw * 1000 + 0.5);
            const std::string cv = gets(x, "curve", "smooth");
            if (cv == "smooth") tc.tx.curve = TransitionConfig::Curve::Smooth;
            else if (cv == "linear") tc.tx.curve = TransitionConfig::Curve::Linear;
            else return fail("transition.curve must be smooth|linear");
            tc.cmd = cmdBeginTransition();
        } else if (d == "cc") {
            const int n = geti(x, "cc", -1), v = geti(x, "value", -1), ch = geti(x, "channel", 1), port = geti(x, "port", 0);
            if (n < 0 || n > 119 || v < 0 || v > 127 || ch < 1 || ch > 16 || port < 0 || port >= kMaxPortsMidi) return fail("cc: cc 0 … 119, value 0 … 127, channel 1 … 16");
            out.push_back({tc.at, {}, true, {tc.at, static_cast<uint8_t>(port), static_cast<uint8_t>(0xB0 | (ch - 1)), static_cast<uint8_t>(n), static_cast<uint8_t>(v)}});
            continue;
        } else return fail("unknown command '" + d + "'");
        out.push_back(tc);
    }
    std::stable_sort(out.begin(), out.end(), [](const TimedCommand& a, const TimedCommand& b) { return a.at < b.at; });
    std::stable_sort(out.begin(), out.end(), [](const TimedCommand& a, const TimedCommand& b) { return a.at < b.at; });
    return true;
}
} // namespace genseq
