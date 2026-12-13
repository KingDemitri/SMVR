// Headless tests that drive the real SMVR processor and editor.
// Run under xvfb-run on Linux. SMVR_QUICK=1 skips the long preset sweep.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <cstdio>
#include <random>
#include <thread>

#if JUCE_LINUX
 #include <X11/Xlib.h>
#endif

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)
#define INFO(...) do { std::printf ("  "); std::printf (__VA_ARGS__); std::printf ("\n"); } while (0)

static juce::File outDir() { return juce::File::getCurrentWorkingDirectory().getChildFile ("test-out"); }

// ------------------------------------------------------------------ signals
static std::vector<float> arp (double sr, double seconds, double semis, double bpm = 120.0)
{
    // plucky Eb-major arpeggio in 16ths (saw, 12 harmonics, fast decay)
    const int notes[] = { 63, 67, 70, 75, 67, 70, 74, 79, 62, 65, 70, 74, 67, 70, 75, 72 };
    const size_t n = (size_t) (seconds * sr);
    std::vector<float> x (n, 0.0f);
    const double step = 60.0 / bpm / 4.0;
    for (int k = 0; k * step < seconds; ++k)
    {
        const double f = 440.0 * std::pow (2.0, (notes[k % 16] + semis - 69) / 12.0);
        const size_t s0 = (size_t) (k * step * sr);
        for (size_t i = s0; i < std::min (n, s0 + (size_t) (0.5 * sr)); ++i)
        {
            const double t = (double) (i - s0) / sr;
            double v = 0;
            for (int h = 1; h <= 12 && f * h < sr * 0.45; ++h) v += std::sin (2 * M_PI * f * h * t) / h;
            x[i] += (float) (0.25 * v * std::exp (-t / 0.15) * std::min (1.0, t / 0.002));
        }
    }
    // normalise to -9 dBFS peak, a typical synth level
    float pk = 0;
    for (float v : x) pk = std::max (pk, std::abs (v));
    const float g = pk > 0 ? std::pow (10.0f, -9.0f / 20.0f) / pk : 1.0f;
    for (float& v : x) v *= g;
    return x;
}

static void setP (SmvrProcessor& p, const char* id, float real)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter (id));
    prm->setValueNotifyingHost (prm->convertTo0to1 (real));
}

// process a mono signal (copied to both channels) followed by `tail` seconds of silence
static juce::AudioBuffer<float> run (SmvrProcessor& p, const std::vector<float>& in, double sr, double tail, int block = 512)
{
    const int n = (int) in.size() + (int) (tail * sr);
    juce::AudioBuffer<float> out (2, n);
    out.clear();
    for (int i = 0; i < (int) in.size(); ++i) { out.setSample (0, i, in[(size_t) i]); out.setSample (1, i, in[(size_t) i]); }
    juce::MidiBuffer midi;
    for (int pos = 0; pos < n; pos += block)
    {
        const int m = std::min (block, n - pos);
        juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, pos, m);
        p.processBlock (view, midi);
    }
    return out;
}

static double rmsDb (const juce::AudioBuffer<float>& b, int s0, int s1)
{
    double e = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = s0; i < s1; ++i) e += (double) b.getSample (c, i) * b.getSample (c, i);
    return 10 * std::log10 (e / std::max (1, (s1 - s0) * b.getNumChannels()) + 1e-30);
}

static double peakDb (const juce::AudioBuffer<float>& b, int s0, int s1)
{
    float pk = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = s0; i < s1; ++i) pk = std::max (pk, std::abs (b.getSample (c, i)));
    return 20 * std::log10 (pk + 1e-30);
}

// level while the effect is sounding: mean of the 50 ms windows within 20 dB of the loudest
static double activeDb (const juce::AudioBuffer<float>& b, int s0, int s1, double sr)
{
    const int w = (int) (0.05 * sr);
    std::vector<double> lv;
    for (int s = s0; s + w <= s1; s += w) lv.push_back (rmsDb (b, s, s + w));
    if (lv.empty()) return -300;
    const double mx = *std::max_element (lv.begin(), lv.end());
    double e = 0; int n = 0;
    for (double v : lv) if (v > mx - 20) { e += std::pow (10.0, v / 10); ++n; }
    return 10 * std::log10 (e / std::max (1, n));
}

static bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i))) return false;
    return true;
}

// weighted mean distance (cents) of the strongest partials from the nearest scale note
static std::pair<double, double> centsOff (const juce::AudioBuffer<float>& b, int s0, int s1, double sr, int root, int scale)
{
    std::vector<double> tg;
    const auto& sc = smvr::scales()[(size_t) scale];
    for (int m = 20; m < 120; ++m)
    {
        const int pc = ((m - root) % 12 + 12) % 12;
        for (int j = 0; j < sc.count; ++j) if (sc.pcs[j] == pc) tg.push_back (std::log2 (440.0 * std::pow (2.0, (m - 69) / 12.0)));
    }
    const int N = 8192;
    smvr::FFT fft; fft.init (N);
    std::vector<std::complex<double>> X ((size_t) N);
    double wsum = 0, csum = 0, inKey = 0, count = 0;
    for (int s = s0; s + N < s1; s += 2048)
    {
        for (int i = 0; i < N; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2 * M_PI * i / N);
            X[(size_t) i] = { 0.5 * (b.getSample (0, s + i) + b.getSample (1, s + i)) * w, 0.0 };
        }
        fft.run (X.data(), false);
        std::vector<double> L (N / 2);
        double mx = -400;
        for (int k = 0; k < N / 2; ++k) { L[(size_t) k] = 20 * std::log10 (std::abs (X[(size_t) k]) + 1e-12); mx = std::max (mx, L[(size_t) k]); }
        std::vector<std::pair<double, int>> pk;
        for (int k = 3; k < N / 2 - 3; ++k)
        {
            const double f = k * sr / N;
            if (f < 100 || f > 2000) continue;
            if (L[(size_t) k] > L[(size_t) k - 1] && L[(size_t) k] >= L[(size_t) k + 1] && L[(size_t) k] > mx - 40
                && L[(size_t) k] - std::min (L[(size_t) k - 3], L[(size_t) k + 3]) > 10)
                pk.push_back ({ L[(size_t) k], k });
        }
        std::sort (pk.rbegin(), pk.rend());
        for (size_t j = 0; j < std::min<size_t> (4, pk.size()); ++j)
        {
            const int k = pk[j].second;
            const double a = L[(size_t) k - 1], bb = L[(size_t) k], c = L[(size_t) k + 1];
            const double d = 0.5 * (a - c) / (a - 2 * bb + c);
            const double lf = std::log2 ((k + d) * sr / N);
            double best = 1e9;
            for (double t : tg) best = std::min (best, std::abs (t - lf) * 1200);
            const double w = std::pow (10.0, bb / 20);
            wsum += w; csum += w * best; inKey += best < 15 ? 1 : 0; count += 1;
        }
    }
    return { csum / std::max (1e-30, wsum), 100.0 * inKey / std::max (1.0, count) };
}

// ------------------------------------------------------------------ tests
static void testHelp()
{
    std::printf ("[help]\n");
    for (auto& d : smvr::paramTable())
        CHECK (juce::String (d.help).length() > 10, "no help text for %s", d.id);
    for (const char* id : { "preset", "save", "help", "logo" })
        CHECK (juce::String (smvr::helpFor (id)).isNotEmpty(), "no help text for %s", id);
}

