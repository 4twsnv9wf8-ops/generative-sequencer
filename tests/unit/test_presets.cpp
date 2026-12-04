// Preset browser support: variants (basedOn + merge patch), saving a variant, adding voices.
#include <algorithm>
#include "genseq/engine.hpp"
#include "genseq/scene.hpp"
#include "test.hpp"

using namespace genseq;

namespace {
std::string preset(const std::string& n) { return std::string(GENSEQ_SOURCE_DIR) + "/presets/" + n + ".json"; }
Json parsed(const char* text) { Json j; std::string e; if (!Json::parse(text, j, &e)) std::printf("  %s\n", e.c_str()); return j; }
const VoiceConfig* byId(const SceneConfig& sc, const std::string& id) {
    for (const auto& v : sc.voices) if (v.id == id) return &v;
    return nullptr;
}
}

TEST_CASE("variants: merge patch, voices merged by id") {
    Json base = parsed(R"({"tempo": 64, "gravity": {"amount": 0.5, "harmony": 0.0},
        "voices": [{"id": "a", "channel": 1, "chords": {"fit": "free", "voices": 4}}, {"id": "b", "channel": 2}]})");
    Json patch = parsed(R"({"tempo": 60, "gravity": {"harmony": null},
        "voices": [{"id": "a", "chords": {"fit": "strict"}}, {"id": "b", "remove": true}, {"id": "c", "channel": 3}]})");
    Json r = mergePatch(base, patch);
    CHECK_EQ(r.get("tempo")->asInt(), 60);
    CHECK(r.get("gravity")->get("harmony") == nullptr);
    CHECK(r.get("gravity")->get("amount") != nullptr);
    const Json& v = *r.get("voices");
    REQUIRE(v.size() == 2);
    CHECK(v[0].get("id")->asString() == "a");
    CHECK(v[0].get("chords")->get("fit")->asString() == "strict");
    CHECK_EQ(v[0].get("chords")->get("voices")->asInt(), 4);
    CHECK(v[1].get("id")->asString() == "c");

    // Saving a variant stores only what differs, and applying it gives the scene back.
    Json saved = variantPatch(base, r, "base");
    CHECK(saved.get("basedOn")->asString() == "base");
    CHECK(saved.get("voices") != nullptr);
    CHECK(saved.get("voices")->size() == 3);   // a patched, c added, b removed
    Json back = mergePatch(base, [&] { Json q = Json::object(); for (const auto& [k, x] : saved.members()) if (k != "basedOn") q.set(k, x); return q; }());
    CHECK(back.dump(0) == r.dump(0));
    // An unchanged scene saves as nothing but its base.
    CHECK(variantPatch(base, base, "base").size() == 1);
}

TEST_CASE("variants: a factory variant loads over its preset") {
    SceneConfig plain, strict;
    std::string err;
    REQUIRE(loadSceneFile(preset("satie_gnossienne"), plain, nullptr, &err));
    REQUIRE(loadSceneFile(preset("variants/gnossienne_strict"), strict, nullptr, &err));
    CHECK(strict.name == "Gnossienne, strict fit");
    REQUIRE(byId(strict, "acc") && byId(plain, "acc"));
    CHECK_EQ(byId(plain, "acc")->chords.fitPermille, 0);
    CHECK_EQ(byId(strict, "acc")->chords.fitPermille, 1000);
    CHECK_EQ(strict.voices.size(), plain.voices.size());
    CHECK(strict.bpm == plain.bpm);
    SceneConfig varied;
    REQUIRE(loadSceneFile(preset("variants/ogive_varied"), varied, nullptr, &err));
    REQUIRE(byId(varied, "chant"));
    CHECK(byId(varied, "chant")->motif.developPermille > 0);
    // A missing base is an error that names it.
    Json j;
    CHECK(!resolveSceneFile(preset("variants/does_not_exist"), j, &err));
}

TEST_CASE("add voices: ids and channels that clash are moved, references follow") {
    Json scene, other;
    std::string err;
    REQUIRE(resolveSceneFile(preset("satie_gnossienne"), scene, &err));
    REQUIRE(resolveSceneFile(preset("satie_gnossienne"), other, &err));
    Json out;
    std::vector<std::string> notes;
    REQUIRE(addVoices(scene, other, out, &notes, &err));
    const Json& v = *out.get("voices");
    REQUIRE(v.size() == 4);
    CHECK(v[2].get("id")->asString() == "acc2");
    CHECK(v[3].get("id")->asString() == "mel2");
    CHECK(v[2].get("chords")->get("collection")->asString() == "mel2");   // the added chords fit the added melody
    CHECK(v[2].get("name")->asString() == "Accompaniment");
    CHECK(v[2].get("channel")->asInt() != v[0].get("channel")->asInt());
    CHECK(v[3].get("channel")->asInt() != v[1].get("channel")->asInt());
    CHECK(!notes.empty());
    SceneConfig sc;
    REQUIRE(parseScene(out, sc, &err));
    CHECK_EQ(sc.voices.size(), 4u);
    // Too many voices is refused.
    Json big = out;
    for (int k = 0; k < 3; ++k) { Json o2; REQUIRE(addVoices(big, out, o2, nullptr, &err)); big = o2; }
    Json o3;
    CHECK(!addVoices(big, out, o3, nullptr, &err));
}
