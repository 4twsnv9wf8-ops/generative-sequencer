// genseq — phrases as notation (see notation.hpp).
#include "genseq/notation.hpp"
#include <cstring>

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdarg>
#include <cstdio>
#include "genseq/pitch.hpp"

namespace genseq {
namespace {

constexpr int U = kNotationUnit;
constexpr int kWhole = 4 * kPhraseTPQ;
constexpr std::array<int, 7> kNat{0, 2, 4, 5, 7, 9, 11};
constexpr std::array<int, 7> kMajor{0, 2, 4, 5, 7, 9, 11};

HarmonicContext contextOf(const NotationKey& k) {
    const auto& lib = ScaleLibrary::builtin();
    HarmonicContext c;
    c.tonic = static_cast<int8_t>(floorMod(k.tonic, 12));
    const int i = k.scale >= 0 && k.scale < lib.size() ? k.scale : 0;
    c.scaleIndex = static_cast<int16_t>(i);
    c.scale = ScaleShape::fromSet(lib.at(i).pcs);
    return c;
}
int fifthsOfMajor(int pc) { const int f = floorMod(pc * 7, 12); return f > 6 ? f - 12 : f; }
int alterTo(int midi, int letter) { return floorMod(midi - kNat[static_cast<std::size_t>(letter)] + 6, 12) - 6; }

// Every pitch class spelled in a key signature: its own seven by their letters, the others as sharps in sharp keys
// and flats in flat keys (in C: C♯, E♭, F♯, G♯, B♭).
struct KeySpelling {
    std::array<int8_t, 12> letter{}, alter{};
    std::array<bool, 12> inKey{};
    std::array<int8_t, 7> keyAlter{};
    explicit KeySpelling(int fifths) {
        const int l0 = floorMod(4 * fifths, 7), k = floorMod(7 * fifths, 12);
        for (int i = 0; i < 7; ++i) {
            const int l = (l0 + i) % 7, pc = (k + kMajor[static_cast<std::size_t>(i)]) % 12;
            const auto upc = static_cast<std::size_t>(pc);
            letter[upc] = static_cast<int8_t>(l);
            alter[upc] = static_cast<int8_t>(alterTo(pc, l));
            inKey[upc] = true;
            keyAlter[static_cast<std::size_t>(l)] = alter[upc];
        }
        for (int pc = 0; pc < 12; ++pc) {
            const auto upc = static_cast<std::size_t>(pc);
            if (inKey[upc]) continue;
            const bool sharp = fifths > 0 || (fifths == 0 && (pc == 1 || pc == 6 || pc == 8));
            const auto below = static_cast<std::size_t>(floorMod(pc - 1, 12)), above = static_cast<std::size_t>(floorMod(pc + 1, 12));
            if ((sharp && inKey[below]) || !inKey[above]) { letter[upc] = letter[below]; alter[upc] = static_cast<int8_t>(alter[below] + 1); }
            else { letter[upc] = letter[above]; alter[upc] = static_cast<int8_t>(alter[above] - 1); }
        }
    }
};

struct Spelled { int8_t letter, octave, alter; };
Spelled spell(int midi, int degree, const HarmonicContext& ctx, const KeySpelling& ks) {
    int l = -1, a = 0;
    const auto tonic = static_cast<std::size_t>(floorMod(ctx.tonic, 12));
    if (ctx.scale.n == 7 && ks.inKey[tonic]) {                          // seven degrees, seven letters
        l = (ks.letter[tonic] + floorMod(degree, 7)) % 7;
        a = alterTo(midi, l);
        if (a < -2 || a > 2) l = -1;
    }
    if (l < 0) {
        const auto pc = static_cast<std::size_t>(floorMod(midi, 12));
        l = ks.letter[pc]; a = alterTo(midi, l);
    }
    const int oct = (midi - a - kNat[static_cast<std::size_t>(l)]) / 12 - 1;
    return {static_cast<int8_t>(l), static_cast<int8_t>(oct), static_cast<int8_t>(a)};
}

bool valueOf(int len, NoteType& t, uint8_t& dots) {
    for (int k = 0; k <= 6; ++k) {
        const int b = kWhole >> k;
        if (len == b) { t = static_cast<NoteType>(k); dots = 0; return true; }
        if (k < 6 && len == b + b / 2) { t = static_cast<NoteType>(k); dots = 1; return true; }
    }
    return false;
}

struct Meter { int beat, half, length; };
constexpr int kDottedQuarter = 3 * kPhraseTPQ / 2;
// A measure's beat: a quarter in x/4; in x/8 a dotted quarter where its eighths fall in threes, else an eighth.
int beatOf(int den, int length) {
    if (den == 4) return kPhraseTPQ;
    if (den == 8 && length % kDottedQuarter == 0) return kDottedQuarter;
    return kPhraseTPQ / 2;
}
bool fits(int s, int len, const Meter& m) {
    NoteType t; uint8_t d;
    if (!valueOf(len, t, d)) return false;
    const int base = kWhole >> static_cast<int>(t);
    if (len >= m.beat) {
        if (s % m.beat != 0) return false;
        if (m.beat == kDottedQuarter && len % m.beat != 0) return false;        // in 6/8, beats whole or not at all
        if (len >= kWhole && s != 0) return false;
        if (m.half && s % m.half != 0 && s < m.half && s + len > m.half) return false;   // the middle of the bar shows
        return true;
    }
    return s / m.beat == (s + len - 1) / m.beat && s % base == 0;
}
void split(int s, int e, const Meter& m, std::vector<std::pair<int, int>>& out) {
    if (e <= s) return;
    if (fits(s, e - s, m)) { out.push_back({s, e}); return; }
    std::array<int, 9> levels{};
    int n = 0;
    if (m.half) levels[static_cast<std::size_t>(n++)] = m.half;
    for (int l = m.beat; l >= U && n < 9; l = l == kDottedQuarter ? kPhraseTPQ / 2 : l / 2) levels[static_cast<std::size_t>(n++)] = l;
    for (int i = 0; i < n; ++i) {
        const int l = levels[static_cast<std::size_t>(i)];
        const int b = (s / l + 1) * l;
        if (b < e && (l != m.half || b == m.half)) { split(s, b, m, out); split(b, e, m, out); return; }
    }
    out.push_back({s, e});                                               // cannot happen on the grid; written as is
}

struct Span { int at, end; bool rest; int src; };

void notateNotes(const std::vector<PhraseNote>& notes, int length, int bar, int unit, const NotationKey& key, int registerBase, NStaff& out) {
    out = NStaff{};
    const HarmonicContext ctx = contextOf(key);
    out.fifths = static_cast<int8_t>(keyFifths(key));
    const KeySpelling ks(out.fifths);
    auto q = [](int x) { return (x + U / 2) / U * U; };
    length = std::max(U, q(length));
    bar = std::max(2 * U, q(bar));

    // the notes, on the grid, one at a time
    std::vector<Span> spans;
    std::vector<int16_t> midi(notes.size());
    long sum = 0; int counted = 0;
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const int at = q(notes[i].at);
        int end = q(notes[i].at + notes[i].len);
        if (i + 1 < notes.size()) end = std::min(end, q(notes[i + 1].at));
        end = std::min(end, length);
        if (end <= at) end = std::min(length, at + U);
        if (at >= length || end <= at || (!spans.empty() && at < spans.back().end)) continue;
        PitchRef r; r.degree = notes[i].degree; r.alteration = notes[i].alter;
        midi[i] = static_cast<int16_t>(realizePhrase(r, ctx, registerBase));
        sum += midi[i]; ++counted;
        const int from = spans.empty() ? 0 : spans.back().end;
        if (at > from) spans.push_back({from, at, true, -1});
        spans.push_back({at, end, false, static_cast<int>(i)});
    }
    const int from = spans.empty() ? 0 : spans.back().end;
    if (length > from) spans.push_back({from, length, true, -1});
    out.clef = counted && sum / counted < 55 ? 1 : 0;

