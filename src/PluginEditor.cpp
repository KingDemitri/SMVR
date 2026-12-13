#include "PluginEditor.h"

using namespace ui;

// ------------------------------------------------------------------ look
SmvrLook::SmvrLook()
{
    setColour (juce::ComboBox::backgroundColourId, panel.brighter (0.08f));
    setColour (juce::ComboBox::outlineColourId, edge);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, dim);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, edge.brighter (0.3f));
    setColour (juce::TextButton::buttonColourId, panel.brighter (0.08f));
    setColour (juce::TextButton::buttonOnColourId, rhythm.withAlpha (0.85f));
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, bg);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xfff4f2fa));
    setColour (juce::TooltipWindow::textColourId, juce::Colour (0xff15151c));
    setColour (juce::TooltipWindow::outlineColourId, edge);
}

juce::Label* SmvrLook::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (juce::FontOptions (15.0f));
    l->setJustificationType (juce::Justification::centred);
    return l;
}

void SmvrLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto c = s.findColour (juce::Slider::rotarySliderFillColourId);
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float rad = juce::jmin (r.getWidth(), r.getHeight()) / 2.0f;
    const auto ctr = r.getCentre();
    const float ang = a0 + pos * (a1 - a0);
    juce::Path track, val;
    track.addCentredArc (ctr.x, ctr.y, rad - 4, rad - 4, 0, a0, a1, true);
    val.addCentredArc (ctr.x, ctr.y, rad - 4, rad - 4, 0, a0, ang, true);
    g.setColour (edge.brighter (0.15f));
    g.strokePath (track, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (val, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (panel.brighter (0.18f));
    g.fillEllipse (juce::Rectangle<float> (rad * 1.3f, rad * 1.3f).withCentre (ctr));
    g.setColour (text);
    const juce::Point<float> tip (ctr.x + std::sin (ang) * rad * 0.55f, ctr.y - std::cos (ang) * rad * 0.55f);
    g.drawLine (juce::Line<float> (ctr.getPointOnCircumference (rad * 0.15f, ang), tip), 3.0f);
}

// ------------------------------------------------------------------ controls
Knob::Knob (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d, juce::Colour c) : def (d)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 22);
    slider.setColour (juce::Slider::rotarySliderFillColourId, c);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    label.setText (d.name, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    label.setColour (juce::Label::textColourId, text);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    addAndMakeVisible (slider);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, d.id, slider);
    slider.setTooltip (smvr::helpFor (d.id));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (22));
    slider.setBounds (r);
}

ChoiceBox::ChoiceBox (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d) : def (d)
{
    for (int i = 0; i < (int) d.choices.size(); ++i)
        box.addItem (d.choices[(size_t) i], i + 1);
    label.setText (d.name, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    addAndMakeVisible (box);
    att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, d.id, box);
    box.setTooltip (smvr::helpFor (d.id));
}

void ChoiceBox::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (22));
    box.setBounds (r.removeFromTop (34).reduced (2, 0));
}

Toggle::Toggle (juce::AudioProcessorValueTreeState& s, const smvr::ParamDef& d, juce::Colour c, const juce::String& t) : def (d)
{
    button.setButtonText (t);
    button.setClickingTogglesState (true);
    button.setColour (juce::TextButton::buttonOnColourId, c);
    addAndMakeVisible (button);
    att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (s, d.id, button);
    button.setTooltip (smvr::helpFor (d.id));
}

void Toggle::resized() { button.setBounds (getLocalBounds()); }

void GateMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (edge);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (rhythm);
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * juce::jlimit (0.0f, 1.0f, value)).reduced (2.0f), 5.0f);
}

