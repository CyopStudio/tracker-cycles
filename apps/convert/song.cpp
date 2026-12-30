// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See song.h.
#include "song.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "check.h"
#include "engine.h"
#include "library.h"
#include "parse.h"

namespace conv {
namespace {

bool isWord(char c) { return isalnum((unsigned char)c) || c == '_' || c == '\''; }
bool isSym(char c) { return c && strchr("!#$%&*+./<=>?@\\^|-~:", c); }

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

// `--` starting a comment at i (not part of a longer operator)
bool commentAt(const std::string& s, size_t i) {
    if (s.compare(i, 2, "--") || (i && isSym(s[i - 1]))) return false;
    size_t k = i;
    while (k < s.size() && s[k] == '-') k++;
    return k >= s.size() || !isSym(s[k]);
}

size_t skipString(const std::string& s, size_t i) {  // i at the opening quote; past the closing one
    for (i++; i < s.size() && s[i] != '"'; i++)
        if (s[i] == '\\') i++;
    return std::min(i + 1, s.size());
}

// The word at the start of a line, and where it ends
std::string firstWord(const std::string& s, size_t& end) {
    size_t i = 0;
    while (i < s.size() && isspace((unsigned char)s[i])) i++;
    const size_t a = i;
    while (i < s.size() && isWord(s[i])) i++;
    end = i;
    return s.substr(a, i - a);
}

int slotWord(const std::string& w) {  // d1 .. d16
    if (w.size() < 2 || w.size() > 3 || w[0] != 'd') return 0;
    for (size_t i = 1; i < w.size(); i++)
        if (!isdigit((unsigned char)w[i])) return 0;
    return atoi(w.c_str() + 1);
}

// Transitions: `name slot [cycles] $ pattern`; true if it has a cycle count
const std::map<std::string, bool> kTransitions = {
    {"jumpMod", true},   {"jumpIn", true},   {"jumpIn'", true},  {"jump", false},      {"anticipate", false},
    {"xfade", false},    {"xfadeIn", true},  {"clutch", false},  {"clutchIn", true},   {"interpolate", false},
    {"interpolateIn", true}, {"anticipateIn", true}, {"wash", false}, {"once", false}};
const char* const kCommands[] = {"hush", "panic", "resetCycles", "unmuteAll", "unsoloAll", "mute", "solo", "unmute", "unsolo"};

bool startsStatement(const std::string& line) {
    size_t e;
    const std::string w = firstWord(line, e);
    if (w.empty()) return line.size() && line[0] == ':';
    if (e < line.size() && !isspace((unsigned char)line[e]) && line[e] != '$' && line[e] != '{') return false;
    if (slotWord(w) || kTransitions.count(w) || w == "setcps" || w == "setbpm" || w == "let" || w == "do") return true;
    for (const char* c : kCommands)
        if (w == c) return true;
    return false;
}

void classify(Statement& st) {
    std::string t = st.text;
    size_t e;
    const std::string w = firstWord(t, e);
    std::string rest = t.substr(e);
    auto body = [&](std::string b) {
        // comments before the pattern would hide its `$`
        for (;;) {
            b = trim(b);
            if (b.empty() || !commentAt(b, 0)) break;
            const size_t nl = b.find('\n');
            b = nl == std::string::npos ? "" : b.substr(nl);
        }
        if (!b.empty() && b[0] == '$' && (b.size() < 2 || !isSym(b[1]))) b = trim(b.substr(1));
        return b;
    };
    if (w == "setcps") {
        st.kind = Statement::Cps;
        st.body = body(rest);
        return;
    }
    if (w == "let") {
        st.kind = Statement::Let;
        st.body = t;
        return;
    }
    for (const char* c : kCommands)
        if (w == c) {
            st.kind = Statement::Command;
            return;
        }
    st.slot = slotWord(w);
    const auto tr = kTransitions.find(w);
    if (!st.slot && tr != kTransitions.end() && w != "once") {
        int v[2] = {0, 0};
        size_t i = 0;
        for (int k = 0; k < (tr->second ? 2 : 1); k++) {
            while (i < rest.size() && (isspace((unsigned char)rest[i]) || rest[i] == '(')) i++;
            while (i < rest.size() && isdigit((unsigned char)rest[i]) && v[k] < 10000) v[k] = v[k] * 10 + (rest[i++] - '0');
        }
        st.slot = v[0];
        st.cycles = v[1];
        st.launch = w;
        rest = rest.substr(i);
    }
    if (st.slot < 1 || st.slot > 16) {
        st.kind = Statement::Unknown;
        st.why = st.slot ? "only slots 1 to 16 exist" : "isn't a pattern on a slot";
        return;
    }
    st.body = body(rest);
    st.kind = Statement::Block;
    if (st.body.empty()) st.kind = Statement::Unknown, st.why = "has no pattern";
}

void addTo(std::vector<Statement>& out, const std::string& text, int line, const std::string& comment, int scene) {
    if (trim(text).empty()) return;
    Statement s;
    s.text = trim(text), s.line = line, s.comment = comment, s.scene = scene;
    classify(s);
    out.push_back(s);
}

int linesIn(const std::string& s) { return (int)std::count(s.begin(), s.end(), '\n'); }

// The statements of a `do` block: separated by `;`, or each on a new line
void splitDo(std::vector<Statement>& out, const std::string& s, int line, int scene) {
    std::string cur;
    int at = line, ln = line;
    auto flush = [&] {
        addTo(out, cur, at, "", scene);
        cur.clear();
    };
    for (size_t i = 0; i < s.size();) {
        const bool bol = i == 0 || s[i - 1] == '\n';
        if (bol) {
            const size_t nl = s.find('\n', i);
            if (startsStatement(s.substr(i, nl == std::string::npos ? nl : nl - i))) flush();
        }
        if (trim(cur).empty() && !isspace((unsigned char)s[i])) at = ln;
        if (s[i] == '"') {
            const size_t e = skipString(s, i);
            cur += s.substr(i, e - i), ln += linesIn(s.substr(i, e - i)), i = e;
        } else if (commentAt(s, i)) {
            while (i < s.size() && s[i] != '\n') i++;
        } else if (s[i] == ';') {
            flush(), i++;
        } else {
            ln += s[i] == '\n';
            cur += s[i++];
        }
    }
    flush();
}

const std::map<std::string, std::string> kTimeLetters = {{"w", "1"},      {"h", "0.5"},      {"q", "0.25"},
                                                         {"e", "0.125"},  {"s", "0.0625"},   {"t", "(1/3)"},
                                                         {"f", "0.2"},    {"x", "(1/6)"}};

// Tidal's other names for controls
const std::map<std::string, std::string> kAliases = {
    {"hcutoff", "hpf"}, {"ctf", "lpf"},        {"lpq", "resonance"}, {"bandf", "bpf"},   {"bandq", "bpq"}, {"hresonance", "hpq"},
    {"sz", "size"},     {"size", "sz"},        {"delayt", "delaytime"}, {"dt", "delaytime"}, {"dfb", "delayfb"}, {"delayfeedback", "delayfb"},
    {"number", "n"},    {"sound", "s"},        {"att", "attack"},    {"rel", "release"}, {"phasr", "phaserrate"},
    {"phasdp", "phaserdepth"}, {"tremr", "tremolorate"}, {"tremdp", "tremolodepth"}, {"dist", "distort"}, {"sus", "sustain"}};

// End of the argument that starts at i: a bracketed group, a string or a word
size_t argEnd(const std::string& s, size_t i) {
    if (i >= s.size()) return i;
    if (s[i] == '"') return skipString(s, i);
    if (s[i] == '(' || s[i] == '[') {
        int depth = 0;
        while (i < s.size()) {
            if (s[i] == '"') {
                i = skipString(s, i);
                continue;
            }
            if (commentAt(s, i)) {
                while (i < s.size() && s[i] != '\n') i++;
                continue;
            }
            if (s[i] == '(' || s[i] == '[') depth++;
            if ((s[i] == ')' || s[i] == ']') && --depth == 0) return i + 1;
            i++;
        }
        return i;
    }
    while (i < s.size() && (isWord(s[i]) || s[i] == '.')) i++;
    return i;
}
size_t skipSpace(const std::string& s, size_t i) {
    while (i < s.size() && isspace((unsigned char)s[i])) i++;
    return i;
}

// The notes of a chord without its modifiers, from our engine
std::vector<double> chordNotes(const std::string& chord) {
    static const std::unique_ptr<tc::Program> p(new tc::Program);
    static std::vector<tc::Event> ev(64);
    const std::string code = "d1 $ note \"" + chord + "\"";
    tc::Error e;
    std::vector<double> v;
    if (!tc::parseFile(*p, code.c_str(), (int)code.size(), e) || !tc::checkBlock(*p, 0, e)) return v;
    const int n = tc::queryPattern(*p, p->at(p->block[0]).first, tc::Arc{tc::Q{0, 1}, tc::Q{1, 1}}, ev.data(), 64, e);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < ev[i].nctl; k++) v.push_back(ev[i].ctl[k].f);
    return v;
}

std::string number(double v) {
    char b[32];
    snprintf(b, sizeof b, "%g", v);
    return b;
}

// c'maj7'ii -> [7,11,12,16] : i = inversion, o = open, d1.. = drop; a range (a number) sets how many notes
std::string expandChords(const std::string& str, std::vector<std::string>& notes) {
    std::string out;
    for (size_t i = 0; i < str.size();) {
        if (!isalnum((unsigned char)str[i])) {
            out += str[i++];
            continue;
        }
        size_t e = i;
        while (e < str.size() && isWord(str[e])) e++;
        const std::string w = str.substr(i, e - i);
        i = e;
        std::vector<std::string> part;
        for (size_t a = 0;;) {
            const size_t q = w.find('\'', a);
            part.push_back(w.substr(a, q == std::string::npos ? q : q - a));
            if (q == std::string::npos) break;
            a = q + 1;
        }
        bool plain = part.size() < 3, known = true;
        for (size_t k = 2; k < part.size() && known; k++) {
            const std::string& m = part[k];
            known = !m.empty() && (m.find_first_not_of('i') == std::string::npos || m == "o" ||
                                   (m[0] == 'd' && m.size() == 2 && isdigit((unsigned char)m[1])));
        }
        std::vector<double> v;
        if (!plain && known) v = chordNotes(part[0] + "'" + part[1]);
        if (v.size() < 3) {
            out += w;
            continue;
        }
        for (size_t k = 2; k < part.size(); k++) {
            const std::string& m = part[k];
            if (m[0] == 'i')
                for (size_t c = 0; c < m.size(); c++) v.push_back(v[0] + 12), v.erase(v.begin());
            else if (m == "o" && v.size() > 2)  // the first and third note go down an octave
                v[0] -= 12, v[2] -= 12;
            else if (m[0] == 'd') {
                const size_t d = (size_t)(m[1] - '0');
                if (d >= 1 && d <= v.size()) v[v.size() - d] -= 12;
            }
            std::sort(v.begin(), v.end());
        }
        std::string r = "[";
        for (size_t k = 0; k < v.size(); k++) r += (k ? "," : "") + number(v[k]);
        out += r + "]";
        notes.push_back("the chord " + w + " is written as its notes, " + r + "]");
    }
    return out;
}

}  // namespace