    // measures
    const int barDen = unit == 8 || bar % kPhraseTPQ != 0 ? 8 : 4;
    const int beat = beatOf(barDen, bar);
    for (int s = 0; s < length; s += bar) {
        NMeasure m; m.start = s; m.length = std::min(bar, length - s);
        int den = barDen;
        if (m.length != bar) for (den = 4; den < 64 && m.length % (kWhole / den) != 0; den *= 2) {}
        m.num = static_cast<uint8_t>(m.length / (kWhole / den)); m.den = static_cast<uint8_t>(den);
        m.showTime = out.measures.empty() || out.measures.back().num != m.num || out.measures.back().den != m.den;
        out.measures.push_back(m);
    }

    // each span cut at the bar lines and spelled in the meter's values
    std::vector<std::pair<int, int>> pieces;
    for (const Span& sp : spans) {
        const std::size_t first = out.events.size();
        for (std::size_t mi = 0; mi < out.measures.size(); ++mi) {
            const NMeasure& m = out.measures[mi];
            const int s = std::max(sp.at, m.start), e = std::min(sp.end, m.start + m.length);
            if (e <= s) continue;
            const int beats = m.length / beat;
            const Meter mt{beat, beat == kPhraseTPQ && m.length == bar && beats >= 4 && beats % 2 == 0 ? m.length / 2 : 0, m.length};
            if (sp.rest && s == m.start && e == m.start + m.length) {
                NEvent ev; ev.at = s; ev.dur = e - s; ev.rest = ev.wholeRest = true; ev.type = NoteType::Whole;
                ev.measure = static_cast<uint16_t>(mi);
                out.events.push_back(ev);
                continue;
            }
            pieces.clear();
            split(s - m.start, e - m.start, mt, pieces);
            for (auto [a, b] : pieces) {
                NEvent ev;
                ev.at = m.start + a; ev.dur = b - a; ev.rest = sp.rest; ev.measure = static_cast<uint16_t>(mi);
                if (!valueOf(ev.dur, ev.type, ev.dots)) { ev.type = NoteType::N64; ev.dots = 0; }
                if (!sp.rest) {
                    const PhraseNote& n = notes[static_cast<std::size_t>(sp.src)];
                    const int mm = midi[static_cast<std::size_t>(sp.src)];
                    const Spelled sl = spell(mm, n.degree, ctx, ks);
                    ev.midi = static_cast<int16_t>(mm); ev.letter = sl.letter; ev.octave = sl.octave; ev.alter = sl.alter;
                    ev.vel = n.vel; ev.gate = n.gate; ev.source = static_cast<int16_t>(sp.src);
                }
                out.events.push_back(ev);
            }
        }
        if (!sp.rest)
            for (std::size_t i = first; i < out.events.size(); ++i) {
                out.events[i].tieStart = i + 1 < out.events.size();
                out.events[i].tieEnd = i > first;
            }
    }

    // accidentals: against the key signature, holding to the end of the measure
    std::array<int8_t, 7 * 12> state{};
    int measure = -1;
    for (NEvent& ev : out.events) {
        if (ev.measure != measure) {
            measure = ev.measure;
            for (int i = 0; i < 7 * 12; ++i) state[static_cast<std::size_t>(i)] = ks.keyAlter[static_cast<std::size_t>(i % 7)];
        }
        if (ev.rest) continue;
        const auto slot = static_cast<std::size_t>(ev.letter + 7 * std::clamp<int>(ev.octave, 0, 11));
        if (ev.tieEnd) continue;                                         // a tied note keeps its sign unwritten
        if (state[slot] != ev.alter) { ev.accidental = ev.alter; state[slot] = ev.alter; }
    }