// ------------------------------------------------------------------ body
Body::Body (SmvrProcessor& p) : proc (p)
{
    auto colourFor = [] (smvr::Section s) {
        switch (s)
        {
            case smvr::Section::Grains: return grains;
            case smvr::Section::Key: return key;
            case smvr::Section::Space: return space;
            case smvr::Section::Rhythm: return rhythm;
            case smvr::Section::Output: return output;
            case smvr::Section::Hidden: return output;
        }
        return output;
    };
    for (auto& d : smvr::paramTable())
    {
        const std::string id (d.id);
        if (id == "gate")
        {
            toggles.push_back (std::make_unique<Toggle> (p.apvts, d, rhythm, "NOTE GATE"));
            addAndMakeVisible (*toggles.back());
        }
        else if (id == "bypass")
        {
            toggles.push_back (std::make_unique<Toggle> (p.apvts, d, juce::Colour (0xffe05a5a), "BYPASS"));
            addAndMakeVisible (*toggles.back());
        }
        else if (d.kind == smvr::Kind::Choice)
        {
            choices.push_back (std::make_unique<ChoiceBox> (p.apvts, d));
            addAndMakeVisible (*choices.back());
        }
        else
        {
            knobs.push_back (std::make_unique<Knob> (p.apvts, d, colourFor (d.section)));
            addAndMakeVisible (*knobs.back());
        }
    }
    for (auto* b : { &logo, &presetButton, &prevButton, &nextButton, &saveButton, &helpButton })
        addAndMakeVisible (*b);
    logo.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    logo.setTooltip (smvr::helpFor ("logo"));
    presetButton.setTooltip (smvr::helpFor ("preset"));
    prevButton.setTooltip (smvr::helpFor ("preset"));
    nextButton.setTooltip (smvr::helpFor ("preset"));
    saveButton.setTooltip (smvr::helpFor ("save"));
    helpButton.setTooltip (smvr::helpFor ("help"));
    addAndMakeVisible (meter);
    meter.setTooltip (smvr::helpFor ("meter"));
    helpButton.setClickingTogglesState (true);
    helpButton.setColour (juce::TextButton::buttonOnColourId, key);

    // children exist: size last so resized() lays them out
    setSize (kW, kH);
}

Knob* Body::knob (const char* id)
{
    for (auto& k : knobs) if (std::string (k->def.id) == id) return k.get();
    return nullptr;
}
ChoiceBox* Body::choice (const char* id)
{
    for (auto& c : choices) if (std::string (c->def.id) == id) return c.get();
    return nullptr;
}
Toggle* Body::toggle (const char* id)
{
    for (auto& t : toggles) if (std::string (t->def.id) == id) return t.get();
    return nullptr;
}

void Body::resized()
{
    panels.clear();
    const int top = 74, gap = 12;
    // header
    logo.setBounds (16, 12, 120, 50);
    prevButton.setBounds (300, 18, 40, 38);
    presetButton.setBounds (344, 18, 380, 38);
    nextButton.setBounds (728, 18, 40, 38);
    saveButton.setBounds (776, 18, 80, 38);
    if (auto* b = toggle ("bypass")) b->setBounds (kW - 200, 18, 110, 38);
    helpButton.setBounds (kW - 76, 18, 52, 38);

    const int kw = 100, kh = 118;
    auto place = [&] (const char* id, int x, int y) {
        if (auto* k = knob (id)) k->setBounds (x, y, kw, kh);
    };
    // row 1
    const int y1 = top, h1 = 290;
    juce::Rectangle<int> rg (gap, y1, 540, h1), rk (rg.getRight() + gap, y1, 216, h1), rs (rk.getRight() + gap, y1, kW - rk.getRight() - 2 * gap, h1);
    panels.push_back ({ "GRAINS", rg, grains });
    panels.push_back ({ "KEY", rk, key });
    panels.push_back ({ "SPACE", rs, space });
    {
        const char* row1[] = { "grainMix", "density", "size", "memory", "spread" };
        const char* row2[] = { "octUp", "octDown", "fifth", "detune", "reverse" };
        for (int i = 0; i < 5; ++i) { place (row1[i], rg.getX() + 10 + i * 104, y1 + 34); place (row2[i], rg.getX() + 10 + i * 104, y1 + 34 + kh + 8); }
    }
    if (auto* c = choice ("scale")) c->setBounds (rk.getX() + 14, y1 + 104, rk.getWidth() - 28, 60);
    if (auto* c = choice ("root")) c->setBounds (rk.getX() + 14, y1 + 36, rk.getWidth() - 28, 60);
    place ("strength", rk.getCentreX() - kw / 2, y1 + 34 + kh + 8);
    {
        place ("verb", rs.getX() + 6, y1 + 34);
        place ("verbTime", rs.getX() + 6 + 104, y1 + 34);
        place ("dark", rs.getX() + 6 + 208, y1 + 34);
        place ("echo", rs.getX() + 6, y1 + 34 + kh + 8);
        if (auto* c = choice ("echoDiv")) c->setBounds (rs.getX() + 6 + 104, y1 + 34 + kh + 8 + 20, 100, 60);
        place ("feedback", rs.getX() + 6 + 208, y1 + 34 + kh + 8);
    }
    // row 2
    const int y2 = y1 + h1 + gap, h2 = kH - y2 - gap;
    juce::Rectangle<int> rr (gap, y2, 768, h2), ro (rr.getRight() + gap, y2, kW - rr.getRight() - 2 * gap, h2);
    panels.push_back ({ "RHYTHM", rr, rhythm });
    panels.push_back ({ "OUTPUT", ro, output });
    if (auto* t = toggle ("gate")) t->setBounds (rr.getX() + 16, y2 + 44, 140, 44);
    {
        const char* r1[] = { "sens", "hold", "release", "floor" };
        for (int i = 0; i < 4; ++i) place (r1[i], rr.getX() + 180 + i * 108, y2 + 34);
        place ("punch", rr.getX() + 180, y2 + 34 + kh + 4);
        place ("punchTime", rr.getX() + 180 + 108, y2 + 34 + kh + 4);
        meter.setBounds (rr.getX() + 180 + 2 * 108 + 20, y2 + 34 + kh + 4 + 40, rr.getRight() - (rr.getX() + 180 + 2 * 108 + 20) - 24, 30);
    }
    {
        place ("tone", ro.getX() + 8, y2 + 34);
        place ("lowCut", ro.getX() + 8 + 104, y2 + 34);
        place ("width", ro.getX() + 8 + 208, y2 + 34);
        place ("mix", ro.getX() + 8 + 52, y2 + 34 + kh + 4);
        place ("output", ro.getX() + 8 + 156, y2 + 34 + kh + 4);
    }
}

