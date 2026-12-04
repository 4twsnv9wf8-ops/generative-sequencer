// A scene file rewritten with what the musician set live (Save as): key, tempo, macros and their
// modulators, the scene-wide controls, and each voice's performance values, following and mute.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "genseq/engine.hpp"
#include "genseq/host_c.h"
#include "genseq/json.hpp"
#include "genseq/scene.hpp"

namespace genseq {
namespace {

Json num(double x) { return Json::number(std::round(x * 1000.0) / 1000.0); }

// An object with every member of `o` but those named in `drop`.
Json without(const Json& o, std::initializer_list<const char*> drop) {
    Json out = Json::object();
    if (!o.isObject()) return out;
    for (const auto& [k, v] : o.members()) {
        bool skip = false;
        for (const char* d : drop) skip |= k == d;
        if (!skip) out.set(k, v);
    }
    return out;
}

const char* kShapes[] = {"sine", "triangle", "ramp", "ramp-down", "square", "random", "smooth"};
const char* kFollow[] = {"key", "root", "tones", "fixed"};
const char* kPcNames[] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

std::string beats(double b) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g beats", b);
    return buf;
}

} // namespace

Json sceneWithLive(const Json& scene, const gs_snapshot& s, const std::string& name) {
    Json out = without(scene, {"name", "tempo", "tonic", "scale", "macros", "voices", "gravity", "chromaticism", "harmony"});
    // the order of the members is kept for those that stay; the rewritten ones come after
    out.set("name", Json::string(name));
    out.set("tempo", num(s.bpm));
    out.set("tonic", Json::string(kPcNames[((s.tonic % 12) + 12) % 12]));
    const auto& lib = ScaleLibrary::builtin();
    out.set("scale", Json::string(s.scale >= 0 && s.scale < lib.size() ? lib.at(s.scale).key : "major"));

    Json macros = Json::object();
    const Json* old = scene.get("macros");
    for (int k = 0; k < kMacroCount; ++k) {
        const Json* was = old ? old->get(macroName(k)) : nullptr;
        Json m = was && was->isObject() ? without(*was, {"value", "lfo"}) : Json::object();
        m.set("value", num(s.macros[k] / 1000.0));
        if (s.lfo_depth[k] != 0 && s.lfo_beats[k] > 0) {
            Json lfo = Json::object();
            lfo.set("shape", Json::string(kShapes[std::min<int>(s.lfo_shape[k], 6)]));
            lfo.set("period", Json::string(beats(s.lfo_beats[k])));
            lfo.set("depth", num(s.lfo_depth[k] / 1000.0));
            m.set("lfo", lfo);
        }
        macros.set(macroName(k), m);
    }
    out.set("macros", macros);

    // Gravity: the amount now (none when off), keeping its anchor and pull.
    if (const Json* g = scene.get("gravity"); g && g->isObject()) {
        Json ng = without(*g, {"amount"});
        ng.set("amount", s.gravity < 0 ? Json::string("none") : num(s.gravity / 1000.0));
        out.set("gravity", ng);
    } else if (s.gravity >= 0) {
        out.set("gravity", num(s.gravity / 1000.0));
    } else if (g) {
        out.set("gravity", Json::string("none"));
    }
    if (s.chromaticism > 0 || s.tension_budget >= 0 || scene.get("chromaticism")) {
        Json ch = Json::object();
        ch.set("amount", num(std::max<int>(0, s.chromaticism) / 1000.0));
        if (s.tension_budget >= 0) ch.set("budget", num(s.tension_budget / 1000.0));
        out.set("chromaticism", ch);
    }
    if (const Json* h = scene.get("harmony"); h && h->isObject()) {
        Json nh = without(*h, {"tension"});
        if (s.harmony_tension >= 0) nh.set("tension", num(s.harmony_tension / 1000.0));
        else if (const Json* t = h->get("tension")) nh.set("tension", *t);
        out.set("harmony", nh);
    } else if (const Json* h2 = scene.get("harmony")) {
        out.set("harmony", *h2);
    }

    Json voices = Json::array();
    if (const Json* vs = scene.get("voices"); vs && vs->isArray()) {
        for (std::size_t i = 0; i < vs->size(); ++i) {
            const Json& v = (*vs)[i];
            if (i >= static_cast<std::size_t>(s.voice_count) || !v.isObject()) { voices.push(v); continue; }
            const gs_voice_state& o = s.voices[i];
            Json nv = without(v, {"muted", "density", "octave", "swing", "velocity", "gate", "chordFollow"});
            nv.set("muted", Json::boolean(o.muted != 0));
            if (o.density != 1000 || v.get("density")) nv.set("density", num(o.density / 1000.0));
            if (o.octave != 0 || v.get("octave")) nv.set("octave", Json::integer(o.octave));
            if (o.swing != 500 || v.get("swing")) nv.set("swing", num(o.swing / 1000.0));
            // velocity: the written range, moved by the offset
            int lo = 70, hi = 100;
            if (const Json* vel = v.get("velocity"); vel && vel->isArray() && vel->size() == 2) { lo = static_cast<int>((*vel)[0].asInt()); hi = static_cast<int>((*vel)[1].asInt()); }
            if (o.velocity != 0 || v.get("velocity")) {
                Json r = Json::array();
                r.push(Json::integer(std::clamp(lo + o.velocity, 1, 127)));
                r.push(Json::integer(std::clamp(hi + o.velocity, 1, 127)));
                nv.set("velocity", r);
            }
            // length: the written gate, scaled
            const Json* gate = v.get("gate");
            const double g = gate && gate->isNumber() ? gate->asDouble() : 0.5;
            if (o.length != 1000 || gate) nv.set("gate", num(std::clamp(g * o.length / 1000.0, 0.01, 2.0)));
            if (const Json* cf = v.get("chordFollow"); cf || o.follow != 0) {
                (void)cf;
                nv.set("chordFollow", Json::string(kFollow[std::clamp<int>(o.follow, 0, 3)]));
            }
            const auto et = static_cast<EngineType>(o.engine);
            if (et == EngineType::Euclidean) {
                const Json* e = v.get("euclid");
                Json ne = e && e->isObject() ? without(*e, {"pulses"}) : Json::object();
                ne.set("pulses", Json::integer(o.euclid_pulses));
                nv.set("euclid", ne);
            } else if (et == EngineType::Turing) {
                const Json* t = v.get("turing");
                Json nt = t && t->isObject() ? without(*t, {"knob"}) : Json::object();
                nt.set("knob", num(o.turing_knob / 1000.0));
                nv.set("turing", nt);
            }
            voices.push(nv);
        }
    }
    out.set("voices", voices);
    return out;
}