    // beams: eighths and shorter, together within a beat
    int16_t id = 0;
    for (std::size_t i = 0; i < out.events.size();) {
        auto beamable = [&](std::size_t k) { return !out.events[k].rest && beamsOf(out.events[k].type) > 0; };
        if (!beamable(i)) { ++i; continue; }
        const NEvent& a = out.events[i];
        const int bt = (a.at - out.measures[a.measure].start) / beat;
        std::size_t j = i + 1;
        while (j < out.events.size() && beamable(j) && out.events[j].measure == a.measure &&
               (out.events[j].at - out.measures[a.measure].start) / beat == bt) ++j;
        if (j - i >= 2) { for (std::size_t k = i; k < j; ++k) out.events[k].beam = id; ++id; }
        i = j;
    }
}

// The phrase repeated to `total` ticks, as it is heard.
std::vector<PhraseNote> looped(const Phrase& p, int total) {
    std::vector<PhraseNote> v;
    if (p.length <= 0) return v;
    for (int off = 0; off < total; off += p.length)
        for (const auto& n : p.notes) {
            if (off + n.at >= total) break;
            PhraseNote x = n; x.at += off; x.len = std::min(x.len, total - x.at);
            v.push_back(x);
        }
    return v;
}
int totalOf(const std::vector<NotePart>& parts) {
    int t = 0;
    for (const auto& p : parts) if (p.phrase) t = std::max(t, p.phrase->length);
    return t;
}
const char* modeOf(const NotationKey& key) {
    const auto& lib = ScaleLibrary::builtin();
    if (key.scale < 0 || key.scale >= lib.size()) return nullptr;
    const std::string& k = lib.at(key.scale).key;
    if (k == "major" || k == "ionian") return "major";
    if (k == "aeolian" || k == "natural-minor" || k == "minor") return "minor";
    for (const char* m : {"dorian", "phrygian", "lydian", "mixolydian", "locrian"}) if (k == m) return m;
    return nullptr;
}

void add(std::string& s, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void add(std::string& s, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > 0) s.append(buf, static_cast<std::size_t>(std::min<int>(n, static_cast<int>(sizeof buf) - 1)));
}
std::string escaped(const std::string& in) {
    std::string o;
    for (char ch : in) {
        switch (ch) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            default: o += ch;
        }
    }
    return o;
}
std::string jsonEscaped(const std::string& in) {
    std::string o;
    for (char ch : in) {
        if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
        else if (static_cast<unsigned char>(ch) < 0x20) add(o, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(ch)));
        else o += ch;
    }
    return o;
}
} // namespace

int keyFifths(const NotationKey& key) {
    const auto& lib = ScaleLibrary::builtin();
    const int i = key.scale >= 0 && key.scale < lib.size() ? key.scale : 0;
    const PitchClassSet s = lib.at(i).pcs.transposed(key.tonic);
    int best = 0, bestScore = -1000;
    for (int k = 0; k < 12; ++k) {
        int m = 0;
        for (int d : kMajor) m |= 1 << ((k + d) % 12);
        const int f = fifthsOfMajor(k);
        const int score = __builtin_popcount(static_cast<unsigned>(m & s.mask)) * 10 - (f < 0 ? -f : f);
        if (score > bestScore) { bestScore = score; best = f; }
    }
    return best;
}

void notate(const Phrase& p, const NotationKey& key, int registerBase, NStaff& out) {
    std::vector<PhraseNote> v(p.notes.size());
    for (std::size_t i = 0; i < p.notes.size(); ++i) v[i] = p.notes[i];
    notateNotes(v, p.length, p.bar > 0 ? p.bar : kWhole, p.unit, key, registerBase, out);
}

namespace {
// A part as notes: written over `total` ticks in bars of `bar` ticks.
struct Line { std::string name; int registerBase = 60; int bar = kWhole; std::vector<PhraseNote> notes; int unit = 4; };

std::string linesMusicXML(const std::vector<Line>& lines, int total, const NotationKey& key, double bpm) {
    static const char* kType[] = {"whole", "half", "quarter", "eighth", "16th", "32nd", "64th"};
    static const char* kAcc[] = {"flat-flat", "flat", "natural", "sharp", "double-sharp"};
    const int div = kPhraseTPQ / U;
    std::string x;
    x += "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
         "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
         "<score-partwise version=\"4.0\">\n"
         "  <identification><encoding><software>Numerus</software></encoding></identification>\n"
         "  <part-list>\n";
    for (std::size_t i = 0; i < lines.size(); ++i)
        add(x, "    <score-part id=\"P%zu\"><part-name>%s</part-name></score-part>\n", i + 1, escaped(lines[i].name).c_str());
    x += "  </part-list>\n";
    for (std::size_t pi = 0; pi < lines.size(); ++pi) {
        const Line& part = lines[pi];
        NStaff st;
        notateNotes(part.notes, total, part.bar, part.unit, key, part.registerBase, st);
        add(x, "  <part id=\"P%zu\">\n", pi + 1);
        std::size_t e = 0;
        for (std::size_t mi = 0; mi < st.measures.size(); ++mi) {
            const NMeasure& m = st.measures[mi];
            add(x, "    <measure number=\"%zu\">\n", mi + 1);
            if (mi == 0 || m.showTime) {
                x += "      <attributes>";
                if (mi == 0) {
                    add(x, "<divisions>%d</divisions><key><fifths>%d</fifths>", div, st.fifths);
                    if (const char* md = modeOf(key)) add(x, "<mode>%s</mode>", md);
                    x += "</key>";
                }
                add(x, "<time><beats>%d</beats><beat-type>%d</beat-type></time>", m.num, m.den);
                if (mi == 0) x += st.clef ? "<clef><sign>F</sign><line>4</line></clef>" : "<clef><sign>G</sign><line>2</line></clef>";
                x += "</attributes>\n";
            }
            if (mi == 0 && pi == 0 && bpm > 0)
                add(x, "      <direction placement=\"above\"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>%d</per-minute></metronome></direction-type><sound tempo=\"%d\"/></direction>\n",
                    static_cast<int>(bpm + 0.5), static_cast<int>(bpm + 0.5));
            for (; e < st.events.size() && st.events[e].measure == mi; ++e) {
                const NEvent& ev = st.events[e];
                x += "      <note>";
                if (ev.wholeRest) x += "<rest measure=\"yes\"/>";
                else if (ev.rest) x += "<rest/>";
                else {
                    add(x, "<pitch><step>%c</step>", "CDEFGAB"[ev.letter]);
                    if (ev.alter) add(x, "<alter>%d</alter>", ev.alter);
                    add(x, "<octave>%d</octave></pitch>", ev.octave);
                }
                add(x, "<duration>%d</duration>", ev.dur / U);
                if (ev.tieEnd) x += "<tie type=\"stop\"/>";
                if (ev.tieStart) x += "<tie type=\"start\"/>";
                x += "<voice>1</voice>";
                if (!ev.wholeRest) add(x, "<type>%s</type>", kType[static_cast<int>(ev.type)]);
                for (int d = 0; d < ev.dots; ++d) x += "<dot/>";
                if (!ev.rest && ev.accidental != kNoAccidental) add(x, "<accidental>%s</accidental>", kAcc[ev.accidental + 2]);
                if (ev.beam >= 0) {
                    const bool hasPrev = e > 0 && st.events[e - 1].beam == ev.beam, hasNext = e + 1 < st.events.size() && st.events[e + 1].beam == ev.beam;
                    for (int lv = 1; lv <= beamsOf(ev.type); ++lv) {
                        const bool p = hasPrev && beamsOf(st.events[e - 1].type) >= lv, n = hasNext && beamsOf(st.events[e + 1].type) >= lv;
                        const char* what = p && n ? "continue" : p ? "end" : n ? "begin" : hasNext ? "forward hook" : "backward hook";
                        add(x, "<beam number=\"%d\">%s</beam>", lv, what);
                    }
                }
                if (ev.tieStart || ev.tieEnd) {
                    x += "<notations>";
                    if (ev.tieEnd) x += "<tied type=\"stop\"/>";
                    if (ev.tieStart) x += "<tied type=\"start\"/>";
                    x += "</notations>";
                }
                x += "</note>\n";
            }
            x += "    </measure>\n";
        }
        x += "  </part>\n";
    }
    x += "</score-partwise>\n";
    return x;
}
}  // namespace

