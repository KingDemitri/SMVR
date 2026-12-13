// SMVR engine: grains of the input -> spectral key lock -> dark reverb + synced echo
// -> note gate / punch -> tone -> mix. Portable C++17, no JUCE. All memory is
// allocated in prepare(); process() never allocates or locks.
#pragma once
#include "fft.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace smvr {

// ---------------------------------------------------------------- scales
// Append new scales at the end only: saved projects store the index.
struct ScaleDef { const char* name; int count; int pcs[12]; };
inline const std::array<ScaleDef, 8>& scales()
{
    static const std::array<ScaleDef, 8> s { {
        { "Major",             7, { 0, 2, 4, 5, 7, 9, 11 } },
        { "Minor",             7, { 0, 2, 3, 5, 7, 8, 10 } },
        { "Major (no 4th)",    6, { 0, 2, 4, 7, 9, 11 } },
        { "Major Pentatonic",  5, { 0, 2, 4, 7, 9 } },
        { "Minor Pentatonic",  5, { 0, 3, 5, 7, 10 } },
        { "Dorian",            7, { 0, 2, 3, 5, 7, 9, 10 } },
        { "Harmonic Minor",    7, { 0, 2, 3, 5, 7, 8, 11 } },
        { "Chromatic",        12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    } };
    return s;
}

// echo note values in beats (append only)
inline const std::array<double, 7>& echoDivBeats()
{
    static const std::array<double, 7> d { { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 1.0 / 3.0 } };
    return d;
}

struct Params
{
    // grains
    float grainMix  = 0.70f;  // 0..1 blend of input vs grain cloud going into the lock
    float density   = 60.0f;  // grains per second at full input level
    float sizeMs    = 120.0f; // centre grain length; each grain is size/2 .. size*2
    float memory    = 0.50f;  // seconds of past input grains are taken from
    float octUp     = 0.20f;  // chance of +12
    float octDown   = 0.10f;  // chance of -12
    float fifth     = 0.10f;  // chance of +7
    float detune    = 8.0f;   // cents (random, per grain)
    float spread    = 1.0f;   // stereo spread of grains 0..1
    float reverse   = 0.0f;   // chance a grain plays backwards

    // key lock
    int   root      = 3;      // 0 = C
    int   scale     = 2;      // index into scales()
    float strength  = 1.0f;   // 0 = off (exact pass-through), 1 = fully snapped

    // space
    float verb      = 0.35f;  // reverb amount 0..1
    float verbTime  = 3.0f;   // seconds, low-frequency decay
    float dark      = 0.88f;  // 0..1, how much faster the highs die
    float echo      = 0.25f;  // echo level 0..1
    int   echoDiv   = 2;      // index into echoDivBeats()
    float feedback  = 0.45f;  // 0..0.9

    // rhythm
    bool  gate      = true;
    float sens      = 0.67f;  // 0..1, higher catches softer/overlapping notes
    float hold16    = 0.5f;   // hold in 16ths
    float release16 = 0.6f;   // release time constant in 16ths
    float floorDb   = -30.0f; // wet level between notes
    float punchDb   = 0.0f;   // attack lift
    float punchMs   = 50.0f;

    // output
    float toneDb    = -8.0f;  // high shelf at 2.5 kHz
    float lowCut    = 90.0f;  // Hz
    float width     = 1.45f;  // wet stereo width (side gain), 0..2
    float mix       = 1.0f;
    float outDb     = 0.0f;
    bool  bypass    = false;

    double bpm      = 120.0;
};

// ---------------------------------------------------------------- helpers
struct Rng
{
    uint64_t s = 0x9E3779B97F4A7C15ull;
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    double uni() { return (double) (next() >> 11) * (1.0 / 9007199254740992.0); }
    double gauss() { double a = uni() + 1e-12, b = uni(); return std::sqrt (-2.0 * std::log (a)) * std::cos (2 * M_PI * b); }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double run (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
    void setHighPass (double sr, double f, double q)
    {
        const double w = 2 * M_PI * f / sr, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    void setHighShelf (double sr, double f, double db)
    {
        const double A = std::pow (10.0, db / 40), w = 2 * M_PI * f / sr, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt ((A + 1 / A) * (1 / 0.7 - 1) + 2), sa = 2 * std::sqrt (A) * al;
        const double a0 = (A + 1) - (A - 1) * c + sa;
        b0 = A * ((A + 1) + (A - 1) * c + sa) / a0;
        b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        b2 = A * ((A + 1) + (A - 1) * c - sa) / a0;
        a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        a2 = ((A + 1) - (A - 1) * c - sa) / a0;
    }
};

// power-of-two ring with fractional read
struct Ring
{
    std::vector<float> d; size_t mask = 0; size_t w = 0;
    void init (size_t minSize) { size_t n = 1; while (n < minSize) n <<= 1; d.assign (n, 0.0f); mask = n - 1; w = 0; }
    void clear() { std::fill (d.begin(), d.end(), 0.0f); w = 0; }
    inline void push (float x) { d[w & mask] = x; ++w; }
    inline float tap (size_t delay) const { return d[(w - 1 - delay) & mask]; }
    // delay in samples (>= 0), linear interpolation
    inline float tapFrac (double delay) const
    {
        if (! (delay >= 0)) delay = 0;
        const double maxD = (double) mask - 2;
        if (delay > maxD) delay = maxD;
        const size_t i = (size_t) delay;
        const double fr = delay - (double) i;
        const float a = tap (i), b = tap (i + 1);
        return (float) (a + (b - a) * fr);
    }
};

// ---------------------------------------------------------------- key lock
// Peak-locked phase vocoder: each spectral peak and the bins around it move to the
// nearest allowed pitch. Strength 0 is an exact (delayed) pass-through.
class KeyLock
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        N = sr > 150000 ? 8192 : (sr > 70000 ? 4096 : 2048);
        hop = N / 8;
        nb = N / 2 + 1;
        fft.init (N);
        win.resize ((size_t) N);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2 * M_PI * i / N);
        double s = 0;
        for (int k = 0; k < N; k += hop) s += win[(size_t) k] * win[(size_t) k];
        olaNorm = 1.0 / (s * (double) N);   // includes the 1/N of the inverse FFT
        inFifo.assign ((size_t) N, 0.0); outFifo.assign ((size_t) N, 0.0); outAcc.assign ((size_t) (2 * N), 0.0);
        buf.assign ((size_t) N, {}); Y.assign ((size_t) nb, {});
        mag.assign ((size_t) nb, 0.0); ph.assign ((size_t) nb, 0.0); prevPh.assign ((size_t) nb, 0.0);
        ftrue.assign ((size_t) nb, 0.0); ldb.assign ((size_t) nb, 0.0);
        acc.assign ((size_t) nb, 0.0); lastUsed.assign ((size_t) nb, -10);
        peaks.assign ((size_t) nb, 0);
        reset();
    }
    void reset()
    {
        std::fill (inFifo.begin(), inFifo.end(), 0.0); std::fill (outFifo.begin(), outFifo.end(), 0.0);
        std::fill (outAcc.begin(), outAcc.end(), 0.0); std::fill (prevPh.begin(), prevPh.end(), 0.0);
        std::fill (acc.begin(), acc.end(), 0.0); std::fill (lastUsed.begin(), lastUsed.end(), -10);
        rover = N - hop; frame = 0;
    }
    int latency() const { return N; }

    // log2 frequencies of the allowed notes, ascending; count <= 128
    void setTargets (const double* log2f, int count) { tg = log2f; tgCount = count; }

    inline double process (double x, double strength)
    {
        inFifo[(size_t) rover] = x;
        const double y = outFifo[(size_t) (rover - (N - hop))];
        if (++rover >= N)
        {
            rover = N - hop;
            runFrame (strength);
        }
        return y;
    }

private:
    void runFrame (double strength)
    {
        for (int k = 0; k < N; ++k) buf[(size_t) k] = { inFifo[(size_t) k] * win[(size_t) k], 0.0 };
        fft.run (buf.data(), false);

        if (strength <= 1e-4 || tgCount == 0)
        {
            for (int k = 0; k < nb; ++k) Y[(size_t) k] = buf[(size_t) k];
            // keep phase state current so switching on is smooth
            for (int k = 0; k < nb; ++k) prevPh[(size_t) k] = std::arg (buf[(size_t) k]);
        }
        else
            shiftPeaks (strength);

        for (int k = 0; k < nb; ++k) buf[(size_t) k] = Y[(size_t) k];
        for (int k = 1; k < nb - 1; ++k) buf[(size_t) (N - k)] = std::conj (Y[(size_t) k]);
        fft.run (buf.data(), true);
        for (int k = 0; k < N; ++k) outAcc[(size_t) k] += buf[(size_t) k].real() * win[(size_t) k] * olaNorm;
        for (int k = 0; k < hop; ++k) outFifo[(size_t) k] = outAcc[(size_t) k];
        std::move (outAcc.begin() + hop, outAcc.begin() + hop + N, outAcc.begin());
        std::fill (outAcc.begin() + N, outAcc.end(), 0.0);
        std::move (inFifo.begin() + hop, inFifo.end(), inFifo.begin());
        ++frame;
    }

    void shiftPeaks (double strength)
    {
        const double expectStep = 2 * M_PI * hop / N;
        double maxDb = -400;
        for (int k = 0; k < nb; ++k)
        {
            const auto c = buf[(size_t) k];
            mag[(size_t) k] = std::abs (c);
            ph[(size_t) k] = std::arg (c);
            double d = ph[(size_t) k] - prevPh[(size_t) k] - expectStep * k;
            d = d - 2 * M_PI * std::floor ((d + M_PI) / (2 * M_PI));
            ftrue[(size_t) k] = (k + d * N / (2 * M_PI * hop)) * sr / N;
            prevPh[(size_t) k] = ph[(size_t) k];
            ldb[(size_t) k] = 20 * std::log10 (mag[(size_t) k] + 1e-12);
            maxDb = std::max (maxDb, ldb[(size_t) k]);
        }
        std::fill (Y.begin(), Y.end(), std::complex<double> {});
        int np = 0;
        const double floorDb = maxDb - 80;
        for (int k = 2; k < nb - 2; ++k)
        {
            const double v = ldb[(size_t) k];
            if (v < floorDb || v <= ldb[(size_t) k - 1] || v < ldb[(size_t) k + 1]) continue;
            const double lo = std::min ({ ldb[(size_t) k - 1], ldb[(size_t) k - 2], k > 2 ? ldb[(size_t) k - 3] : v });
            const double hi = std::min ({ ldb[(size_t) k + 1], ldb[(size_t) k + 2], k < nb - 3 ? ldb[(size_t) k + 3] : v });
            if (v - std::max (lo, hi) < 3.0) continue;
            peaks[(size_t) np++] = k;
        }
        for (int j = 0; j < np; ++j)
        {
            const int p = peaks[(size_t) j];
            const int lo = j == 0 ? 0 : (peaks[(size_t) j - 1] + p) / 2;
            const int hi = j == np - 1 ? nb : (p + peaks[(size_t) j + 1]) / 2;
            const double fp = ftrue[(size_t) p];
            double r = 1.0;
            if (fp > 20 && fp < 16000)
            {
                const double lf = std::log2 (fp);
                // binary search nearest target
                int a = 0, b = tgCount - 1;
                while (b - a > 1) { const int m = (a + b) / 2; if (tg[m] < lf) a = m; else b = m; }
                const double t = std::abs (tg[a] - lf) < std::abs (tg[b] - lf) ? tg[a] : tg[b];
                r = std::exp2 ((t - lf) * strength);
            }
            const double fo = fp * r;
            const int po = (int) std::lround (p * r);
            if (po < 1 || po >= nb - 1) continue;
            if (lastUsed[(size_t) po] != frame - 1 && lastUsed[(size_t) po] != frame)
                acc[(size_t) po] = ph[(size_t) p];
            else if (lastUsed[(size_t) po] != frame)
                acc[(size_t) po] += 2 * M_PI * hop * fo / sr;
            lastUsed[(size_t) po] = frame;
            const double base = acc[(size_t) po] - ph[(size_t) p];
            for (int i = lo; i < hi; ++i)
            {
                const int dst = i - p + po;
                if (dst < 0 || dst >= nb) continue;
                Y[(size_t) dst] += std::polar (mag[(size_t) i], base + ph[(size_t) i]);
            }
        }
    }

    double sr = 44100;
    int N = 2048, hop = 256, nb = 1025, rover = 0;
    long frame = 0;
    double olaNorm = 1;
    FFT fft;
    std::vector<double> win, inFifo, outFifo, outAcc, mag, ph, prevPh, ftrue, ldb, acc;
    std::vector<long> lastUsed;
    std::vector<int> peaks;
    std::vector<std::complex<double>> buf, Y;
    const double* tg = nullptr;
    int tgCount = 0;
};