std::vector<Statement> splitSong(const std::string& raw) {
    std::string text;
    for (char c : raw)
        if (c == '\t') text += "    ";
        else if (c != '\r') text += c;
    for (size_t a; (a = text.find("{-")) != std::string::npos;) {  // block comments, keeping the line numbers
        const size_t b = text.find("-}", a);
        const size_t e = b == std::string::npos ? text.size() : b + 2;
        text.replace(a, e - a, std::string((size_t)linesIn(text.substr(a, e - a)), '\n'));
    }
    std::vector<Statement> out;
    std::string cur, comment, pending;
    int at = 0, line = 0, scenes = 0;
    auto flush = [&] {
        addTo(out, cur, at, comment, 0);
        cur.clear(), comment.clear();
    };
    for (size_t i = 0; i < text.size();) {
        line++;
        size_t nl = text.find('\n', i);
        if (nl == std::string::npos) nl = text.size();
        const std::string l = text.substr(i, nl - i), t = trim(l);
        size_t e;
        if (trim(cur).empty() && firstWord(l, e) == "do") {  // do { a; b } : its statements start together
            size_t k = i + e;
            while (k < text.size() && isspace((unsigned char)text[k])) k++;
            if (k < text.size() && text[k] == '{') {
                int depth = 0;
                size_t j = k;
                while (j < text.size()) {
                    if (text[j] == '"') {
                        j = skipString(text, j);
                        continue;
                    }
                    if (commentAt(text, j)) {
                        while (j < text.size() && text[j] != '\n') j++;
                        continue;
                    }
                    if (text[j] == '{') depth++;
                    if (text[j] == '}' && --depth == 0) break;
                    j++;
                }
                splitDo(out, text.substr(k + 1, j - k - 1), line + linesIn(text.substr(i, k + 1 - i)), ++scenes);
                size_t end = text.find('\n', j);
                if (end == std::string::npos) end = text.size();
                line += linesIn(text.substr(i, end - i));
                i = end + 1;
                pending.clear();
                continue;
            }
            // do with a layout: the indented lines below
            size_t j = nl;
            std::string in = l.substr(e);
            while (j < text.size()) {
                size_t n2 = text.find('\n', j + 1);
                if (n2 == std::string::npos) n2 = text.size();
                const std::string l2 = text.substr(j + 1, n2 - j - 1);
                if (trim(l2).empty() || !isspace((unsigned char)l2[0])) break;
                in += "\n" + l2;
                j = n2;
            }
            splitDo(out, in, line, ++scenes);
            line += linesIn(text.substr(i, j - i));
            i = j + 1;
            pending.clear();
            continue;
        }
        i = nl + 1;
        if (t.empty()) {
            flush(), pending.clear();
        } else if (trim(cur).empty() && commentAt(t, 0)) {
            const std::string c = trim(t.substr(std::min(t.size(), t.find_first_not_of('-'))));
            if (!c.empty()) pending += "-- " + c + "\n";
        } else {
            if (startsStatement(l)) flush();
            if (trim(cur).empty()) at = line, comment = pending, pending.clear();
            cur += l + "\n";
        }
    }
    flush();
    return out;
}