std::string scoreMusicXML(const std::vector<NotePart>& parts, const NotationKey& key, double bpm) {
    const int total = totalOf(parts);
    std::vector<Line> lines;
    for (const auto& part : parts) {
        if (!part.phrase) continue;
        lines.push_back({part.name, part.registerBase, part.phrase->bar > 0 ? part.phrase->bar : kWhole, looped(*part.phrase, total), part.phrase->unit});
    }
    return linesMusicXML(lines, total, key, bpm);
}

namespace {
uint32_t readVlq(const uint8_t* d, std::size_t n, std::size_t& i) {
    uint32_t v = 0;
    for (int k = 0; k < 4 && i < n; ++k) { const uint8_t b = d[i++]; v = (v << 7) | (b & 0x7F); if (!(b & 0x80)) break; }
    return v;
}
uint32_t be(const uint8_t* d, int bytes) { uint32_t v = 0; for (int k = 0; k < bytes; ++k) v = (v << 8) | d[k]; return v; }
}  // namespace

std::string recordingMusicXML(const uint8_t* smf, std::size_t n, const NotationKey& key, int beatsPerBar, int beatUnit, int* partsOut) {
    if (partsOut) *partsOut = 0;
    if (!smf || n < 14 || std::memcmp(smf, "MThd", 4) != 0) return {};
    const int ppq = static_cast<int>(be(smf + 12, 2));
    if (ppq <= 0 || (ppq & 0x8000)) return {};
    const double toTicks = static_cast<double>(kPhraseTPQ) / ppq;
    const auto& lib = ScaleLibrary::builtin();
    const ScaleShape sh = ScaleShape::fromSet(lib.at(key.scale >= 0 && key.scale < lib.size() ? key.scale : 0).pcs);
    constexpr int kGrid = kPhraseTPQ / 8;                 // a thirty-second: readable, and near what was played
    auto snap = [&](uint32_t t) { return static_cast<int>(std::lround(t * toTicks / kGrid)) * kGrid; };
    int unit = beatUnit == 8 ? 8 : 4;
    int bar = std::clamp(beatsPerBar, 1, 16) * kPhraseTPQ * 4 / unit;
    double bpm = 0;
    struct Heard { int at, end, midi, vel; };
    std::vector<Line> lines;
    int total = 0;
    std::size_t i = 14;
    while (i + 8 <= n) {                                   // each track
        if (std::memcmp(smf + i, "MTrk", 4) != 0) break;
        const std::size_t len = be(smf + i + 4, 4), b = i + 8, e = std::min(n, b + len);
        i = e;
        std::string name;
        std::vector<Heard> heard;
        std::array<int, 16 * 128> on; on.fill(-1);
        std::array<int, 16 * 128> onVel{};
        uint32_t t = 0;
        uint8_t status = 0;
        for (std::size_t k = b; k < e;) {
            t += readVlq(smf, e, k);
            if (k >= e) break;
            uint8_t c = smf[k];
            if (c == 0xFF) {
                if (k + 2 > e) break;
                const uint8_t type = smf[k + 1]; k += 2;
                const uint32_t l = readVlq(smf, e, k);
                if (k + l > e) break;
                if (type == 0x03) name.assign(reinterpret_cast<const char*>(smf + k), l);
                if (type == 0x51 && l == 3 && bpm == 0) bpm = 60e6 / std::max<uint32_t>(1, be(smf + k, 3));
                if (type == 0x58 && l >= 1 && t == 0) { const int d = std::clamp<int>(l >= 2 ? smf[k + 1] : 2, 0, 6); bar = std::clamp<int>(smf[k], 1, 16) * kPhraseTPQ * 4 / (1 << d); unit = d == 3 ? 8 : 4; }
                k += l;
                continue;
            }
            if (c == 0xF0 || c == 0xF7) { ++k; const uint32_t l = readVlq(smf, e, k); k += l; continue; }
            if (c & 0x80) { status = c; ++k; }
            const uint8_t kind = status & 0xF0;
            const int nData = (kind == 0xC0 || kind == 0xD0) ? 1 : 2;
            if (k + static_cast<std::size_t>(nData) > e) break;
            const int d1 = smf[k], d2 = nData > 1 ? smf[k + 1] : 0;
            k += static_cast<std::size_t>(nData);
            const std::size_t key2 = static_cast<std::size_t>(status & 15) * 128 + static_cast<std::size_t>(d1 & 127);
            if (kind == 0x90 && d2 > 0) { on[key2] = static_cast<int>(t); onVel[key2] = d2; }
            else if ((kind == 0x80 || kind == 0x90) && on[key2] >= 0) {
                heard.push_back({snap(static_cast<uint32_t>(on[key2])), snap(t), d1, onVel[key2]});
                on[key2] = -1;
            }
        }
        if (heard.empty()) continue;
        // one line a voice: at the same moment the highest note; a note ends where the next begins
        std::stable_sort(heard.begin(), heard.end(), [](const Heard& x, const Heard& y) { return x.at != y.at ? x.at < y.at : x.midi > y.midi; });
        std::vector<Heard> line;
        for (const auto& h : heard) if (line.empty() || line.back().at != h.at) line.push_back(h);
        Line L;
        L.name = name.empty() ? "Voice" : name;
        L.bar = bar; L.unit = unit;
        long sum = 0;
        for (const auto& h : line) sum += h.midi;
        const int rb = static_cast<int>(sum / static_cast<long>(line.size()));   // its register: where it mostly sounds
        for (std::size_t k = 0; k < line.size(); ++k) {
            Heard h = line[k];
            if (k + 1 < line.size()) h.end = std::min(h.end, line[k + 1].at);
            h.end = std::max(h.end, h.at + kGrid);
            const int rel = h.midi - tonicMidi(rb, key.tonic);
            const int oct = floorDivInt(rel, 12), pc = floorMod(rel, 12);
            int deg = 0, alt = 0, best = 99;
            for (int s2 = 0; s2 < sh.n; ++s2) {                 // the nearest degree: in the key, else raised
                const int d = pc - sh.offs[static_cast<std::size_t>(s2)];
                if (d >= 0 && d < best) { best = d; deg = s2; alt = d; }
            }
            PhraseNote x;
            x.degree = static_cast<int16_t>(deg + oct * sh.n);
            x.alter = static_cast<int8_t>(alt);
            x.at = h.at; x.len = h.end - h.at;
            x.vel = static_cast<uint8_t>(std::clamp(h.vel, 1, 127));
            x.gate = 1000;
            L.notes.push_back(x);
            total = std::max(total, h.end);
        }
        L.registerBase = rb;
        lines.push_back(std::move(L));
    }
    if (lines.empty()) return {};
    total = (total + bar - 1) / bar * bar;
    if (partsOut) *partsOut = static_cast<int>(lines.size());
    return linesMusicXML(lines, total, key, bpm > 0 ? bpm : 120);
}