// ---------------------------------------------------------------- reverb (8-line FDN)
class DarkVerb
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static const int base[8] = { 2023, 2341, 2593, 2819, 3089, 3347, 3571, 3863 };
        static const int ap[4] = { 142, 107, 379, 277 };
        for (int i = 0; i < 8; ++i) { len[i] = (int) std::lround (base[i] * sr / 44100.0); lines[i].init ((size_t) len[i] + 8); }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 4; ++i) { apLen[c][i] = (int) std::lround ((ap[i] + c * 23) * sr / 44100.0); apBuf[c][i].init ((size_t) apLen[c][i] + 4); }
        pre[0].init ((size_t) (0.05 * sr) + 4); pre[1].init ((size_t) (0.05 * sr) + 4);
        preLen = (int) (0.02 * sr);
        reset();
        setDecay (3.0, 0.5);
    }
    void reset()
    {
        for (auto& l : lines) l.clear();
        for (auto& c : apBuf) for (auto& ab : c) ab.clear();
        pre[0].clear(); pre[1].clear();
        for (double& z : lp) z = 0;
    }
    void setDecay (double rtLow, double rtHigh)
    {
        if (std::abs (rtLow - curLow) < 1e-6 && std::abs (rtHigh - curHigh) < 1e-6) return;
        curLow = rtLow; curHigh = rtHigh;
        double meanG2 = 0;
        for (int i = 0; i < 8; ++i)
        {
            const double gl = std::pow (10.0, -3.0 * len[i] / (rtLow * sr));
            const double gh = std::pow (10.0, -3.0 * len[i] / (rtHigh * sr));
            const double rho = gh / gl;
            a[i] = (1 - rho) / (1 + rho);
            b[i] = gl * (1 - a[i]);
            meanG2 += gl * gl;
        }
        meanG2 /= 8;
        // energy of the tail ~ 1/(1-g^2) (low band); the highs die sooner, so use a blended decay
        const double rtEff = rtLow;
        const double gEff = std::pow (10.0, -3.0 * 2900.0 * sr / 44100.0 / (rtEff * sr));
        norm = std::sqrt (1 - gEff * gEff) * 0.55 * kVerbCal * std::sqrt (std::max (1.0, 1.5 / rtLow));
        (void) meanG2;
    }
    inline void process (double inL, double inR, double& outL, double& outR)
    {
        double x[2] = { inL, inR };
        for (int c = 0; c < 2; ++c)
        {
            pre[c].push ((float) x[c]);
            double v = pre[c].tap ((size_t) preLen);
            for (int i = 0; i < 4; ++i)
            {
                const double d = apBuf[c][i].tap ((size_t) apLen[c][i] - 1);
                const double w = v + 0.6 * d;
                apBuf[c][i].push ((float) w);
                v = d - 0.6 * w;
            }
            x[c] = v;
        }
        double o[8], sum = 0;
        for (int i = 0; i < 8; ++i)
        {
            const double r = lines[i].tap ((size_t) len[i] - 1);
            lp[i] = b[i] * r + a[i] * lp[i];
            o[i] = lp[i];
            sum += o[i];
        }
        sum *= 0.25; // Householder: o - 2/8 * sum
        double L = 0, R = 0;
        for (int i = 0; i < 8; ++i)
        {
            const double inj = (i & 1) ? x[1] : x[0];
            const double sgn = (i & 2) ? -0.5 : 0.5;
            lines[i].push ((float) (o[i] - sum + inj * sgn));
            if (i & 1) R += (i & 4 ? -o[i] : o[i]); else L += (i & 4 ? -o[i] : o[i]);
        }
        outL = L * norm; outR = R * norm;
    }

