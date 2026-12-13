// Every parameter is declared once here: id, name, range, default, help text and how it
// reaches the engine. IDs are saved in projects and presets: never rename or reuse them.
#pragma once
#include "engine/smvr_engine.h"
#include <functional>
#include <vector>

namespace smvr {

enum class Kind { Float, Choice };
enum class Section { Grains, Key, Space, Rhythm, Output, Hidden };

struct ParamDef
{
    const char* id;
    const char* name;
    Kind kind;
    Section section;
    float minV, maxV, defV, skewCentre; // skewCentre <= 0: linear
    float step;
    const char* unit;                   // shown after the value
    std::vector<const char*> choices;   // Kind::Choice only
    const char* help;
    std::function<void (Params&, float)> apply;
};

inline const std::vector<const char*>& noteNames()
{
    static const std::vector<const char*> n { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return n;
}

inline std::vector<const char*> scaleNames()
{
    std::vector<const char*> s;
    for (auto& d : scales()) s.push_back (d.name);
    return s;
}

inline const std::vector<ParamDef>& paramTable()
{
    using K = Kind; using S = Section;
    static const std::vector<ParamDef> t {
        // ---------------- grains
        { "grainMix", "Grains", K::Float, S::Grains, 0, 100, 70, 0, 0.1f, "%", {},
          "How much of the sound going into the key lock is grains. 0% locks your sound as it is, 100% is grains only.",
          [] (Params& p, float v) { p.grainMix = v / 100.0f; } },
        { "density", "Density", K::Float, S::Grains, 5, 300, 60, 60, 0.1f, "/s", {},
          "Grains started per second while you play. Higher is a thicker swarm.",
          [] (Params& p, float v) { p.density = v; } },
        { "size", "Size", K::Float, S::Grains, 20, 600, 120, 120, 1, "ms", {},
          "Average grain length. Each grain is between half and double this. Short is buzzy and glittery, long is smooth.",
          [] (Params& p, float v) { p.sizeMs = v; } },
        { "memory", "Memory", K::Float, S::Grains, 0.05f, 2.0f, 0.5f, 0.5f, 0.01f, "s", {},
          "How far back grains are taken from. Longer lets older notes keep coming back under new ones.",
          [] (Params& p, float v) { p.memory = v; } },
        { "octUp", "Oct Up", K::Float, S::Grains, 0, 100, 20, 0, 0.1f, "%", {},
          "Chance that a grain plays an octave higher.",
          [] (Params& p, float v) { p.octUp = v / 100.0f; } },
        { "octDown", "Oct Down", K::Float, S::Grains, 0, 100, 10, 0, 0.1f, "%", {},
          "Chance that a grain plays an octave lower.",
          [] (Params& p, float v) { p.octDown = v / 100.0f; } },
        { "fifth", "Fifth", K::Float, S::Grains, 0, 100, 10, 0, 0.1f, "%", {},
          "Chance that a grain plays a fifth higher. The key lock then pulls it onto the nearest note in your scale.",
          [] (Params& p, float v) { p.fifth = v / 100.0f; } },
        { "detune", "Detune", K::Float, S::Grains, 0, 50, 8, 0, 0.1f, "ct", {},
          "Random tuning per grain before the key lock. Adds shimmer; the lock keeps it in key.",
          [] (Params& p, float v) { p.detune = v; } },
        { "spread", "Spread", K::Float, S::Grains, 0, 100, 100, 0, 0.1f, "%", {},
          "How far grains are scattered left and right.",
          [] (Params& p, float v) { p.spread = v / 100.0f; } },
        { "reverse", "Reverse", K::Float, S::Grains, 0, 100, 0, 0, 0.1f, "%", {},
          "Chance that a grain plays backwards.",
          [] (Params& p, float v) { p.reverse = v / 100.0f; } },

        // ---------------- key
        { "root", "Root", K::Choice, S::Key, 0, 11, 3, 0, 1, "", noteNames(),
          "The key's root note. Everything is pulled onto notes of this key.",
          [] (Params& p, float v) { p.root = (int) v; } },
        { "scale", "Scale", K::Choice, S::Key, 0, (float) scales().size() - 1, 2, 0, 1, "", scaleNames(),
          "Which notes are allowed. Major (no 4th) fits both the major key and the major key a fifth up.",
          [] (Params& p, float v) { p.scale = (int) v; } },
        { "strength", "Key Lock", K::Float, S::Key, 0, 100, 100, 0, 0.1f, "%", {},
          "How hard pitches are pulled onto the scale. 100% snaps fully, lower leaves some drift, 0% is off.",
          [] (Params& p, float v) { p.strength = v / 100.0f; } },

        // ---------------- space
        { "verb", "Reverb", K::Float, S::Space, 0, 100, 35, 0, 0.1f, "%", {},
          "Amount of dark reverb behind the locked sound.",
          [] (Params& p, float v) { p.verb = v / 100.0f; } },
        { "verbTime", "Decay", K::Float, S::Space, 0.3f, 15.0f, 3.0f, 3.0f, 0.01f, "s", {},
          "How long the reverb rings (low end).",
          [] (Params& p, float v) { p.verbTime = v; } },
        { "dark", "Dark", K::Float, S::Space, 0, 100, 88, 0, 0.1f, "%", {},
          "How much faster the highs die in the reverb. Higher is darker.",
          [] (Params& p, float v) { p.dark = v / 100.0f; } },
        { "echo", "Echo", K::Float, S::Space, 0, 100, 25, 0, 0.1f, "%", {},
          "Level of the tempo-synced ping-pong echo.",
          [] (Params& p, float v) { p.echo = v / 100.0f; } },
        { "echoDiv", "Echo Note", K::Choice, S::Space, 0, 6, 2, 0, 1, "",
          { "1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "1/8T" },
          "Echo time as a note value at the project tempo.",
          [] (Params& p, float v) { p.echoDiv = (int) v; } },
        { "feedback", "Feedback", K::Float, S::Space, 0, 90, 45, 0, 0.1f, "%", {},
          "How many times the echo repeats. Each repeat gets a little darker.",
          [] (Params& p, float v) { p.feedback = v / 100.0f; } },

        // ---------------- rhythm
        { "gate", "Note Gate", K::Choice, S::Rhythm, 0, 1, 1, 0, 1, "", { "Off", "On" },
          "When on, the effect opens on every note you play and fades out between notes, so the smear follows your rhythm.",
          [] (Params& p, float v) { p.gate = v > 0.5f; } },
        { "sens", "Sensitivity", K::Float, S::Rhythm, 0, 100, 67, 0, 0.1f, "%", {},
          "How easily a new note opens the gate. Around 67% only sharp attacks count, so fast runs get an uneven, syncopated chop. Turn it up to catch every note, including soft or slow attacks.",
          [] (Params& p, float v) { p.sens = v / 100.0f; } },
        { "hold", "Hold", K::Float, S::Rhythm, 0, 4, 0.5f, 0, 0.01f, "/16", {},
          "How long the gate stays fully open after each note, in 16th notes.",
          [] (Params& p, float v) { p.hold16 = v; } },
        { "release", "Release", K::Float, S::Rhythm, 0.05f, 8.0f, 0.6f, 0.8f, 0.01f, "/16", {},
          "How quickly the gate fades after the hold, in 16th notes. Longer lets more smear ring between notes.",
          [] (Params& p, float v) { p.release16 = v; } },
        { "floor", "Floor", K::Float, S::Rhythm, -60, 0, -30, 0, 0.1f, "dB", {},
          "How quiet the effect gets between notes. 0 dB means no gating.",
          [] (Params& p, float v) { p.floorDb = v; } },
        { "punch", "Punch", K::Float, S::Rhythm, 0, 18, 0, 0, 0.1f, "dB", {},
          "Extra lift on each note's attack, so every hit cuts through.",
          [] (Params& p, float v) { p.punchDb = v; } },
        { "punchTime", "Punch Time", K::Float, S::Rhythm, 5, 300, 50, 50, 0.1f, "ms", {},
          "How long the punch lasts before it settles.",
          [] (Params& p, float v) { p.punchMs = v; } },

        // ---------------- output
        { "tone", "Tone", K::Float, S::Output, -18, 6, -8, 0, 0.1f, "dB", {},
          "Turns the highs (above about 2.5 kHz) of the effect down or up.",
          [] (Params& p, float v) { p.toneDb = v; } },
        { "lowCut", "Low Cut", K::Float, S::Output, 20, 500, 90, 90, 1, "Hz", {},
          "Removes lows from the effect below this frequency, to keep it clear of your bass.",
          [] (Params& p, float v) { p.lowCut = v; } },
        { "width", "Width", K::Float, S::Output, 0, 200, 145, 0, 0.1f, "%", {},
          "Stereo width of the effect. 100% leaves it as it is, 0% is mono.",
          [] (Params& p, float v) { p.width = v / 100.0f; } },
        { "mix", "Mix", K::Float, S::Output, 0, 100, 100, 0, 0.1f, "%", {},
          "Balance between your dry sound (0%) and the effect (100%). The dry sound is delayed to line up with the effect.",
          [] (Params& p, float v) { p.mix = v / 100.0f; } },
        { "output", "Output", K::Float, S::Output, -24, 12, 0, 0, 0.1f, "dB", {},
          "Overall output level.",
          [] (Params& p, float v) { p.outDb = v; } },
        { "bypass", "Bypass", K::Choice, S::Hidden, 0, 1, 0, 0, 1, "", { "Off", "On" },
          "Bypasses the effect. Your sound passes through delayed by the same amount, so nothing jumps in time.",
          [] (Params& p, float v) { p.bypass = v > 0.5f; } },
    };
    return t;
}

inline const ParamDef* findParam (const char* id)
{
    for (auto& d : paramTable())
        if (std::string (d.id) == id) return &d;
    return nullptr;
}

// help text for non-parameter controls (preset menu, logo, ? button)
inline const char* helpFor (const char* id)
{
    if (auto* d = findParam (id)) return d->help;
    const std::string s (id);
    if (s == "preset") return "Pick a preset. Click to browse by style, or use the arrows to step through.";
    if (s == "save") return "Save the current settings as your own preset.";
    if (s == "help") return "Turns these explanations on and off.";
    if (s == "logo") return "Settings: default window size and help.";
    if (s == "meter") return "Shows the note gate opening on each note and fading between notes.";
    return "";
}

} // namespace smvr