std::vector<uint8_t> scoreMidiFile(const std::vector<NotePart>& parts, const NotationKey& key, double bpm) {
    std::vector<uint8_t> f;
    auto u16 = [&](int v) { f.push_back(static_cast<uint8_t>(v >> 8)); f.push_back(static_cast<uint8_t>(v)); };
    auto u32 = [&](std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s)); };
    auto vlq = [](std::vector<uint8_t>& o, uint32_t v) {
        std::array<uint8_t, 5> b{}; int n = 0;
        do { b[static_cast<std::size_t>(n++)] = static_cast<uint8_t>(v & 0x7F); v >>= 7; } while (v && n < 5);
        while (n--) o.push_back(static_cast<uint8_t>(b[static_cast<std::size_t>(n)] | (n ? 0x80 : 0)));
    };
    auto chunk = [&](const std::vector<uint8_t>& t) { f.insert(f.end(), {'M', 'T', 'r', 'k'}); u32(f, static_cast<uint32_t>(t.size())); f.insert(f.end(), t.begin(), t.end()); };
    const int total = totalOf(parts);
    f.insert(f.end(), {'M', 'T', 'h', 'd', 0, 0, 0, 6});
    u16(1); u16(static_cast<int>(parts.size()) + 1); u16(kPhraseTPQ);

    std::vector<uint8_t> t;                                              // tempo, meter and key
    const uint32_t us = static_cast<uint32_t>(60'000'000.0 / (bpm > 0 ? bpm : 120.0));
    vlq(t, 0); t.insert(t.end(), {0xFF, 0x51, 0x03, static_cast<uint8_t>(us >> 16), static_cast<uint8_t>(us >> 8), static_cast<uint8_t>(us)});
    const int bar = !parts.empty() && parts[0].phrase && parts[0].phrase->bar > 0 ? parts[0].phrase->bar : kWhole;
    const bool eighths = (!parts.empty() && parts[0].phrase && parts[0].phrase->unit == 8) || bar % kPhraseTPQ != 0;
    vlq(t, 0); t.insert(t.end(), {0xFF, 0x58, 0x04, static_cast<uint8_t>(bar / (eighths ? kPhraseTPQ / 2 : kPhraseTPQ)), static_cast<uint8_t>(eighths ? 3 : 2), static_cast<uint8_t>(eighths ? 12 : 24), 8});
    const char* md = modeOf(key);
    vlq(t, 0); t.insert(t.end(), {0xFF, 0x59, 0x02, static_cast<uint8_t>(static_cast<int8_t>(keyFifths(key))), static_cast<uint8_t>(md && std::string(md) == "minor" ? 1 : 0)});
    vlq(t, 0); t.insert(t.end(), {0xFF, 0x2F, 0x00});
    chunk(t);

    const HarmonicContext ctx = contextOf(key);
    for (const NotePart& part : parts) {
        t.clear();
        vlq(t, 0); t.insert(t.end(), {0xFF, 0x03, static_cast<uint8_t>(std::min<std::size_t>(part.name.size(), 127))});
        t.insert(t.end(), part.name.begin(), part.name.begin() + static_cast<long>(std::min<std::size_t>(part.name.size(), 127)));
        struct E { int at; bool on; int note, vel; };
        std::vector<E> evs;
        if (part.phrase)
            for (const PhraseNote& n : looped(*part.phrase, total)) {
                PitchRef r; r.degree = n.degree; r.alteration = n.alter;
                const int m = realizePhrase(r, ctx, part.registerBase);
                const int len = std::max(U, n.len * std::max<int>(n.gate, 20) / 1000);
                evs.push_back({n.at, true, m, std::max<int>(1, n.vel)});
                evs.push_back({std::min(total, n.at + len), false, m, 0});
            }
        std::stable_sort(evs.begin(), evs.end(), [](const E& a, const E& b) { return a.at != b.at ? a.at < b.at : (!a.on && b.on); });
        const uint8_t ch = static_cast<uint8_t>(std::clamp(part.channel, 1, 16) - 1);
        int now = 0;
        for (const E& e : evs) {
            vlq(t, static_cast<uint32_t>(e.at - now)); now = e.at;
            t.push_back(static_cast<uint8_t>((e.on ? 0x90 : 0x80) | ch));
            t.push_back(static_cast<uint8_t>(std::clamp(e.note, 0, 127)));
            t.push_back(static_cast<uint8_t>(e.on ? std::clamp(e.vel, 1, 127) : 64));
        }
        vlq(t, static_cast<uint32_t>(std::max(0, total - now))); t.insert(t.end(), {0xFF, 0x2F, 0x00});
        chunk(t);
    }
    return f;
}

