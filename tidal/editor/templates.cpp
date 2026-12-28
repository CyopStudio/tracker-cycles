// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Block templates: the Templates.txt reader (templates.h).
#include "templates.h"

#include <stdio.h>
#include <string.h>

#include "cold.h"
#include "editor.h"

TC_COLD_BEGIN
namespace tc {

void TemplateSet::clear() {
    n_ = 0;
    used_ = 0;
}

namespace {
bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

void setErr(TemplateError& err, bool& ok, int line, const char* msg, const char* arg = "") {
    if (!ok) return;  // the first error only
    ok = false;
    err.line = line;
    snprintf(err.msg, sizeof err.msg, msg, arg);
}
}  // namespace

// One template: `body` is its lines (dN $ ... / mN $ ...), trimmed.
bool TemplateSet::add(const char* name, const char* body, int len, int line, bool project, TemplateError& err) {
    bool ok = true;
    int i = 0;
    const char k = body[0];
    if (len < 2 || (k != 'd' && k != 'm')) {
        setErr(err, ok, line, "%s: the block must start with dN $ or mN $", name);
        return false;
    }
    int num = 0;
    for (i = 1; i < len && body[i] >= '0' && body[i] <= '9'; i++) num = num * 10 + (body[i] - '0');
    const bool midi = k == 'm' || num > kSampleSlots;
    if (i == 1 || num < 1 || (k == 'm' ? num > kSampleSlots : num > 2 * kSampleSlots)) {
        setErr(err, ok, line, "%s: the block must start with d1..d16 or m1..m8", name);
        return false;
    }
    while (i < len && isSpace(body[i])) i++;
    if (i >= len || body[i] != '$') {
        setErr(err, ok, line, "%s: a $ must follow the dN / mN", name);
        return false;
    }
    i++;
    while (i < len && isSpace(body[i])) i++;
    const int codeLen = len - i;
    if (codeLen <= 0) {
        setErr(err, ok, line, "%s: no code after the $", name);
        return false;
    }
    if (codeLen >= Text::capacity()) {
        setErr(err, ok, line, "%s: over 511 characters", name);
        return false;
    }
    // a project's template replaces the shared one of its name and kind
    int at = -1;
    if (project)
        for (int j = 0; j < n_; j++)
            if (!t_[j].project && t_[j].midi == midi && !strcmp(t_[j].name, name)) at = j;
    if (at < 0 && n_ >= kMaxTemplates) {
        setErr(err, ok, line, "more than %s templates", "64");
        return false;
    }
    if (used_ + codeLen + 1 > kTemplateTextBytes) {
        setErr(err, ok, line, "%s: the templates are over 16 KB together", name);
        return false;
    }
    if (at < 0) at = n_++;
    Tpl& t = t_[at];
    strncpy(t.name, name, kTemplateNameLen);
    t.name[kTemplateNameLen] = 0;
    t.midi = midi;
    t.project = project;
    t.off = (uint16_t)used_;
    memcpy(text_ + used_, body + i, (size_t)codeLen);
    text_[used_ + codeLen] = 0;
    used_ += codeLen + 1;
    return true;
}

// A block's name is the last `--` line above it; earlier `--` lines (a file
// header, notes) are comments. A block runs to a blank line or a `--` line.
bool TemplateSet::load(const char* text, int len, TemplateError& err, bool project) {
    bool ok = true;
    err.line = 0;
    err.msg[0] = 0;
    char pending[kTemplateNameLen + 1] = "", name[kTemplateNameLen + 1] = "";
    int pendingLine = 0, nameLine = 0, bodyStart = -1, bodyEnd = -1;
    auto finish = [&]() {
        if (bodyStart < 0) return;
        TemplateError te;
        if (!add(name, text + bodyStart, bodyEnd - bodyStart, nameLine, project, te) && ok) {
            ok = false;
            err = te;
        }
        bodyStart = bodyEnd = -1;
    };
    int line = 0;
    for (int p = 0; p < len;) {
        int e = p;
        while (e < len && text[e] != '\n') e++;
        line++;
        int a = p, b = e;
        while (a < b && isSpace(text[a])) a++;
        while (b > a && isSpace(text[b - 1])) b--;
        if (b - a >= 2 && text[a] == '-' && text[a + 1] == '-') {  // -- a name (or a comment)
            finish();
            a += 2;
            while (a < b && isSpace(text[a])) a++;
            const int n = b - a > kTemplateNameLen ? kTemplateNameLen : b - a;
            memcpy(pending, text + a, (size_t)n);
            pending[n] = 0;
            pendingLine = line;
        } else if (b == a) {  // a blank line ends a block
            finish();
        } else if (bodyStart >= 0) {
            bodyEnd = b;
        } else if (!pending[0]) {
            setErr(err, ok, line, "a block needs a -- name line above it%s", "");
            while (e < len) {  // skip the rest of this block
                int f = e + 1, g;
                for (g = f; g < len && text[g] != '\n'; g++) {}
                int x = f;
                while (x < g && isSpace(text[x])) x++;
                if (x == g || (g - x >= 2 && text[x] == '-' && text[x + 1] == '-')) break;
                e = g;
                line++;
            }
        } else {
            memcpy(name, pending, sizeof name);
            nameLine = pendingLine;
            pending[0] = 0;
            bodyStart = a;
            bodyEnd = b;
        }
        p = e + 1;
    }
    finish();
    return ok;
}

bool expandTemplate(const char* code, const char (*names)[16], Text& out, int& missing) {
    out.clear();
    missing = 0;
    for (const char* c = code; *c; c++) {
        if (*c == '{') {
            int n = 0;
            const char* d = c + 1;
            while (*d >= '0' && *d <= '9') n = n * 10 + (*d++ - '0');
            if (*d == '}' && d > c + 1) {
                if (n < 1 || n > kInstrumentSlots || !names[n - 1][0]) {
                    missing = n;
                    return false;
                }
                out += names[n - 1];
                c = d;
                continue;
            }
        }
        out += *c;
    }
    return !out.overflowed();
}

}  // namespace tc
TC_COLD_END