namespace {
// The strings anywhere in j.
void strings(const Json& j, std::vector<std::string>& out) {
    if (j.isString()) out.push_back(j.asString());
    else if (j.isArray()) for (const auto& x : j.items()) strings(x, out);
    else if (j.isObject()) for (const auto& [k, x] : j.members()) strings(x, out);
}
std::string vid(const Json& v) { const Json* id = v.get("id"); return id && id->isString() ? id->asString() : std::string(); }
} // namespace

bool sceneAddVoice(const Json& scene, const Json& from, const std::string& id, Json& out, std::string* err) {
    const Json* fv = from.get("voices");
    if (!fv || !fv->isArray()) { if (err) *err = "that scene has no voices"; return false; }
    // the voice, and every voice it names (a source, a leader), and theirs
    std::vector<std::string> want{id};
    for (std::size_t k = 0; k < want.size(); ++k) {
        for (const auto& v : fv->items()) {
            if (vid(v) != want[k]) continue;
            std::vector<std::string> ss;
            strings(v, ss);
            for (const auto& s : ss)
                for (const auto& o : fv->items())
                    if (vid(o) == s && s != want[k] && std::find(want.begin(), want.end(), s) == want.end()) want.push_back(s);
        }
    }
    Json picked = Json::object(), list = Json::array();
    for (const auto& v : fv->items()) if (std::find(want.begin(), want.end(), vid(v)) != want.end()) list.push(v);
    if (list.size() == 0) { if (err) *err = "no voice '" + id + "' there"; return false; }
    picked.set("voices", list);
    return addVoices(scene, picked, out, nullptr, err);
}

bool sceneRemoveVoice(const Json& scene, const std::string& id, Json& out, std::string* err) {
    const Json* sv = scene.get("voices");
    if (!sv || !sv->isArray()) { if (err) *err = "no voices"; return false; }
    if (sv->size() <= 1) { if (err) *err = "a scene keeps at least one voice"; return false; }
    Json list = Json::array();
    for (const auto& v : sv->items()) {
        if (vid(v) == id) continue;
        std::vector<std::string> ss;
        strings(v, ss);
        if (std::find(ss.begin(), ss.end(), id) != ss.end()) { if (err) *err = "“" + vid(v) + "” follows this voice: remove that first"; return false; }
        list.push(v);
    }
    out = Json::object();
    for (const auto& [k, x] : scene.members()) {
        if (k == "voices") { out.set(k, list); continue; }
        if (k == "form" && x.isObject()) {               // the form no longer brings it in or out
            Json f = Json::object();
            for (const auto& [fk, fx] : x.members()) {
                if (fk != "sections" || !fx.isArray()) { f.set(fk, fx); continue; }
                Json secs = Json::array();
                for (const auto& sec : fx.items()) {
                    Json ns = Json::object();
                    for (const auto& [sk, sx] : sec.members()) {
                        if (sk != "mute" && sk != "unmute") { ns.set(sk, sx); continue; }
                        Json ids = Json::array();
                        if (sx.isString()) { if (sx.asString() != id) ids.push(sx); }
                        else for (const auto& i : sx.items()) if (!(i.isString() && i.asString() == id)) ids.push(i);
                        if (ids.size()) ns.set(sk, ids);
                    }
                    secs.push(ns);
                }
                f.set(fk, secs);
            }
            out.set(k, f);
            continue;
        }
        out.set(k, x);
    }
    return true;
}

} // namespace genseq