static void testPresets (bool quick)
{
    std::printf ("[presets]\n");
    const double sr = 48000;
    auto in = arp (sr, quick ? 3.0 : 6.0, 0.0);
    juce::AudioBuffer<float> inBuf (2, (int) in.size());
    for (int i = 0; i < (int) in.size(); ++i) { inBuf.setSample (0, i, in[(size_t) i]); inBuf.setSample (1, i, in[(size_t) i]); }
    const double inRms = activeDb (inBuf, 0, (int) in.size(), sr);
    std::vector<double> levels;
    const auto& all = smvr::factoryPresets();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        auto p = std::make_unique<SmvrProcessor>(); // one engine per preset is also what a fresh insert does
        p->prepareToPlay (sr, 512);
        p->loadFactoryPreset (i);
        const double tail = p->getTailLengthSeconds() + 0.5;
        auto out = run (*p, in, sr, tail);
        const int act = (int) in.size(), lat = p->getLatencySamples();
        const double lv = activeDb (out, lat, act + lat, sr) - inRms;
        const double pk = peakDb (out, 0, out.getNumSamples());
        const double end = peakDb (out, out.getNumSamples() - (int) (0.3 * sr), out.getNumSamples());
        levels.push_back (lv);
        INFO ("%-28s level %+5.1f dB vs input  peak %+5.1f dBFS  end %6.1f dBFS  tail %.1fs",
              (all[(size_t) i].style + " / " + all[(size_t) i].name).c_str(), lv, pk, end, tail);
        CHECK (allFinite (out), "non-finite output in %s", all[(size_t) i].name.c_str());
        CHECK (pk < 0.0, "%s peaks at %+.1f dBFS", all[(size_t) i].name.c_str(), pk);
        CHECK (end < -90.0, "%s does not release to silence (%.1f dBFS)", all[(size_t) i].name.c_str(), end);
    }
    auto sorted = levels; std::sort (sorted.begin(), sorted.end());
    const double med = sorted[sorted.size() / 2];
    for (size_t i = 0; i < levels.size(); ++i)
        CHECK (std::abs (levels[i] - med) < 3.0, "%s level %+.1f dB is far from the others (median %+.1f)", all[i].name.c_str(), levels[i], med);

    // same check with one processor kept across presets, like a host
    auto p = std::make_unique<SmvrProcessor>();
    p->prepareToPlay (sr, 256);
    for (int i = 0; i < (int) all.size(); ++i)
    {
        p->loadFactoryPreset (i);
        auto out = run (*p, arp (sr, 1.5, 0.0), sr, 0.5, 256);
        CHECK (allFinite (out) && peakDb (out, 0, out.getNumSamples()) < 0.0, "kept engine: %s bad output", all[(size_t) i].name.c_str());
    }
}

static void testNull()
{
    std::printf ("[null / bypass / latency]\n");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        for (int mode = 0; mode < 2; ++mode)
        {
            SmvrProcessor p;
            p.prepareToPlay (sr, 333);
            if (mode == 0) setP (p, "mix", 0.0f); else setP (p, "bypass", 1.0f);
            auto in = arp (sr, 2.0, 0.37);
            auto out = run (p, in, sr, 0.2, 333);
            const int lat = p.getLatencySamples();
            double e = 0, s = 0;
            const int start = (int) (0.2 * sr);
            for (int i = start; i < (int) in.size(); ++i)
                for (int c = 0; c < 2; ++c)
                {
                    const double d = out.getSample (c, i + lat) - in[(size_t) i];
                    e += d * d; s += (double) in[(size_t) i] * in[(size_t) i];
                }
            const double r = 10 * std::log10 (e / s + 1e-30);
            INFO ("%s at %.0f Hz: residual %.1f dB (latency %d)", mode == 0 ? "mix 0" : "bypass", sr, r, lat);
            CHECK (r < -80.0, "%s null test fails at %.0f Hz (%.1f dB)", mode == 0 ? "mix 0" : "bypass", sr, r);
        }
    }
}

static void testKeyLock()
{
    std::printf ("[key lock]\n");
    const double sr = 48000;
    SmvrProcessor p;
    p.prepareToPlay (sr, 512);
    for (auto [id, v] : std::initializer_list<std::pair<const char*, float>> {
             { "grainMix", 0 }, { "verb", 0 }, { "echo", 0 }, { "gate", 0 }, { "width", 100 }, { "tone", 0 }, { "lowCut", 20 },
             { "root", 3 }, { "scale", 2 }, { "strength", 100 } })
        setP (p, id, v);
    auto in = arp (sr, 6.0, 1.0); // a semitone out of key
    juce::AudioBuffer<float> inBuf (2, (int) in.size());
    for (int i = 0; i < (int) in.size(); ++i) { inBuf.setSample (0, i, in[(size_t) i]); inBuf.setSample (1, i, in[(size_t) i]); }
    auto [c0, k0] = centsOff (inBuf, 0, (int) in.size(), sr, 3, 2);
    auto out = run (p, in, sr, 0.2);
    auto [c1, k1] = centsOff (out, p.getLatencySamples(), (int) in.size(), sr, 3, 2);
    INFO ("before: %.0f cents off, %.0f%% in key   after: %.0f cents off, %.0f%% in key", c0, k0, c1, k1);
    CHECK (c1 < 25 && k1 > 60, "key lock does not pull the input into key");
}