// --- the full score ------------------------------------------------------------------------------------------
namespace {

// What sounds on a staff between two moments: its pitches, and for each whether it is struck there (else held on
// from before) and whether it was played short (staccato).
struct Seg { int at = 0, end = 0; std::vector<int16_t> pitches; std::vector<bool> struck, stacc; };
using CNote = FullScoreNote;
using CEvent = FullScoreEvent;
using SMeasure = FullScoreMeasure;

bool sameMode(const NotationKey& a, const NotationKey& b) {
    const char* x = modeOf(a); const char* y = modeOf(b);
    return (!x && !y) || (x && y && std::strcmp(x, y) == 0);
}

// The notes on the grid, cut wherever one begins or ends; a stretch with nothing new is one segment. A note played
// shorter than the time to the next entry on its staff, when that is a quarter or less, is written to reach it, and
// marked staccato when it was played half that or less: a pulse of short notes reads as eighths, not as sixteenths
// and rests.
std::vector<Seg> segmentsOf(const std::vector<ScoreNote>& played, int total) {
    constexpr int g = kScoreGrid;
    struct N { int at, len; int16_t midi; bool stacc; };
    auto q = [](int x) { return static_cast<int>(std::lround(static_cast<double>(x) / g)) * g; };
    std::vector<N> notes;
    for (const auto& n : played) {
        const int a = q(n.at);
        int e = q(n.at + n.len);
        if (e <= a) e = a + g;
        notes.push_back({a, e - a, n.midi, false});
    }
    std::stable_sort(notes.begin(), notes.end(), [](const N& a, const N& b) { return a.at < b.at; });
    for (std::size_t i = 0, j = 0; i < notes.size(); ++i) {
        while (j < notes.size() && notes[j].at <= notes[i].at) ++j;          // the next entry after this one
        if (j >= notes.size()) break;
        const int gap = notes[j].at - notes[i].at;
        if (notes[i].len < gap && gap <= kPhraseTPQ) {
            notes[i].stacc = notes[i].len * 2 <= gap;
            notes[i].len = gap;
        }
    }
    std::vector<int> cuts{0, total};
    for (const auto& n : notes) {
        if (n.at < total) cuts.push_back(n.at);
        if (n.at + n.len < total) cuts.push_back(n.at + n.len);
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    std::vector<Seg> out;
    std::vector<N> active;
    std::size_t next = 0;
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
        const int a = cuts[i], b = cuts[i + 1];
        active.erase(std::remove_if(active.begin(), active.end(), [a](const N& n) { return n.at + n.len <= a; }), active.end());
        for (; next < notes.size() && notes[next].at <= a; ++next)
            if (notes[next].at + notes[next].len > a) active.push_back(notes[next]);
        struct H { int16_t midi; bool struck, stacc; };
        std::vector<H> here;
        for (const auto& n : active) {
            auto it = std::find_if(here.begin(), here.end(), [&](const H& h) { return h.midi == n.midi; });
            const bool st = n.at == a;
            if (it == here.end()) here.push_back({n.midi, st, st && n.stacc});
            else if (st) { it->struck = true; it->stacc = it->stacc || n.stacc; }
        }
        std::sort(here.begin(), here.end(), [](const H& x, const H& y) { return x.midi < y.midi; });
        Seg s; s.at = a; s.end = b;
        for (const auto& h : here) { s.pitches.push_back(h.midi); s.struck.push_back(h.struck); s.stacc.push_back(h.stacc); }
        const bool fresh = std::any_of(s.struck.begin(), s.struck.end(), [](bool v) { return v; });
        if (!out.empty() && out.back().end == a && out.back().pitches == s.pitches && !fresh) { out.back().end = b; continue; }
        out.push_back(std::move(s));
    }
    return out;
}

// A staff's segments in the measures' values: cut at the bar lines and the meter's beats, tied where cut, spelled
// in each measure's key, with accidentals and beams.
std::vector<CEvent> staffEvents(const std::vector<Seg>& segs, const std::vector<SMeasure>& ms) {
    std::vector<CEvent> out;
    std::vector<std::pair<int, int>> pieces;
    std::size_t m0 = 0;
    for (std::size_t si = 0; si < segs.size(); ++si) {
        const Seg& sg = segs[si];
        const Seg* nx = si + 1 < segs.size() && segs[si + 1].at == sg.end ? &segs[si + 1] : nullptr;
        const bool rest = sg.pitches.empty();
        const std::size_t first = out.size();
        while (m0 < ms.size() && ms[m0].start + ms[m0].length <= sg.at) ++m0;
        for (std::size_t mi = m0; mi < ms.size() && ms[mi].start < sg.end; ++mi) {
            const SMeasure& m = ms[mi];
            const int s = std::max(sg.at, m.start), e = std::min(sg.end, m.start + m.length);
            if (e <= s) continue;
            const int beat = beatOf(m.den, m.length);
            const int beats = m.length / beat;
            const Meter mt{beat, beat == kPhraseTPQ && beats >= 4 && beats % 2 == 0 ? m.length / 2 : 0, m.length};
            if (rest && s == m.start && e == m.start + m.length) {
                CEvent ev; ev.at = s; ev.dur = e - s; ev.wholeRest = true; ev.type = NoteType::Whole; ev.measure = mi;
                out.push_back(ev);
                continue;
            }
            pieces.clear();
            split(s - m.start, e - m.start, mt, pieces);
            for (auto [a, b] : pieces) {
                CEvent ev;
                ev.at = m.start + a; ev.dur = b - a; ev.rest = rest; ev.measure = mi;
                if (!valueOf(ev.dur, ev.type, ev.dots)) { ev.type = NoteType::N64; ev.dots = 0; }
                for (int16_t p : sg.pitches) { CNote n; n.midi = p; ev.notes.push_back(n); }
                out.push_back(std::move(ev));
            }
        }
        if (rest) continue;
        for (std::size_t k = first; k < out.size(); ++k)
            for (std::size_t j = 0; j < sg.pitches.size(); ++j) {
                CNote& n = out[k].notes[j];
                n.tieEnd = k > first || !sg.struck[j];
                n.stacc = k == first && sg.stacc[j];
                if (k + 1 < out.size()) n.tieStart = true;
                else if (nx) {
                    auto it = std::find(nx->pitches.begin(), nx->pitches.end(), n.midi);
                    n.tieStart = it != nx->pitches.end() && !nx->struck[static_cast<std::size_t>(it - nx->pitches.begin())];
                }
            }
    }
    // spelled in the measure's key; accidentals against its signature, to the end of the measure
    std::array<int8_t, 7 * 12> state{};
    std::size_t measure = SIZE_MAX;
    for (CEvent& ev : out) {
        const KeySpelling ks(ms[ev.measure].fifths);
        if (ev.measure != measure) {
            measure = ev.measure;
            for (int i = 0; i < 7 * 12; ++i) state[static_cast<std::size_t>(i)] = ks.keyAlter[static_cast<std::size_t>(i % 7)];
        }
        for (CNote& n : ev.notes) {
            const auto pc = static_cast<std::size_t>(floorMod(n.midi, 12));
            n.letter = ks.letter[pc]; n.alter = ks.alter[pc];
            n.octave = static_cast<int8_t>((n.midi - n.alter - kNat[static_cast<std::size_t>(n.letter)]) / 12 - 1);
            const auto slot = static_cast<std::size_t>(n.letter + 7 * std::clamp<int>(n.octave, 0, 11));
            if (!n.tieEnd && state[slot] != n.alter) n.accidental = n.alter;
            state[slot] = n.alter;
        }
    }
    // beams: eighths and shorter, together within a beat
    int id = 0;
    auto beamable = [&](std::size_t k) { return !out[k].rest && beamsOf(out[k].type) > 0; };
    for (std::size_t i = 0; i < out.size();) {
        if (!beamable(i)) { ++i; continue; }
        const SMeasure& m = ms[out[i].measure];
        const int beat = beatOf(m.den, m.length);
        const int bt = (out[i].at - m.start) / beat;
        std::size_t j = i + 1;
        while (j < out.size() && beamable(j) && out[j].measure == out[i].measure && (out[j].at - m.start) / beat == bt) ++j;
        if (j - i >= 2) { for (std::size_t k = i; k < j; ++k) out[k].beam = id; ++id; }
        i = j;
    }
    return out;
}

void writeEvents(std::string& x, const std::vector<CEvent>& evs, std::size_t& e, std::size_t mi, int staff, int staves) {
    static const char* kType[] = {"whole", "half", "quarter", "eighth", "16th", "32nd", "64th"};
    static const char* kAcc[] = {"flat-flat", "flat", "natural", "sharp", "double-sharp"};
    for (; e < evs.size() && evs[e].measure == mi; ++e) {
        const CEvent& ev = evs[e];
        auto tail = [&]() {
            add(x, "<voice>%d</voice>", staff);
            if (!ev.wholeRest) add(x, "<type>%s</type>", kType[static_cast<int>(ev.type)]);
            for (int d = 0; d < ev.dots; ++d) x += "<dot/>";
        };
        if (ev.rest) {
            x += "      <note>";
            x += ev.wholeRest ? "<rest measure=\"yes\"/>" : "<rest/>";
            add(x, "<duration>%d</duration>", ev.dur / U);
            tail();
            if (staves > 1) add(x, "<staff>%d</staff>", staff);
            x += "</note>\n";
            continue;
        }
        for (std::size_t j = 0; j < ev.notes.size(); ++j) {
            const CNote& n = ev.notes[j];
            x += "      <note>";
            if (j > 0) x += "<chord/>";
            add(x, "<pitch><step>%c</step>", "CDEFGAB"[n.letter]);
            if (n.alter) add(x, "<alter>%d</alter>", n.alter);
            add(x, "<octave>%d</octave></pitch>", n.octave);
            add(x, "<duration>%d</duration>", ev.dur / U);
            if (n.tieEnd) x += "<tie type=\"stop\"/>";
            if (n.tieStart) x += "<tie type=\"start\"/>";
            tail();
            if (n.accidental != kNoAccidental) add(x, "<accidental>%s</accidental>", kAcc[n.accidental + 2]);
            if (staves > 1) add(x, "<staff>%d</staff>", staff);
            if (j == 0 && ev.beam >= 0) {
                const bool hasPrev = e > 0 && evs[e - 1].beam == ev.beam, hasNext = e + 1 < evs.size() && evs[e + 1].beam == ev.beam;
                for (int lv = 1; lv <= beamsOf(ev.type); ++lv) {
                    const bool p = hasPrev && beamsOf(evs[e - 1].type) >= lv, q = hasNext && beamsOf(evs[e + 1].type) >= lv;
                    const char* what = p && q ? "continue" : p ? "end" : q ? "begin" : hasNext ? "forward hook" : "backward hook";
                    add(x, "<beam number=\"%d\">%s</beam>", lv, what);
                }
            }
            if (n.tieStart || n.tieEnd || (j == 0 && n.stacc)) {
                x += "<notations>";
                if (n.tieEnd) x += "<tied type=\"stop\"/>";
                if (n.tieStart) x += "<tied type=\"start\"/>";
                if (j == 0 && n.stacc) x += "<articulations><staccato/></articulations>";
                x += "</notations>";
            }
            x += "</note>\n";
        }
    }
}
}  // namespace