extern "C" {

namespace {
char* give(const genseq::Json& j, char* err, int err_len) {
    std::string why;
    genseq::SceneConfig check;
    if (!genseq::parseScene(j, check, &why)) {
        if (err && err_len > 0) { std::strncpy(err, why.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
        return nullptr;
    }
    const std::string text = j.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (r) std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}
char* failWith(const std::string& m, char* err, int err_len) {
    if (err && err_len > 0) { std::strncpy(err, m.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
    return nullptr;
}
}

char* gs_scene_add_voice(const char* scene, const char* from, const char* id, char* err, int err_len) {
    genseq::Json a, b, out;
    std::string why;
    if (!scene || !from || !id || !genseq::Json::parse(scene, a, &why) || !genseq::Json::parse(from, b, &why)) return failWith(why, err, err_len);
    if (!genseq::sceneAddVoice(a, b, id, out, &why)) return failWith(why, err, err_len);
    return give(out, err, err_len);
}

char* gs_scene_remove_voice(const char* scene, const char* id, char* err, int err_len) {
    genseq::Json a, out;
    std::string why;
    if (!scene || !id || !genseq::Json::parse(scene, a, &why)) return failWith(why, err, err_len);
    if (!genseq::sceneRemoveVoice(a, id, out, &why)) return failWith(why, err, err_len);
    return give(out, err, err_len);
}

char* gs_scene_new(const char* name, double bpm, int tonic, int scale, int beats_per_bar, const char* from, const char* id, char* err, int err_len) {
    genseq::Json s = genseq::Json::object();
    const auto& lib = genseq::ScaleLibrary::builtin();
    static const char* pcs[] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    s.set("name", genseq::Json::string(name ? name : "New scene"));
    s.set("tempo", genseq::Json::number(std::clamp(bpm, 20.0, 300.0)));
    s.set("beatsPerBar", genseq::Json::integer(std::clamp(beats_per_bar, 1, 32)));
    s.set("tonic", genseq::Json::string(pcs[((tonic % 12) + 12) % 12]));
    s.set("scale", genseq::Json::string(scale >= 0 && scale < lib.size() ? lib.at(scale).key : "major"));
    s.set("voices", genseq::Json::array());
    genseq::Json b, out;
    std::string why;
    if (!from || !id || !genseq::Json::parse(from, b, &why)) return failWith("a first voice: " + why, err, err_len);
    if (!genseq::sceneAddVoice(s, b, id, out, &why)) return failWith(why, err, err_len);
    return give(out, err, err_len);
}


char* gs_scene_with_live(const char* json, const gs_snapshot* snap, const char* name, char* err, int err_len) {
    auto fail = [&](const std::string& m) -> char* {
        if (err && err_len > 0) { std::strncpy(err, m.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
        return nullptr;
    };
    if (!json || !snap || !name) return fail("nothing to save");
    genseq::Json scene;
    std::string why;
    if (!genseq::Json::parse(json, scene, &why)) return fail(why);
    const genseq::Json out = genseq::sceneWithLive(scene, *snap, name);
    genseq::SceneConfig check;
    if (!genseq::parseScene(out, check, &why)) return fail("the saved scene would not load: " + why);
    const std::string text = out.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (!r) return fail("out of memory");
    std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}

char* gs_scene_resolve_file(const char* path, char* err, int err_len) {
    genseq::Json j;
    std::string why;
    if (!path || !genseq::resolveSceneFile(path, j, &why)) {
        if (err && err_len > 0) { std::strncpy(err, why.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
        return nullptr;
    }
    const std::string text = j.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (r) std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}

char* gs_scene_renamed(const char* json, const char* name) {
    genseq::Json j;
    if (!json || !name || !genseq::Json::parse(json, j) || !j.isObject()) return nullptr;
    j.set("name", genseq::Json::string(name));
    const std::string text = j.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (r) std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}

char* gs_scene_with_member(const char* json, const char* key, const char* value, char* err, int err_len) {
    auto fail = [&](const std::string& m) -> char* {
        if (err && err_len > 0) { std::strncpy(err, m.c_str(), static_cast<std::size_t>(err_len - 1)); err[err_len - 1] = 0; }
        return nullptr;
    };
    genseq::Json j, v;
    std::string why;
    if (!json || !key || !genseq::Json::parse(json, j, &why) || !j.isObject()) return fail("the scene: " + why);
    if (value && !genseq::Json::parse(value, v, &why)) return fail(std::string(key) + ": " + why);
    genseq::Json out = genseq::Json::object();
    bool done = false;
    for (const auto& [k, x] : j.members()) {
        if (k != key) { out.set(k, x); continue; }
        if (!v.isNull()) out.set(k, v);                  // in its place
        done = true;
    }
    if (!done && !v.isNull()) out.set(key, v);
    genseq::SceneConfig check;
    if (!genseq::parseScene(out, check, &why)) return fail(why);
    const std::string text = out.dump(2);
    char* r = static_cast<char*>(std::malloc(text.size() + 1));
    if (r) std::memcpy(r, text.c_str(), text.size() + 1);
    return r;
}

void gs_free(char* p) { std::free(p); }

}
