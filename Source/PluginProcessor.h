#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"

class BassForgeProcessor : public juce::AudioProcessor
{
public:
    BassForgeProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }
    const juce::String getName() const override         { return "BassForge"; }
    bool acceptsMidi() const override                   { return false; }
    bool producesMidi() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.5; }
    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void applyStyle (int index); // message thread
    bf::Analysis getProfile() const;
    bf::Settings getSettings() const;

    juce::AudioProcessorValueTreeState apvts;
    bf::Engine engine;
    std::atomic<int> learnRequest { 0 }; // 1 start, 2 stop

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    mutable juce::SpinLock lock;
    bf::Analysis shared; // guarded by lock
    std::atomic<bool> sharedDirty { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BassForgeProcessor)
};