FullScore layoutFullScore(const std::vector<ScorePart>& parts, const std::vector<ScoreSection>& sections) {
    FullScore out;
    out.sections = sections;
    // the measures: each section's bars in its own meter and key
    std::vector<SMeasure>& ms = out.measures;
    for (std::size_t si = 0; si < sections.size(); ++si) {
        const ScoreSection& sec = sections[si];
        const int bar = std::max(2 * kScoreGrid, sec.bar / kScoreGrid * kScoreGrid);
        const int fifths = keyFifths(sec.key);
        for (int s = sec.start; s < sec.start + sec.length; s += bar) {
            SMeasure m;
            m.start = s; m.length = std::min(bar, sec.start + sec.length - s);
            m.den = sec.unit == 8 || m.length % kPhraseTPQ != 0 ? 8 : 4;
            if (m.length % (kWhole / m.den) != 0) m.den = 16;
            m.num = m.length / (kWhole / m.den);
            m.fifths = fifths; m.section = si; m.first = s == sec.start;
            ms.push_back(m);
        }
    }
    if (ms.empty()) return out;
    for (std::size_t mi = 0; mi < ms.size(); ++mi) {
        SMeasure& m = ms[mi];
        const SMeasure* pm = mi ? &ms[mi - 1] : nullptr;
        m.keyNew = !pm || pm->fifths != m.fifths || (m.first && pm->section != m.section && !sameMode(sections[m.section].key, sections[pm->section].key));
        m.timeNew = !pm || pm->num != m.num || pm->den != m.den;
    }
    const int total = ms.back().start + ms.back().length;
    for (const auto& part : parts) {
        if (part.notes.empty()) continue;
        int lo = 127, hi = 0; long sum = 0;
        for (const auto& n : part.notes) { lo = std::min<int>(lo, n.midi); hi = std::max<int>(hi, n.midi); sum += n.midi; }
        const int avg = static_cast<int>(sum / static_cast<long>(part.notes.size()));
        const bool grand = hi - lo > 24 && lo < 55 && hi > 67;              // wide across both clefs: a grand staff
        std::vector<ScoreNote> upper, lower;
        for (const auto& n : part.notes) ((grand && n.midi < 60) ? lower : upper).push_back(n);
        FullScorePart fp;
        fp.name = part.name;
        fp.staves.push_back({!grand && avg < 55, staffEvents(segmentsOf(upper, total), ms)});
        if (grand) fp.staves.push_back({true, staffEvents(segmentsOf(lower, total), ms)});
        out.parts.push_back(std::move(fp));
    }
    return out;
}

