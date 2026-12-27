#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

struct ForgeLook : juce::LookAndFeel_V4
{
    ForgeLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

class BassForgeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BassForgeEditor (BassForgeProcessor&);
    ~BassForgeEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void drawCurve (juce::Graphics&, juce::Rectangle<float>, const bf::EqDesign&, double sr);
    void drawDucking (juce::Graphics&, juce::Rectangle<float>);
    juce::StringArray describe (const bf::Analysis&, const bf::EqDesign&) const;

    static constexpr int kKnobs = 9; // the last two sit in the sidechain panel
    BassForgeProcessor& processor;
    ForgeLook look;
    juce::ComboBox style, duckMode;
    juce::TextButton learn;
    juce::ToggleButton compare { "Compare with original (level matched)" }, listen { "Hear the trigger" };
    std::array<juce::Slider, kKnobs> knobs;
    std::array<juce::Label, kKnobs> labels;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compareAttachment, listenAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    std::array<float, 120> history {}; // last six seconds of ducking
    int ticksSinceKey = 1000;
};