private:
    static constexpr double kVerbCal = 2.09;
    double sr = 44100, norm = 1, curLow = -1, curHigh = -1;
    int len[8] {}, apLen[2][4] {}, preLen = 0;
    double a[8] {}, b[8] {}, lp[8] {};
    Ring lines[8], apBuf[2][4], pre[2];
};

// ---------------------------------------------------------------- engine
class Engine
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        (void) maxBlock;
        for (auto& k : lock) k.prepare (sr);
        latencySamples = lock[0].latency();
        dryL.init ((size_t) latencySamples + 8); dryR.init ((size_t) latencySamples + 8);
        grainRing.init ((size_t) (4.5 * sr));
        voices.assign (kMaxVoices, Voice {});
        verb.prepare (sr);
        echoL.init ((size_t) (8.5 * sr)); echoR.init ((size_t) (8.5 * sr));
        events.assign (64, 0);
        blk = std::max (1, (int) std::lround (0.005 * sr));
        reset();
    }

    void reset()
    {
        for (auto& k : lock) k.reset();
        dryL.clear(); dryR.clear(); grainRing.clear();
        for (auto& v : voices) v.active = false;
        verb.reset(); echoL.clear(); echoR.clear();
        echoLp[0] = echoLp[1] = echoInLp = 0;
        for (auto& f : hpA) f.reset();
        for (auto& f : hpB) f.reset();
        for (auto& f : shelf) f.reset();
        for (int j = 0; j < kHist; ++j) { hist[j] = -200; histT[j] = 0; }
        env = 0; blkMax = -200; prevBlkDb = -200; peakHold = -200; blkPos = 0; sinceOnset = 1 << 30;
        inTime = 0; outTime = 0; evHead = evTail = 0;
        gateT = 1 << 30; gateOld = 0; gateVal = 0; punchOld = 0; punchT = 1 << 30;
        echoSmooth = -1; bypassMix = cur.bypass ? 1.0 : 0.0;
        sm = Smooth {};
        smInit = false;
        rng.s = 0x9E3779B97F4A7C15ull;
    }

    int getLatencySamples() const { return latencySamples; }

    double tailSeconds (const Params& p) const
    {
        const double beat = 60.0 / std::max (20.0, p.bpm);
        const double t = echoDivBeats()[(size_t) std::clamp (p.echoDiv, 0, (int) echoDivBeats().size() - 1)] * beat;
        const double fb = std::clamp ((double) p.feedback, 0.01, 0.9);
        const double echoTail = p.echo > 0.001f ? t * (1.0 + std::log (0.001) / std::log (fb)) : 0.0;
        const double verbTail = p.verb > 0.001f ? p.verbTime * 1.6 : 0.0;
        return std::max (echoTail, verbTail) + p.memory + 0.3 + latencySamples / sr;
    }

    void process (float* L, float* R, int n, const Params& p)
    {
        setParams (p);
        const auto& sc = scales()[(size_t) std::clamp (p.scale, 0, (int) scales().size() - 1)];
        buildTargets (p.root, sc);
        for (auto& k : lock) k.setTargets (targets, targetCount);

        const double beat = 60.0 / std::clamp (p.bpm, 20.0, 400.0);
        const double s16 = beat / 4;
        const double echoTarget = echoDivBeats()[(size_t) std::clamp (p.echoDiv, 0, (int) echoDivBeats().size() - 1)] * beat * sr;
        if (echoSmooth < 0) echoSmooth = echoTarget;
        const double echoCoef = 1.0 - std::exp (-1.0 / (0.08 * sr));
        const double fb = std::clamp ((double) p.feedback, 0.0, 0.9);
        const double eLp = 1.0 - std::exp (-2 * M_PI * 3000.0 / sr);
        const double loopLp = 1.0 - std::exp (-2 * M_PI * 6000.0 / sr);

        // Sensitivity: up to the default (0.67) only sharp attacks count (rise within one 5 ms block),
        // which skips some notes in fast runs and gives the uneven chop. Above it, rises spread over
        // up to 30 ms count too, so slow attacks and every note of a run open the gate.
        const double sensC = std::clamp ((double) p.sens, 0.0, 1.0);
        const double thr = 6.0 - 4.5 * sensC;
        riseBlocks = sensC <= 0.67 ? 1 : 1 + (int) std::lround ((sensC - 0.67) / 0.33 * (kHist - 1));
        riseBlocks = std::clamp (riseBlocks, 1, kHist);
        beatSamples = (int) (beat * sr);
        const double att = std::exp (-1.0 / (0.002 * sr)), rel = std::exp (-1.0 / (0.05 * sr));
        const double holdS = std::max (0.0, (double) p.hold16) * s16 * sr;
        const double relS = std::max (0.005, (double) p.release16 * s16) * sr;
        const double attS = 0.002 * sr;
        const double relCoef = std::exp (-1.0 / relS);
        const double punchTau = std::max (1.0, (double) p.punchMs) * 0.001 * sr;
        const double floorLin = std::pow (10.0, std::min (0.0, (double) p.floorDb) / 20.0);
        const int minGap = (int) (0.08 * sr);

        // grain scheduling
        const double sizeS = std::clamp ((double) p.sizeMs, 10.0, 1000.0) * 0.001;
        const double meanDur = sizeS * 1.5 / std::log (4.0);
        const double overlap = std::max (1.0, p.density * meanDur);
        const double grainNorm = kGrainCal / std::sqrt (overlap * 0.375);
        const double spawnP = std::clamp ((double) p.density, 0.0, 400.0) / sr;
        const double wUp = std::max (0.0f, p.octUp), wDn = std::max (0.0f, p.octDown), wFi = std::max (0.0f, p.fifth);
        const double wSum = wUp + wDn + wFi;
        const double scaleW = wSum > 1.0 ? 1.0 / wSum : 1.0;

        for (int i = 0; i < n; ++i)
        {
            sm.step (target, smInit);
            smInit = true;
            const double xl = L[i], xr = R[i];
            const double mono = 0.5 * (xl + xr);

            // ---- dry path, latency aligned
            dryL.push ((float) xl); dryR.push ((float) xr);
            const double dl = dryL.tap ((size_t) latencySamples), dr = dryR.tap ((size_t) latencySamples);

            // ---- onset detector (input time); events fire in output time
            const double ax = std::abs (mono);
            env = ax > env ? att * (env - ax) + ax : rel * (env - ax) + ax;
            blkMax = std::max (blkMax, env);
            ++sinceOnset;
            if (++blkPos >= blk)
            {
                const double db = 20 * std::log10 (blkMax + 1e-9);
                peakHold = std::max (peakHold - 3.0 * blk / sr, db);
                // rise against the quietest block of the last ~30 ms (attacks can build over several blocks)
                // fallback: nothing for a whole beat while playing -> accept slower rises too
                const int win = sinceOnset > beatSamples ? kHist : riseBlocks;
                int minIdx = 0;
                for (int j = 1; j < win; ++j) if (hist[j] < hist[minIdx]) minIdx = j;
                if (db - hist[minIdx] >= thr && db > peakHold - 40 && db > -80 && sinceOnset >= minGap)
                {
                    // the note started just after the quietest block
                    const int64_t start = histT[minIdx] + blk;
                    pushEvent (std::min (start, inTime - blk + 1) + latencySamples);
                    sinceOnset = 0;
                    for (int j = 0; j < kHist; ++j) hist[j] = db; // don't retrigger on the same rise
                }
                for (int j = kHist - 1; j > 0; --j) { hist[j] = hist[j - 1]; histT[j] = histT[j - 1]; }
                hist[0] = db; histT[0] = inTime - blk + 1;
                prevBlkDb = db; blkMax = 0; blkPos = 0;
            }
            // level gate for grain density
            const double lvDb = 20 * std::log10 (env + 1e-9);
            const double lvGate = std::clamp ((lvDb - (peakHold - 40)) / 12.0, 0.0, 1.0);

            // ---- grains
            grainRing.push ((float) mono);
            if (rng.uni() < spawnP * lvGate) spawn (p, sizeS, wUp * scaleW, wDn * scaleW, wFi * scaleW);
            double gl = 0, gr = 0;
            for (auto& v : voices)
            {
                if (! v.active) continue;
                if (v.wait > 0) { --v.wait; continue; }
                const double ph = (double) v.t / v.len;
                const double w = 0.5 - 0.5 * std::cos (2 * M_PI * ph);
                const double pos = v.reverse ? v.srcEnd - v.t * v.ratio : v.srcStart + v.t * v.ratio;
                const double delay = (double) (grainRing.w - 1) - pos;
                const double s = grainRing.tapFrac (delay) * w;
                gl += s * v.gl; gr += s * v.gr;
                if (++v.t >= v.len) v.active = false;
            }
            gl *= grainNorm; gr *= grainNorm;

            // ---- into the key lock
            const double gm = sm.grainMix;
            const double sl = xl * (1 - gm) + gl * gm, sr2 = xr * (1 - gm) + gr * gm;
            const double kl = lock[0].process (sl, sm.strength);
            const double kr = lock[1].process (sr2, sm.strength);

            // ---- space
            double vl = 0, vr = 0;
            verb.process (kl, kr, vl, vr);
            echoSmooth += echoCoef * (echoTarget - echoSmooth);
            const double eIn = 0.5 * (kl + kr);
            echoInLp += eLp * (eIn - echoInLp);
            const double rL = echoL.tapFrac (echoSmooth - 1), rR = echoR.tapFrac (echoSmooth - 1);
            echoLp[0] += loopLp * (rL - echoLp[0]);
            echoLp[1] += loopLp * (rR - echoLp[1]);
            echoL.push ((float) (echoInLp + fb * echoLp[1]));
            echoR.push ((float) (fb * echoLp[0]));
            double wl = kl * (1 - 0.5 * sm.verb) + vl * sm.verb + rL * sm.echo;
            double wr = kr * (1 - 0.5 * sm.verb) + vr * sm.verb + rR * sm.echo;

            // ---- rhythm (output time)
            while (evTail != evHead && events[evTail & 63] <= outTime)
            {
                gateOld = gateVal;
                gateT = 0;
                punchOld = punchVal;
                punchT = 0;
                ++evTail;
            }
            double g;
            if (gateT < attS) g = gateT / attS;
            else if (gateT < attS + holdS) g = 1;
            else g = std::exp (-(gateT - attS - holdS) / relS);
            gateOld *= relCoef;
            gateVal = std::max (g, gateOld);
            ++gateT;
            punchVal = std::max (std::exp (-punchT / punchTau), punchOld * std::exp (-1.0 / punchTau));
            punchOld *= std::exp (-1.0 / punchTau);
            ++punchT;
            double rg = 1.0;
            if (p.gate) rg = floorLin + (1 - floorLin) * gateVal;
            rg *= std::pow (10.0, sm.punchDb * punchVal / 20.0);
            wl *= rg; wr *= rg;

            // ---- tone + width
            wl = shelf[0].run (hpB[0].run (hpA[0].run (wl)));
            wr = shelf[1].run (hpB[1].run (hpA[1].run (wr)));
            {
                const double mid = 0.5 * (wl + wr), side = 0.5 * (wl - wr) * sm.width;
                wl = mid + side; wr = mid - side;
            }

            const double wetGain = sm.out * kWetTrim;
            double ol = dl * (1 - sm.mix) * sm.out + wl * sm.mix * wetGain;
            double orr = dr * (1 - sm.mix) * sm.out + wr * sm.mix * wetGain;

            // bypass: crossfade to the latency-aligned dry
            const double bt = p.bypass ? 1.0 : 0.0;
            bypassMix += (bt - bypassMix) * bypassCoef;
            if (std::abs (bt - bypassMix) < 1e-5) bypassMix = bt;
            ol = ol * (1 - bypassMix) + dl * bypassMix;
            orr = orr * (1 - bypassMix) + dr * bypassMix;

            L[i] = (float) ol; R[i] = (float) orr;
            ++inTime; ++outTime;
        }

        gateMeter.store ((float) (p.gate ? floorLin + (1 - floorLin) * gateVal : 1.0));

        // never let a bad block through
        bool ok = true;
        for (int i = 0; i < n && ok; ++i) ok = std::isfinite (L[i]) && std::isfinite (R[i]);
        if (! ok)
        {
            const auto keepIn = inTime, keepOut = outTime;
            reset();
            inTime = keepIn; outTime = keepOut;
            for (int i = 0; i < n; ++i) L[i] = R[i] = 0.0f;
        }
    }

    std::atomic<float> gateMeter { 1.0f }; // for the UI

    // wet level trim so the default preset lands near the input level
    static constexpr double kWetTrim = 1.288;
    static constexpr double kGrainCal = 1.51;