std::string rewriteText(const std::string& in, std::vector<std::string>& notes) {
    std::string out;
    for (size_t i = 0; i < in.size();) {
        if (commentAt(in, i)) {
            while (i < in.size() && in[i] != '\n') i++;
            continue;
        }
        if (in[i] == '"') {
            const size_t e = skipString(in, i);
            out += expandChords(in.substr(i, e - i), notes);
            i = e;
            continue;
        }
        if (!isalpha((unsigned char)in[i]) || (i && isWord(in[i - 1]))) {
            out += in[i++];
            continue;
        }
        size_t e = i;
        while (e < in.size() && isWord(in[e])) e++;
        const std::string w = in.substr(i, e - i);
        if (w == "pF" || w == "pI" || w == "pS" || w == "pN" || w == "pB") {
            const size_t a = skipSpace(in, e), b = argEnd(in, a);
            if (a < in.size() && in[a] == '"' && b - a > 2) {
                out += in.substr(a + 1, b - a - 2);
                i = b;
                continue;
            }
        }
        if (w == "off") {
            const size_t a = skipSpace(in, e), b = argEnd(in, a);
            const auto t = b - a > 2 && in[a] == '"' ? kTimeLetters.find(in.substr(a + 1, b - a - 2)) : kTimeLetters.end();
            if (t != kTimeLetters.end()) {
                out += "off " + t->second;
                i = b;
                continue;
            }
        }
        if (w == "every" || w == "every'") {
            int v[2] = {0, 0};
            size_t k = e;
            bool ok = true;
            for (int a = 0; a < (w == "every" ? 1 : 2) && ok; a++) {
                k = skipSpace(in, k);
                const size_t b = argEnd(in, k);
                const std::string n = in.substr(k, b - k);
                ok = !n.empty() && n.size() < 4 && n.find_first_not_of("0123456789") == std::string::npos;
                v[a] = atoi(n.c_str());
                k = b;
            }
            const size_t a = skipSpace(in, k), b = argEnd(in, a);
            const std::string f = ok && b > a + 2 && in[a] == '(' ? trim(in.substr(a + 1, b - a - 2)) : "";
            if (f.compare(0, 5, "const") == 0 && f.size() > 5 && !isWord(f[5]) && v[0] > 0) {
                std::string x = trim(f.substr(5));
                if (x[0] == '$') x = trim(x.substr(1));
                std::string when = "<";
                if (v[1] >= v[0]) when += "0";  // that cycle never comes
                else {
                    if (v[1]) when += "0!" + std::to_string(v[1]) + " ";
                    when += "1";
                    if (v[0] - v[1] - 1) when += " 0!" + std::to_string(v[0] - v[1] - 1);
                }
                out += "sew \"" + when + ">\" (" + rewriteText(x, notes) + ")";
                notes.push_back("`" + in.substr(i, k - i) + " (const ...)` is written with sew, which plays the same");
                i = b;
                continue;
            }
        }
        if (w.size() > 3 && w.compare(w.size() - 3, 3, "bus") == 0) {  // `lpfbus 1 x`: a control moved by an effect bus
            const size_t a = skipSpace(in, e), b = argEnd(in, a);
            if (b > a && in.substr(a, b - a).find_first_not_of("0123456789") == std::string::npos) {
                out += w.substr(0, w.size() - 3);
                notes.push_back(w + " became " + w.substr(0, w.size() - 3) + ": set once per note instead of moving during it");
                i = b;
                continue;
            }
        }
        const auto alias = kAliases.find(w);
        out += alias != kAliases.end() && tc::libFind(w.c_str(), (int)w.size()) < 0 ? alias->second : w;
        i = e;
    }
    // a line left blank by a comment would end the block
    std::string kept;
    for (size_t a = 0; a < out.size();) {
        const size_t nl = std::min(out.find('\n', a), out.size());
        const std::string l = out.substr(a, nl - a);
        if (!trim(l).empty()) kept += (kept.empty() ? "" : "\n") + l;
        a = nl + 1;
    }
    return kept;
}

std::vector<std::string> namesIn(const std::string& s) {
    std::vector<std::string> v;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '"') i = skipString(s, i);
        else if (commentAt(s, i))
            while (i < s.size() && s[i] != '\n') i++;
        else if (isalpha((unsigned char)s[i])) {
            size_t e = i;
            while (e < s.size() && isWord(s[e])) e++;
            v.push_back(s.substr(i, e - i));
            i = e;
        } else if (isdigit((unsigned char)s[i])) {
            while (i < s.size() && (isWord(s[i]) || s[i] == '.')) i++;
        } else i++;
    }
    return v;
}

}  // namespace conv