void Body::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (text);
    for (auto& p : panels)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (p.r.toFloat(), 10.0f);
        g.setColour (p.c.withAlpha (0.9f));
        g.fillRoundedRectangle (p.r.toFloat().removeFromTop (4.0f).reduced (10.0f, 0), 2.0f);
        g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText (p.title, p.r.getX() + 14, p.r.getY() + 8, 200, 22, juce::Justification::left);
    }
    // rhythm hint
    if (panels.size() > 3)
    {
        auto r = panels[3].r;
        g.setColour (dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText ("Opens on each note,\nfades between notes.", r.getX() + 16, r.getY() + 96, 150, 44, juce::Justification::topLeft, 2);
        g.setColour (text);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText ("GATE", meter.getX(), meter.getY() - 26, 200, 22, juce::Justification::left);

    }
    g.setColour (dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("key-locked grain smear", 140, 26, 150, 22, juce::Justification::left);
}

void Body::setHelp (bool on) { helpButton.setToggleState (on, juce::dontSendNotification); }

// ------------------------------------------------------------------ editor
SmvrEditor::SmvrEditor (SmvrProcessor& p) : AudioProcessorEditor (p), proc (p), body (p)
{
    setLookAndFeel (&look);
    body.setLookAndFeel (&look);
    addAndMakeVisible (body);

    body.logo.onClick = [this] { showLogoMenu(); };
    body.presetButton.onClick = [this] { showPresetMenu(); };
    body.prevButton.onClick = [this] { stepPreset (-1); };
    body.nextButton.onClick = [this] { stepPreset (1); };
    body.saveButton.onClick = [this] { savePresetAs(); };
    body.helpButton.onClick = [this] { setHelp (body.helpButton.getToggleState()); };

    // read the saved scale BEFORE setResizable/setResizeLimits (they resize the editor and would overwrite it)
    float s = proc.uiScale.load();
    if (s <= 0.0f) s = proc.settings->defaultScale();
    s = juce::jlimit (0.5f, 2.0f, s);

    setResizable (true, true);
    setResizeLimits (kW / 2, kH / 2, kW * 2, kH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / kH);
    setHelp (proc.settings->helpOn());
    constructing = false;
    setSize (juce::roundToInt (kW * s), juce::roundToInt (kH * s));
    refreshPresetText();
    startTimerHz (30);
}

SmvrEditor::~SmvrEditor()
{
    stopTimer();
    tips.reset();
    body.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void SmvrEditor::paint (juce::Graphics& g) { g.fillAll (bg); }

void SmvrEditor::resized()
{
    const float s = (float) getWidth() / (float) kW;
    body.setTransform (juce::AffineTransform::scale (s));
    body.setBounds (0, 0, kW, kH);
    if (! constructing) proc.uiScale.store (s);
}

void SmvrEditor::timerCallback()
{
    if (++slowTick >= 6) { slowTick = 0; refreshPresetText(); }
    body.meter.setValue (proc.getGateMeter());
}

void SmvrEditor::refreshPresetText()
{
    const auto n = proc.getPresetName();
    if (body.presetButton.getButtonText() != n) body.presetButton.setButtonText (n);
}

void SmvrEditor::setHelp (bool on)
{
    body.setHelp (on);
    proc.settings->setHelpOn (on);
    if (on && tips == nullptr) tips = std::make_unique<juce::TooltipWindow> (this, 450);
    if (! on) tips.reset();
}

void SmvrEditor::showPresetMenu()
{
    juce::PopupMenu menu;
    const auto& all = smvr::factoryPresets();
    juce::StringArray styles;
    for (auto& p : all) styles.addIfNotAlreadyThere (p.style);
    for (auto& st : styles)
    {
        juce::PopupMenu sub;
        for (int i = 0; i < (int) all.size(); ++i)
            if (juce::String (all[(size_t) i].style) == st)
                sub.addItem (i + 1, all[(size_t) i].name, true, i == proc.getFactoryIndex());
        menu.addSubMenu (st, sub);
    }
    userFiles.clear();
    auto folder = SmvrProcessor::userPresetFolder();
    if (folder.isDirectory())
    {
        juce::PopupMenu user;
        for (auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.smvrpreset"))
        {
            userFiles.add (f);
            user.addItem (10000 + userFiles.size() - 1, f.getFileNameWithoutExtension());
        }
        if (userFiles.size() > 0) menu.addSubMenu ("User", user);
    }
    menu.addSeparator();
    menu.addItem (9000, "Save preset...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&body.presetButton),
                        [safe = juce::Component::SafePointer<SmvrEditor> (this)] (int r) { if (safe != nullptr) safe->presetChosen (r); });
}

void SmvrEditor::presetChosen (int r)
{
    if (r <= 0) return;
    if (r == 9000) { savePresetAs(); return; }
    if (r >= 10000) { if (r - 10000 < userFiles.size()) proc.loadUserPreset (userFiles[r - 10000]); }
    else proc.loadFactoryPreset (r - 1);
    refreshPresetText();
}

void SmvrEditor::stepPreset (int dir)
{
    const int n = (int) smvr::factoryPresets().size();
    int i = proc.getFactoryIndex();
    i = i < 0 ? 0 : (i + dir + n) % n;
    proc.loadFactoryPreset (i);
    refreshPresetText();
}

void SmvrEditor::savePresetAs()
{
    auto folder = SmvrProcessor::userPresetFolder();
    folder.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save SMVR preset", folder.getChildFile ("My Preset.smvrpreset"), "*.smvrpreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<SmvrEditor> (this)] (const juce::FileChooser& fc) {
                              if (safe == nullptr) return;
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              auto name = f.getFileNameWithoutExtension().removeCharacters ("/&");
                              safe->proc.saveUserPreset (f.getParentDirectory().getChildFile (name + ".smvrpreset"), "User");
                              safe->refreshPresetText();
                          });
}

void SmvrEditor::showLogoMenu()
{
    juce::PopupMenu menu, size;
    const float cur = proc.settings->defaultScale();
    for (int pct : { 60, 75, 90, 100, 125, 150 })
        size.addItem (100 + pct, juce::String (pct) + "%", true, std::abs (cur * 100 - (float) pct) < 0.5f);
    menu.addSectionHeader ("SMVR");
    menu.addSubMenu ("Default window size (all instances)", size);
    menu.addItem (2, "Make this the default size");
    menu.addItem (3, "Help tips", true, proc.settings->helpOn());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&body.logo),
                        [safe = juce::Component::SafePointer<SmvrEditor> (this)] (int r) { if (safe != nullptr) safe->logoChosen (r); });
}

void SmvrEditor::logoChosen (int r)
{
    if (r > 100)
    {
        const float s = (float) (r - 100) / 100.0f;
        proc.settings->setDefaultScale (s);
        setSize (juce::roundToInt (kW * s), juce::roundToInt (kH * s));
    }
    else if (r == 2) proc.settings->setDefaultScale ((float) getWidth() / kW);
    else if (r == 3) setHelp (! proc.settings->helpOn());
}
