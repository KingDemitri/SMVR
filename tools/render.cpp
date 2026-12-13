// Offline renderer: raw float32 stereo in -> SMVR engine -> raw float32 stereo out.
// usage: render in.f32 out.f32 [sr=44100] [block=512] [tail=6] [key=value ...]
#include "../src/engine/smvr_engine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

template <typename T> static void assign (T& d, double v) { d = (T) v; }
static void assign (bool& d, double v) { d = v > 0.5; }
static void setParam (smvr::Params& p, const std::string& k, double v)
{
#define P(name) if (k == #name) { assign (p.name, v); return; }
    P(grainMix) P(density) P(sizeMs) P(memory) P(octUp) P(octDown) P(fifth) P(detune) P(spread) P(reverse)
    P(root) P(scale) P(strength) P(verb) P(verbTime) P(dark) P(echo) P(echoDiv) P(feedback)
    P(gate) P(sens) P(hold16) P(release16) P(floorDb) P(punchDb) P(punchMs)
    P(toneDb) P(lowCut) P(width) P(mix) P(outDb) P(bypass) P(bpm)
#undef P
    std::fprintf (stderr, "unknown param %s\n", k.c_str());
    std::exit (2);
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: render in.f32 out.f32 [k=v...]\n"); return 1; }
    double sr = 44100, tail = 6; int block = 512;
    smvr::Params p;
    for (int i = 3; i < argc; ++i)
    {
        std::string a = argv[i]; auto eq = a.find ('=');
        if (eq == std::string::npos) continue;
        std::string k = a.substr (0, eq); double v = std::atof (a.c_str() + eq + 1);
        if (k == "sr") sr = v; else if (k == "block") block = (int) v; else if (k == "tail") tail = v; else setParam (p, k, v);
    }
    FILE* f = std::fopen (argv[1], "rb");
    if (! f) return 1;
    std::vector<float> in;
    float buf[4096];
    size_t got;
    while ((got = std::fread (buf, sizeof (float), 4096, f)) > 0) in.insert (in.end(), buf, buf + got);
    std::fclose (f);
    const size_t frames = in.size() / 2, total = frames + (size_t) (tail * sr);
    std::vector<float> L (total, 0.0f), R (total, 0.0f);
    for (size_t i = 0; i < frames; ++i) { L[i] = in[2 * i]; R[i] = in[2 * i + 1]; }
    auto* e = new smvr::Engine();
    e->prepare (sr, block);
    for (size_t pos = 0; pos < total; pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, total - pos);
        e->process (L.data() + pos, R.data() + pos, n, p);
    }
    std::fprintf (stderr, "latency %d samples, tail %.2fs\n", e->getLatencySamples(), e->tailSeconds (p));
    // remove latency so the output lines up with the input
    const size_t lat = (size_t) e->getLatencySamples();
    FILE* o = std::fopen (argv[2], "wb");
    for (size_t i = lat; i < total; ++i) { float s[2] = { L[i], R[i] }; std::fwrite (s, sizeof (float), 2, o); }
    std::fclose (o);
    delete e;
    return 0;
}
