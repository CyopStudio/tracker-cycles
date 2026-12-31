// Plays a list of steps on the CP303 engine's sound code on a PC, for compare.py.
// stdin: "rate <Hz>", "set <name> <value>", "on <second> <note> <accent> <slid>",
// "off <second>", "end <second>"; stdout: 32-bit float samples, mono.
#include "../../engines/tb303_dsp.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

int main()
{
    float rate = 44100.0f;
    tb303::Params p;
    const std::map<std::string, float*> floats = {
        { "sawcurve", &p.sawCurve },   { "sqbias", &p.sqBias },         { "sqslope", &p.sqSlope },
        { "ffreq", &p.cutoff },        { "res", &p.res },               { "resmax", &p.resMax },
        { "fdrive", &p.filterDrive },  { "env", &p.envMod },            { "dec", &p.decay },
        { "fatk", &p.attack },         { "accamt", &p.accent },         { "accbuild", &p.accentBuild },
        { "slidetime", &p.slideTime }, { "drive", &p.drive },           { "asym", &p.asym },
        { "drift", &p.drift },         { "quirk", &p.quirk },           { "tune", &p.tune },
        { "volume", &p.volume },
    };
    struct Event
    {
        size_t at;
        char kind; // 'n', 'f'
        float note;
        bool accent;
        bool slid;
    };
    std::vector<Event> events;
    size_t end = 0;
    char line[200];
    while (fgets(line, sizeof(line), stdin) != nullptr)
    {
        char name[40];
        double a = 0, b = 0;
        int accent = 0, slid = 0;
        if (sscanf(line, "rate %lf", &a) == 1)
        {
            rate = static_cast<float>(a);
        }
        else if (sscanf(line, "set %39s %lf", name, &a) == 2)
        {
            const std::string key = name;
            if (key == "wave")
            {
                p.square = a > 0.5;
            }
            else if (key == "ftype")
            {
                p.diode = a > 0.5;
            }
            else if (key == "unit")
            {
                p.unit = static_cast<int>(a);
            }
            else if (floats.count(key) != 0)
            {
                *floats.at(key) = static_cast<float>(a);
            }
            else
            {
                fprintf(stderr, "no parameter %s\n", name);
                return 1;
            }
        }
        else if (sscanf(line, "on %lf %lf %d %d", &a, &b, &accent, &slid) == 4)
        {
            events.push_back({ size_t(a * rate), 'n', float(b), accent != 0, slid != 0 });
        }
        else if (sscanf(line, "off %lf", &a) == 1)
        {
            events.push_back({ size_t(a * rate), 'f', 0, false, false });
        }
        else if (sscanf(line, "end %lf", &a) == 1)
        {
            end = size_t(a * rate);
        }
    }

    tb303::Voice voice(rate);
    voice.params = p;
    std::vector<float> out(end);
    size_t at = 0;
    for (const Event& e : events)
    {
        const size_t until = std::min(e.at, end);
        if (until > at)
        {
            voice.render(out.data() + at, until - at);
            at = until;
        }
        if (e.kind == 'n')
        {
            voice.noteOn(e.note, e.accent, e.slid);
        }
        else
        {
            voice.noteOff();
        }
    }
    voice.render(out.data() + at, end - at);
    fwrite(out.data(), sizeof(float), out.size(), stdout);
}