std::string fullScoreJSON(const FullScore& s) {
    std::string x = "{\"sections\":[";
    for (std::size_t i = 0; i < s.sections.size(); ++i)
        add(x, "%s{\"name\":\"%s\",\"bpm\":%.3f}", i ? "," : "", jsonEscaped(s.sections[i].name).c_str(), s.sections[i].bpm);
    x += "],\"measures\":[";
    for (std::size_t i = 0; i < s.measures.size(); ++i) {
        const SMeasure& m = s.measures[i];
        add(x, "%s[%d,%d,%d,%d,%d,%zu,%d,%d,%d]", i ? "," : "", m.start, m.length, m.num, m.den, m.fifths, m.section, m.first, m.keyNew, m.timeNew);
    }
    x += "],\"parts\":[";
    for (std::size_t p = 0; p < s.parts.size(); ++p) {
        add(x, "%s{\"name\":\"%s\",\"staves\":[", p ? "," : "", jsonEscaped(s.parts[p].name).c_str());
        for (std::size_t t = 0; t < s.parts[p].staves.size(); ++t) {
            const FullScoreStaff& st = s.parts[p].staves[t];
            add(x, "%s{\"bass\":%d,\"events\":[", t ? "," : "", st.bass);
            for (std::size_t e = 0; e < st.events.size(); ++e) {
                const CEvent& ev = st.events[e];
                add(x, "%s[%d,%d,%zu,%d,%d,%d,%d,%d,[", e ? "," : "", ev.at, ev.dur, ev.measure, static_cast<int>(ev.type), ev.dots, ev.rest, ev.wholeRest, ev.beam);
                for (std::size_t k = 0; k < ev.notes.size(); ++k) {
                    const CNote& n = ev.notes[k];
                    add(x, "%s[%d,%d,%d,%d,%d,%d,%d,%d]", k ? "," : "", n.midi, n.letter, n.octave, n.alter, n.accidental, n.tieStart, n.tieEnd, n.stacc);
                }
                x += "]]";
            }
            x += "]}";
        }
        x += "]}";
    }
    x += "]}";
    return x;
}

std::string fullScoreMusicXML(const std::vector<ScorePart>& parts, const std::vector<ScoreSection>& sections) {
    const FullScore score = layoutFullScore(parts, sections);
    const std::vector<SMeasure>& ms = score.measures;
    if (ms.empty()) return {};
    const int div = kPhraseTPQ / U;
    std::string x;
    x += "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
         "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
         "<score-partwise version=\"4.0\">\n"
         "  <identification><encoding><software>Numerus</software></encoding></identification>\n"
         "  <part-list>\n";
    for (std::size_t i = 0; i < score.parts.size(); ++i)
        add(x, "    <score-part id=\"P%zu\"><part-name>%s</part-name></score-part>\n", i + 1, escaped(score.parts[i].name).c_str());
    x += "  </part-list>\n";

    for (std::size_t pi = 0; pi < score.parts.size(); ++pi) {
        const FullScorePart& part = score.parts[pi];
        const int staves = static_cast<int>(part.staves.size());
        const std::vector<CEvent>& e1 = part.staves[0].events;
        static const std::vector<CEvent> none;
        const std::vector<CEvent>& e2 = staves == 2 ? part.staves[1].events : none;
        const bool bass = staves == 1 && part.staves[0].bass;
        add(x, "  <part id=\"P%zu\">\n", pi + 1);
        std::size_t i1 = 0, i2 = 0;
        for (std::size_t mi = 0; mi < ms.size(); ++mi) {
            const SMeasure& m = ms[mi];
            const SMeasure* pm = mi ? &ms[mi - 1] : nullptr;
            const ScoreSection& sec = sections[m.section];
            add(x, "    <measure number=\"%zu\">\n", mi + 1);
            const bool keyNew = m.keyNew, timeNew = m.timeNew;
            if (keyNew || timeNew) {
                x += "      <attributes>";
                if (!pm) add(x, "<divisions>%d</divisions>", div);
                if (keyNew) {
                    add(x, "<key><fifths>%d</fifths>", m.fifths);
                    if (const char* md = modeOf(sec.key)) add(x, "<mode>%s</mode>", md);
                    x += "</key>";
                }
                if (timeNew) add(x, "<time><beats>%d</beats><beat-type>%d</beat-type></time>", m.num, m.den);
                if (!pm) {
                    if (staves == 2) x += "<staves>2</staves><clef number=\"1\"><sign>G</sign><line>2</line></clef><clef number=\"2\"><sign>F</sign><line>4</line></clef>";
                    else x += bass ? "<clef><sign>F</sign><line>4</line></clef>" : "<clef><sign>G</sign><line>2</line></clef>";
                }
                x += "</attributes>\n";
            }
            if (pi == 0 && m.first) {
                add(x, "      <direction placement=\"above\"><direction-type><rehearsal>%s</rehearsal></direction-type></direction>\n", escaped(sec.name).c_str());
                const int bpm = static_cast<int>(sec.bpm + 0.5);
                if (!pm || bpm != static_cast<int>(sections[pm->section].bpm + 0.5))
                    add(x, "      <direction placement=\"above\"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>%d</per-minute></metronome></direction-type><sound tempo=\"%d\"/></direction>\n", bpm, bpm);
            }
            writeEvents(x, e1, i1, mi, 1, staves);
            if (staves == 2) {
                add(x, "      <backup><duration>%d</duration></backup>\n", m.length / U);
                writeEvents(x, e2, i2, mi, 2, staves);
            }
            x += "    </measure>\n";
        }
        x += "  </part>\n";
    }
    x += "</score-partwise>\n";
    return x;
}

} // namespace genseq
