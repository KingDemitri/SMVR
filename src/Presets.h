// Factory presets: values not listed use the parameter defaults.
// Names: no '/' or '&' (they break the "Style / Name" display and file names).
#pragma once
#include "ParamTable.h"
#include <map>
#include <string>
#include <vector>

namespace smvr {

struct Preset
{
    std::string style, name;
    std::map<std::string, float> values; // overrides of the defaults
};

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p {
        { "Note Gate", "Gate", {} },
        { "Note Gate", "Tight Gate", { { "hold", 0.25f }, { "release", 0.4f }, { "floor", -42.0f }, { "verb", 30.0f } } },
        { "Note Gate", "Loose Gate", { { "hold", 1.0f }, { "release", 1.6f }, { "floor", -20.0f }, { "verbTime", 4.5f } } },
        { "Note Gate", "Octave Sparkle", { { "octUp", 45.0f }, { "octDown", 0.0f }, { "size", 70.0f }, { "density", 110.0f },
                                           { "tone", -4.0f }, { "release", 0.8f } } },
        { "Note Gate", "Low Swarm", { { "octUp", 5.0f }, { "octDown", 35.0f }, { "size", 180.0f }, { "lowCut", 60.0f },
                                      { "tone", -10.0f }, { "release", 0.9f } } },

        { "Punch", "Punch Gate", { { "hold", 0.3f }, { "release", 1.0f }, { "floor", -16.0f }, { "punch", 9.0f }, { "punchTime", 50.0f }, { "output", -4.0f } } },
        { "Punch", "Hard Hits", { { "hold", 0.15f }, { "release", 0.5f }, { "floor", -24.0f }, { "punch", 12.0f }, { "punchTime", 30.0f },
                                  { "verb", 25.0f }, { "output", -6.5f } } },

        { "Wash", "Keylock Swarm", { { "gate", 0.0f }, { "output", -2.5f } } },
        { "Wash", "Shimmer", { { "gate", 0.0f }, { "density", 130.0f }, { "size", 60.0f }, { "memory", 0.35f }, { "octUp", 35.0f },
                               { "octDown", 0.0f }, { "fifth", 10.0f }, { "reverse", 30.0f }, { "detune", 12.0f },
                               { "verb", 45.0f }, { "verbTime", 4.0f }, { "dark", 85.0f }, { "feedback", 40.0f }, { "tone", -6.0f }, { "output", -3.0f } } },
        { "Wash", "Frozen", { { "gate", 0.0f }, { "memory", 1.5f }, { "size", 300.0f }, { "density", 40.0f }, { "verb", 60.0f },
                              { "verbTime", 9.0f }, { "echo", 10.0f }, { "output", -2.0f } } },

        { "FROM YOUR TRACKS", "Will Of The City", { { "root", 3.0f }, { "scale", 2.0f } } },
    };
    return p;
}

} // namespace smvr