static void testState()
{
    std::printf ("[state]\n");
    std::mt19937 rng (7);
    SmvrProcessor a;
    a.prepareToPlay (48000, 512);
    for (auto* prm : a.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
            rp->setValueNotifyingHost (std::uniform_real_distribution<float> (0, 1) (rng));
    a.setPresetName ("Wash / Test Name");
    a.uiScale = 0.8f;
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    SmvrProcessor b;
    b.setStateInformation (mb.getData(), (int) mb.getSize());
    for (int i = 0; i < a.getParameters().size(); ++i)
    {
        const float va = a.getParameters()[i]->getValue(), vb = b.getParameters()[i]->getValue();
        CHECK (std::abs (va - vb) < 1e-4f, "param %s not restored (%f vs %f)",
               a.getParameters()[i]->getName (64).toRawUTF8(), va, vb);
    }
    CHECK (b.getPresetName() == "Wash / Test Name", "preset name not restored");
    CHECK (std::abs (b.uiScale.load() - 0.8f) < 1e-4f, "ui scale not restored");

    // user preset file round trip
    auto f = outDir().getChildFile ("roundtrip.smvrpreset");
    CHECK (a.saveUserPreset (f, "User"), "saving a preset failed");
    SmvrProcessor c;
    CHECK (c.loadUserPreset (f), "loading a preset failed");
    for (int i = 0; i < a.getParameters().size(); ++i)
    {
        if (a.getParameters()[i] == a.getBypassParameter()) continue;
        CHECK (std::abs (a.getParameters()[i]->getValue() - c.getParameters()[i]->getValue()) < 1e-3f, "preset file lost %s",
               a.getParameters()[i]->getName (64).toRawUTF8());
    }
}

static void testInstantDestroy()
{
    std::printf ("[instant destroy]\n");
    juce::MemoryBlock mb;
    {
        SmvrProcessor a;
        a.loadFactoryPreset (5);
        a.getStateInformation (mb);
    }
    const double rates[] = { 44100, 48000, 88200, 96000 };
    for (int i = 0; i < 20; ++i)
    {
        auto p = std::make_unique<SmvrProcessor>();
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        p->prepareToPlay (rates[i % 4], 64 << (i % 4));
        if (i % 3 == 0) { std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditor()); }
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    INFO ("20 instances created and destroyed");
}

static void testEditorSize()
{
    std::printf ("[editor size]\n");
    SmvrProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    const float def = p.settings->defaultScale();
    CHECK (std::abs (ed->getWidth() - ui::kW * def) < 3, "editor opens at %d, expected %d", ed->getWidth(), (int) (ui::kW * def));
    auto* se = dynamic_cast<SmvrEditor*> (ed.get());
    int zero = 0;
    for (auto& k : se->getBody().knobs) zero += k->slider.getWidth() == 0;
    for (auto& c : se->getBody().choices) zero += c->box.getWidth() == 0;
    CHECK (zero == 0, "%d controls have no size", zero);
    // tooltips on every control
    int noTip = 0;
    for (auto& k : se->getBody().knobs) noTip += k->slider.getTooltip().isEmpty();
    for (auto& c : se->getBody().choices) noTip += c->box.getTooltip().isEmpty();
    for (auto& t : se->getBody().toggles) noTip += t->button.getTooltip().isEmpty();
    CHECK (noTip == 0, "%d controls have no help tip", noTip);

    outDir().createDirectory();
    for (float s : { 1.0f, 0.6f })
    {
        ed->setSize ((int) (ui::kW * s), (int) (ui::kH * s));
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::PNGImageFormat png;
        juce::FileOutputStream os (outDir().getChildFile ("editor_" + juce::String ((int) (s * 100)) + ".png"));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (img, os);
    }
    ed->setSize ((int) (ui::kW * 0.75f), (int) (ui::kH * 0.75f));
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    ed.reset();
    SmvrProcessor q;
    q.setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<juce::AudioProcessorEditor> ed2 (q.createEditor());
    CHECK (std::abs (ed2->getWidth() - ui::kW * 0.75f) < 3, "saved size not restored: %d", ed2->getWidth());
}

// ------------------------------------------------------------------ click storm
struct AudioThread : juce::Thread
{
    SmvrProcessor& p;
    explicit AudioThread (SmvrProcessor& pr) : juce::Thread ("audio"), p (pr) {}
    void run() override
    {
        juce::AudioBuffer<float> b (2, 256);
        juce::MidiBuffer m;
        auto sig = arp (48000, 4.0, 0.0);
        size_t pos = 0;
        while (! threadShouldExit())
        {
            for (int i = 0; i < 256; ++i) { const float v = sig[pos++ % sig.size()]; b.setSample (0, i, v); b.setSample (1, i, v); }
            p.processBlock (b, m);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                    if (! std::isfinite (b.getSample (c, i))) bad = true;
            Thread::sleep (1);
        }
    }
    std::atomic<bool> bad { false };
};

static juce::int64 tms = 1000;
static void mouse (juce::ComponentPeer* peer, juce::Point<float> pt, juce::ModifierKeys mods)
{
    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pt, mods, 0.0f, 0.0f, tms += 20);
}
static juce::Point<float> peerPos (juce::Component& top, juce::Component& c, juce::Point<int> local)
{
    return top.getLocalPoint (&c, local).toFloat();
}
static void click (juce::ComponentPeer* peer, juce::Point<float> pt, bool right = false)
{
    const auto btn = right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier;
    mouse (peer, pt, {});
    mouse (peer, pt, juce::ModifierKeys (btn));
    mouse (peer, pt, {});
}
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static int clickInsidePopups()
{
    int clicks = 0;
    auto& d = juce::Desktop::getInstance();
    for (int i = d.getNumComponents() - 1; i >= 0; --i)
    {
        auto* c = d.getComponent (i);
        if (c == nullptr || dynamic_cast<juce::AudioProcessorEditor*> (c) != nullptr) continue;
        if (auto* peer = c->getPeer())
        {
            const juce::Point<float> pt ((float) c->getWidth() / 2, std::min (24.0f, (float) c->getHeight() / 2));
            mouse (peer, pt, {});
            pump (30);
            if (c->isShowing()) { click (peer, pt); ++clicks; }
            break;
        }
    }
    pump (40);
    juce::PopupMenu::dismissAllActiveMenus();
    pump (40);
    return clicks;
}

