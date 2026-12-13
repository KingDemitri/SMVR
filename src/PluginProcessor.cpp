#include "PluginProcessor.h"
#include "PluginEditor.h"

// ------------------------------------------------------------------ settings
juce::File SmvrSettings::folder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SMVR");
}

SmvrSettings::SmvrSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "SMVR";
    o.filenameSuffix = "xml";
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    o.millisecondsBeforeSaving = 500;
    props = std::make_unique<juce::PropertiesFile> (folder().getChildFile ("settings.xml"), o);
}

float SmvrSettings::defaultScale() { return (float) juce::jlimit (0.5, 2.0, props->getDoubleValue ("defaultScale", 1.0)); }
void SmvrSettings::setDefaultScale (float s) { props->setValue ("defaultScale", (double) s); props->saveIfNeeded(); }
bool SmvrSettings::helpOn() { return props->getBoolValue ("help", true); }
void SmvrSettings::setHelpOn (bool b) { props->setValue ("help", b); props->saveIfNeeded(); }

// ------------------------------------------------------------------ processor
juce::AudioProcessorValueTreeState::ParameterLayout SmvrProcessor::makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& d : smvr::paramTable())
    {
        const juce::ParameterID pid { d.id, 1 };
        if (d.kind == smvr::Kind::Choice)
        {
            juce::StringArray items;
            for (auto* c : d.choices) items.add (c);
            layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, items, (int) d.defV));
        }
        else
        {
            juce::NormalisableRange<float> r (d.minV, d.maxV, d.step);
            if (d.skewCentre > 0) r.setSkewForCentre (d.skewCentre);
            const juce::String unit (d.unit);
            auto attrs = juce::AudioParameterFloatAttributes()
                             .withLabel (unit)
                             .withStringFromValueFunction ([unit] (float v, int) {
                                 const int dec = std::abs (v) < 10 ? (unit == "s" || unit == "/16" ? 2 : 1) : 0;
                                 return juce::String (v, dec) + (unit.isEmpty() ? "" : " " + unit);
                             });
            layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, r, d.defV, attrs));
        }
    }
    return layout;
}

SmvrProcessor::SmvrProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SMVR", makeLayout())
{
    for (auto& d : smvr::paramTable())
        raw.push_back (apvts.getRawParameterValue (d.id));
    bypassParam = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter ("bypass"));
    engine.prepare (44100.0, 512);
    setLatencySamples (engine.getLatencySamples());
}

SmvrProcessor::~SmvrProcessor() = default;

bool SmvrProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == out;
}

void SmvrProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock);
    scratch.setSize (2, juce::jmax (1, samplesPerBlock), false, true, false);
    setLatencySamples (engine.getLatencySamples());
}

smvr::Params SmvrProcessor::snapshot() const
{
    smvr::Params p;
    const auto& t = smvr::paramTable();
    for (size_t i = 0; i < t.size(); ++i)
        t[i].apply (p, raw[i]->load());
    return p;
}

void SmvrProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chans = buffer.getNumChannels();
    if (n <= 0 || chans <= 0) return;

    auto p = snapshot();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                if (*bpm > 1.0) p.bpm = *bpm;

    if (chans >= 2)
    {
        engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n, p);
        for (int c = 2; c < chans; ++c) buffer.clear (c, 0, n);
        return;
    }

    // mono: run the engine on a copied pair in chunks the scratch buffer can hold
    const int cap = scratch.getNumSamples();
    for (int pos = 0; pos < n; pos += cap)
    {
        const int m = juce::jmin (cap, n - pos);
        scratch.copyFrom (0, 0, buffer, 0, pos, m);
        scratch.copyFrom (1, 0, buffer, 0, pos, m);
        engine.process (scratch.getWritePointer (0), scratch.getWritePointer (1), m, p);
        auto* o = buffer.getWritePointer (0, pos);
        const auto* a = scratch.getReadPointer (0);
        const auto* b = scratch.getReadPointer (1);
        for (int i = 0; i < m; ++i) o[i] = 0.5f * (a[i] + b[i]);
    }
}

double SmvrProcessor::getTailLengthSeconds() const
{
    return engine.tailSeconds (snapshot());
}

juce::AudioProcessorEditor* SmvrProcessor::createEditor() { return new SmvrEditor (*this); }

// ------------------------------------------------------------------ state
void SmvrProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock sl (stateLock);
    auto state = apvts.copyState();
    state.setProperty ("preset", getPresetName(), nullptr);
    state.setProperty ("uiScale", (double) uiScale.load(), nullptr);
    state.setProperty ("version", 1, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SmvrProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const juce::ScopedLock sl (stateLock);
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    setPresetName (tree.getProperty ("preset", "Note Gate / Gate").toString());
    const float s = (float) (double) tree.getProperty ("uiScale", 0.0);
    uiScale.store (s > 0.2f && s < 4.0f ? s : 0.0f);
    apvts.replaceState (tree);
}

// ------------------------------------------------------------------ presets
juce::String SmvrProcessor::getPresetName() const
{
    const juce::ScopedLock sl (stateLock);
    return presetName;
}

void SmvrProcessor::setPresetName (const juce::String& s)
{
    const juce::ScopedLock sl (stateLock);
    presetName = s;
}

void SmvrProcessor::setParam (const char* id, float realValue)
{
    if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
        prm->setValueNotifyingHost (prm->convertTo0to1 (realValue));
}

void SmvrProcessor::loadFactoryPreset (int index)
{
    const auto& all = smvr::factoryPresets();
    if (index < 0 || index >= (int) all.size()) return;
    const auto& pr = all[(size_t) index];
    for (auto& d : smvr::paramTable())
    {
        if (std::string (d.id) == "bypass") continue;
        auto it = pr.values.find (d.id);
        setParam (d.id, it != pr.values.end() ? it->second : d.defV);
    }
    factoryIndex = index;
    setPresetName (juce::String (pr.style) + " / " + juce::String (pr.name));
}

juce::File SmvrProcessor::userPresetFolder()
{
    return SmvrSettings::folder().getChildFile ("Presets");
}

bool SmvrProcessor::loadUserPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName ("SMVRPreset")) return false;
    for (auto& d : smvr::paramTable())
    {
        if (std::string (d.id) == "bypass") continue;
        setParam (d.id, (float) xml->getDoubleAttribute (d.id, d.defV));
    }
    factoryIndex = -1;
    setPresetName (xml->getStringAttribute ("style", "User") + " / " + f.getFileNameWithoutExtension());
    return true;
}

bool SmvrProcessor::saveUserPreset (const juce::File& f, const juce::String& style)
{
    juce::XmlElement xml ("SMVRPreset");
    xml.setAttribute ("style", style);
    const auto& t = smvr::paramTable();
    for (size_t i = 0; i < t.size(); ++i)
        if (std::string (t[i].id) != "bypass")
            xml.setAttribute (t[i].id, (double) raw[i]->load());
    f.getParentDirectory().createDirectory();
    if (! xml.writeTo (f)) return false;
    factoryIndex = -1;
    setPresetName (style + " / " + f.getFileNameWithoutExtension());
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SmvrProcessor(); }
