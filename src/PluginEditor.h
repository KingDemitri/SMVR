#pragma once
#include "PluginProcessor.h"

namespace ui {
constexpr int kW = 1120, kH = 670;
const juce::Colour bg (0xff111116), panel (0xff1b1b23), edge (0xff2c2c3a), text (0xffe8e6f0), dim (0xff8d8a9e);
const juce::Colour grains (0xffa48bff), key (0xff5fd3c6), space (0xff6aa5ff), rhythm (0xffff8a5c), output (0xffd9d9e6);
}

class SmvrLook : public juce::LookAndFeel_V4
{
public:
    SmvrLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (17.0f); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (17.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::FontOptions (16.0f, juce::Font::bold); }
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d, juce::Colour c);
    void resized() override;
    juce::Slider slider;
    juce::Label label;
    const smvr::ParamDef& def;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class ChoiceBox : public juce::Component
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d);
    void resized() override;
    juce::ComboBox box;
    juce::Label label;
    const smvr::ParamDef& def;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class Toggle : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d, juce::Colour c, const juce::String& text);
    void resized() override;
    juce::TextButton button;
    const smvr::ParamDef& def;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

class GateMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void paint (juce::Graphics&) override;
    void setValue (float v) { if (std::abs (v - value) > 0.002f) { value = v; repaint(); } }
private:
    float value = 1.0f;
};

// Fixed design-size content; the editor scales it with a transform.
class Body : public juce::Component
{
public:
    explicit Body (SmvrProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void setHelp (bool on);

    juce::TextButton logo { "SMVR" }, presetButton, prevButton { "<" }, nextButton { ">" }, saveButton { "SAVE" }, helpButton { "?" };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<ChoiceBox>> choices;
    std::vector<std::unique_ptr<Toggle>> toggles;
    GateMeter meter;

    Knob* knob (const char* id);
    ChoiceBox* choice (const char* id);
    Toggle* toggle (const char* id);
    struct Panel { juce::String title; juce::Rectangle<int> r; juce::Colour c; };
    std::vector<Panel> panels;
private:
    SmvrProcessor& proc;
};

class SmvrEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SmvrEditor (SmvrProcessor&);
    ~SmvrEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    Body& getBody() { return body; }
    void showPresetMenu();
    void showLogoMenu();
    void stepPreset (int dir);
    void savePresetAs();
    void setHelp (bool on);

private:
    void timerCallback() override;
    void presetChosen (int result);
    void logoChosen (int result);
    void refreshPresetText();

    SmvrProcessor& proc;
    SmvrLook look;
    Body body;
    std::unique_ptr<juce::TooltipWindow> tips;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Array<juce::File> userFiles;
    bool constructing = true;
    int slowTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SmvrEditor)
};