static void testClickStorm()
{
    std::printf ("[click storm]\n");
    SmvrProcessor p;
    p.prepareToPlay (48000, 256);
    AudioThread audio (p);
    audio.startThread();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* se = dynamic_cast<SmvrEditor*> (ed.get());
    ed->setTopLeftPosition (20, 20);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (200);
    auto* peer = ed->getPeer();
    CHECK (peer != nullptr, "editor has no window");
    if (peer == nullptr) { audio.stopThread (2000); return; }

    int knobMoves = 0, knobs = 0, popups = 0, popupClicks = 0, toggles = 0;
    auto& body = se->getBody();
    const int desk0 = juce::Desktop::getInstance().getNumComponents();
    for (int sweep = 0; sweep < 2; ++sweep)
    {
        for (auto& k : body.knobs)
        {
            ++knobs;
            auto* prm = p.apvts.getParameter (k->def.id);
            const float before = prm->getValue();
            auto c = k->slider.getLocalBounds().getCentre();
            const auto start = peerPos (*ed, k->slider, c);
            mouse (peer, start, {});
            mouse (peer, start, juce::ModifierKeys::leftButtonModifier);
            for (int s = 1; s <= 8; ++s)
                mouse (peer, start + juce::Point<float> (0, (sweep == 0 ? -1.0f : 1.0f) * 9.0f * (float) s), juce::ModifierKeys::leftButtonModifier);
            mouse (peer, start + juce::Point<float> (0, (sweep == 0 ? -72.0f : 72.0f)), {});
            if (std::abs (prm->getValue() - before) > 1e-5f) ++knobMoves;
            // double click resets to default
            click (peer, start); click (peer, start);
        }
        for (auto& c : body.choices)
        {
            click (peer, peerPos (*ed, c->box, c->box.getLocalBounds().getCentre()));
            pump (60);
            if (juce::Desktop::getInstance().getNumComponents() > desk0) ++popups;
            popupClicks += clickInsidePopups();
        }
        for (auto& t : body.toggles)
        {
            const bool before = t->button.getToggleState();
            click (peer, peerPos (*ed, t->button, t->button.getLocalBounds().getCentre()));
            pump (20);
            if (t->button.getToggleState() != before) ++toggles;
            click (peer, peerPos (*ed, t->button, t->button.getLocalBounds().getCentre()));
        }
        // header buttons (not Save: it opens an OS file dialog)
        for (auto* b : { &body.prevButton, &body.nextButton, &body.helpButton, &body.helpButton })
        {
            click (peer, peerPos (*ed, *b, b->getLocalBounds().getCentre()));
            pump (20);
        }
        for (auto* b : { &body.presetButton, &body.logo })
        {
            click (peer, peerPos (*ed, *b, b->getLocalBounds().getCentre()));
            pump (60);
            if (juce::Desktop::getInstance().getNumComponents() > desk0) ++popups;
            popupClicks += clickInsidePopups();
        }
        // right clicks and clicks on empty areas
        for (int i = 0; i < 40; ++i)
        {
            const juce::Point<float> pt ((float) (37 * i % ed->getWidth()), (float) (53 * i % ed->getHeight()));
            click (peer, pt, i % 5 == 0);
            pump (5);
            juce::PopupMenu::dismissAllActiveMenus();
        }
        ed->setSize ((int) (ui::kW * (sweep == 0 ? 0.7f : 1.1f)), (int) (ui::kH * (sweep == 0 ? 0.7f : 1.1f)));
        pump (50);
    }
    // random automation from another thread while the editor is open
    std::atomic<bool> stop { false };
    std::thread automate ([&] {
        std::mt19937 r (3);
        while (! stop)
        {
            auto& ps = p.getParameters();
            auto* prm = ps[(int) (r() % (unsigned) ps.size())];
            prm->setValueNotifyingHost (std::uniform_real_distribution<float> (0, 1) (r));
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
    });
    pump (1500);
    stop = true;
    automate.join();
    pump (100);
    audio.stopThread (2000);
    INFO ("knobs moved by drag: %d of %d, toggles flipped: %d, popups opened: %d, clicks inside popups: %d",
          knobMoves, knobs, toggles, popups, popupClicks);
    CHECK (knobMoves >= knobs * 9 / 10, "drags did not reach the knobs (%d of %d)", knobMoves, knobs);
    CHECK (toggles >= (int) body.toggles.size(), "toggle clicks did not land");
    CHECK (popups > 0 && popupClicks > 0, "menus never opened or were never clicked");
    CHECK (! audio.bad, "audio went non-finite during the click storm");
    juce::PopupMenu::dismissAllActiveMenus();
    ed->removeFromDesktop();
    ed.reset();
    pump (100);
}

int main()
{
#if JUCE_LINUX
    // Xvfb drops atoms when its last client disconnects: create the WM atoms JUCE looks up and keep this connection open.
    Display* keepAlive = XOpenDisplay (nullptr);
    if (keepAlive != nullptr)
        for (const char* a : { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN",
                               "_NET_WM_STATE_HIDDEN", "_MOTIF_WM_HINTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL",
                               "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_PID", "_NET_WM_NAME", "_NET_WM_ICON", "_NET_FRAME_EXTENTS",
                               "_NET_WM_PING", "_NET_ACTIVE_WINDOW", "XdndAware", "UTF8_STRING", "CLIPBOARD", "TARGETS" })
            XInternAtom (keepAlive, a, False);
#endif
    juce::ScopedJuceInitialiser_GUI gui;
    const bool quick = juce::SystemStats::getEnvironmentVariable ("SMVR_QUICK", "0") == "1";
    outDir().createDirectory();

    testHelp();
    testNull();
    testKeyLock();
    testState();
    testInstantDestroy();
    testEditorSize();
    testPresets (quick);
    testClickStorm();

    std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
#if JUCE_LINUX
    if (keepAlive != nullptr) XCloseDisplay (keepAlive);
#endif
    return failures == 0 ? 0 : 1;
}
