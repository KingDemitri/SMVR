#pragma once
#include "ParamTable.h"
#include "Presets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

// Settings shared by every SMVR instance: Documents/SMVR/settings.xml
struct SmvrSettings
{
    SmvrSettings();
    juce::PropertiesFile& file() { return *props; }
    float defaultScale();
    void setDefaultScale (float s);
    bool helpOn();
    void setHelpOn (bool b);
    static juce::File folder();
private:
    std::unique_ptr<juce::PropertiesFile> props;
};

class SmvrProcessor : public juce::AudioProcessor
{
public:
    SmvrProcessor();
    ~SmvrProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SMVR"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    // presets (message thread)
    void loadFactoryPreset (int index);
    bool loadUserPreset (const juce::File& f);
    bool saveUserPreset (const juce::File& f, const juce::String& style);
    static juce::File userPresetFolder();
    juce::String getPresetName() const;
    void setPresetName (const juce::String& s);
    int getFactoryIndex() const { return factoryIndex.load(); }

    smvr::Params snapshot() const;
    float getGateMeter() const { return engine.gateMeter.load(); }
    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float> uiScale { 0.0f }; // 0 = not saved yet, use the default size
    juce::SharedResourcePointer<SmvrSettings> settings;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void setParam (const char* id, float realValue);

    smvr::Engine engine;
    std::vector<std::atomic<float>*> raw;
    juce::AudioParameterChoice* bypassParam = nullptr;
    juce::AudioBuffer<float> scratch;
    mutable juce::CriticalSection stateLock;
    juce::String presetName { "Note Gate / Gate" };
    std::atomic<int> factoryIndex { 0 };
    double currentSampleRate = 44100;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SmvrProcessor)
};