private:
    struct Voice
    {
        bool active = false, reverse = false;
        int len = 0, t = 0, wait = 0;
        double ratio = 1, srcStart = 0, srcEnd = 0, gl = 0, gr = 0;
    };
    static constexpr int kMaxVoices = 128;

    struct Targets { double grainMix, strength, verb, echo, mix, out, punchDb, width; };
    struct Smooth
    {
        double grainMix = 0, strength = 0, verb = 0, echo = 0, mix = 0, out = 0, punchDb = 0, width = 1;
        void step (const Targets& t, bool init)
        {
            const double c = init ? 0.0015 : 1.0;
            grainMix += c * (t.grainMix - grainMix); strength += c * (t.strength - strength);
            verb += c * (t.verb - verb); echo += c * (t.echo - echo); mix += c * (t.mix - mix);
            out += c * (t.out - out); punchDb += c * (t.punchDb - punchDb); width += c * (t.width - width);
        }
    };

    void setParams (const Params& p)
    {
        cur = p;
        target.grainMix = std::clamp ((double) p.grainMix, 0.0, 1.0);
        target.strength = std::clamp ((double) p.strength, 0.0, 1.0);
        target.verb = std::clamp ((double) p.verb, 0.0, 1.0);
        target.echo = std::clamp ((double) p.echo, 0.0, 1.0);
        target.mix = std::clamp ((double) p.mix, 0.0, 1.0);
        target.out = std::pow (10.0, std::clamp ((double) p.outDb, -60.0, 24.0) / 20.0);
        target.punchDb = std::clamp ((double) p.punchDb, 0.0, 24.0);
        target.width = std::clamp ((double) p.width, 0.0, 2.0);
        // snap strength fully off so "off" is an exact pass-through
        if (target.strength <= 0.0 && sm.strength < 1e-3) sm.strength = 0.0;
        verb.setDecay (std::clamp ((double) p.verbTime, 0.2, 20.0),
                       std::clamp ((double) p.verbTime, 0.2, 20.0) * (1.0 - 0.95 * std::clamp ((double) p.dark, 0.0, 1.0)));
        const double lc = std::clamp ((double) p.lowCut, 10.0, 1000.0), td = std::clamp ((double) p.toneDb, -24.0, 12.0);
        if (std::abs (lc - curLowCut) > 1e-9 || std::abs (td - curTone) > 1e-9)
        {
            curLowCut = lc; curTone = td;
            for (int c = 0; c < 2; ++c)
            {
                hpA[c].setHighPass (sr, lc, 0.5412); hpB[c].setHighPass (sr, lc, 1.3066);
                shelf[c].setHighShelf (sr, 2500.0, td);
            }
        }
        bypassCoef = 1.0 - std::exp (-1.0 / (0.004 * sr)); // ~20 ms to settle
    }

    void buildTargets (int root, const ScaleDef& sc)
    {
        if (root == builtRoot && &sc == builtScale) return;
        builtRoot = root; builtScale = &sc;
        targetCount = 0;
        for (int midi = 0; midi < 136 && targetCount < 128; ++midi)
        {
            const int pc = ((midi - root) % 12 + 12) % 12;
            bool in = false;
            for (int j = 0; j < sc.count; ++j) in = in || sc.pcs[j] == pc;
            if (! in) continue;
            const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            if (f < 15.0 || f > 20000.0) continue;
            targets[targetCount++] = std::log2 (f);
        }
    }

    void spawn (const Params& p, double sizeS, double pUp, double pDn, double pFi)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr) return;
        const double dur = std::exp (std::log (sizeS * 0.5) + rng.uni() * std::log (4.0));
        const double u = rng.uni();
        double semi = 0;
        if (u < pUp) semi = 12; else if (u < pUp + pDn) semi = -12; else if (u < pUp + pDn + pFi) semi = 7;
        semi += rng.gauss() * std::max (0.0f, p.detune) / 100.0;
        const double ratio = std::pow (2.0, semi / 12.0);
        const int len = std::max (16, (int) (dur * sr));
        const double srcLen = len * ratio + 2;
        const double now = (double) (grainRing.w - 1);
        const double back = rng.uni() * std::clamp ((double) p.memory, 0.0, 2.0) * sr;
        const double end = now - back;
        const double start = end - srcLen;
        if (start < 0 || now - start > (double) grainRing.mask - 4) return;
        v->active = true; v->len = len; v->t = 0; v->ratio = ratio;
        v->srcStart = start; v->srcEnd = end;
        v->reverse = rng.uni() < p.reverse;
        v->wait = (int) (rng.uni() * 0.02 * sr);
        const double pan = (rng.uni() * 2 - 1) * std::clamp ((double) p.spread, 0.0, 1.0);
        v->gl = std::sqrt ((1 - pan) / 2) * std::sqrt (2.0);
        v->gr = std::sqrt ((1 + pan) / 2) * std::sqrt (2.0);
    }

    void pushEvent (int64_t t)
    {
        if (evHead - evTail >= 63) ++evTail;
        events[evHead & 63] = t;
        ++evHead;
    }

    double sr = 44100;
    int latencySamples = 0;
    KeyLock lock[2];
    Ring dryL, dryR, grainRing, echoL, echoR;
    std::vector<Voice> voices;
    DarkVerb verb;
    Biquad hpA[2], hpB[2], shelf[2];
    double curLowCut = -1, curTone = -100;
    double targets[128] {};
    int targetCount = 0, builtRoot = -1;
    const ScaleDef* builtScale = nullptr;
    Rng rng;
    Params cur;
    Targets target {};
    Smooth sm;
    bool smInit = false;

    // onset / gate state
    static constexpr int kHist = 6;
    int riseBlocks = 1, beatSamples = 22050;
    double hist[kHist] {}; int64_t histT[kHist] {};
    double env = 0, blkMax = 0, prevBlkDb = -200, peakHold = -200;
    int blk = 220, blkPos = 0, sinceOnset = 0;
    int64_t inTime = 0, outTime = 0;
    std::vector<int64_t> events;
    uint64_t evHead = 0, evTail = 0;
    double gateT = 0, gateOld = 0, gateVal = 0, punchT = 0, punchOld = 0, punchVal = 0;

    double echoSmooth = -1, echoLp[2] {}, echoInLp = 0;
    double bypassMix = 0, bypassCoef = 0.001;
};

} // namespace smvr
