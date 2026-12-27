#include "PluginProcessor.h"
#include "PluginEditor.h"

BassForgeProcessor::BassForgeProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "BassForge", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout BassForgeProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    juce::StringArray names;
    for (auto& s : bf::kStyles) names.add (s.name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "style", 1 }, "Style", names, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "duckMode", 1 }, "Duck mode",
                juce::StringArray { "Duck the lows only", "Duck the kick frequency only", "Duck the whole bass" }, 0));

    auto add = [&layout] (const char* id, const char* name, float lo, float hi, float def, const char* unit)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi, 0.1f), def,
            juce::AudioParameterFloatAttributes().withLabel (unit)));
    };
    const auto& d = bf::kStyles[0];
    add ("match", "Tone match", 0, 100, d.match, "%");
    add ("low", "Low", -6, 6, d.low, "dB");
    add ("mids", "Mids", -6, 6, d.mids, "dB");
    add ("clank", "Clank", 0, 100, d.clank, "%");
    add ("squash", "Squash", 0, 100, d.squash, "%");
    add ("grind", "Grind", 0, 100, d.grind, "%");
    add ("duck", "Duck", 0, 18, d.duck, "dB");
    add ("release", "Release", 30, 300, d.release, "ms");
    add ("output", "Output", -12, 12, 0, "dB");
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "listen", 1 }, "Hear the trigger", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "compare", 1 }, "Compare with original", false));
    return layout;
}

bf::Settings BassForgeProcessor::getSettings() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    bf::Settings s;
    s.style = (int) v ("style");  s.duckMode = (int) v ("duckMode");
    s.match = v ("match");  s.low = v ("low");        s.mids = v ("mids");
    s.clank = v ("clank");  s.squash = v ("squash");  s.grind = v ("grind");
    s.duck = v ("duck");    s.release = v ("release"); s.output = v ("output");
    s.listen = v ("listen") > 0.5f;
    s.compare = v ("compare") > 0.5f;
    return s;
}

void BassForgeProcessor::applyStyle (int index)
{
    const auto& s = bf::kStyles[juce::jlimit (0, bf::kNumStyles - 1, index)];
    auto set = [this] (const char* id, float value)
    {
        auto* p = apvts.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    };
    set ("style", (float) index);
    set ("match", s.match); set ("low", s.low);       set ("mids", s.mids);
    set ("clank", s.clank); set ("squash", s.squash); set ("grind", s.grind);
    set ("duck", s.duck);   set ("release", s.release);
}

void BassForgeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    const juce::SpinLock::ScopedLockType sl (lock);
    engine.profile = shared;
    ++engine.version;
    setLatencySamples (engine.latency());
}

bool BassForgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    const auto out = layouts.getMainOutputChannelSet();
    if (out != layouts.getMainInputChannelSet() || (out != mono && out != stereo))
        return false;
    if (layouts.inputBuses.size() < 2) return true;
    const auto side = layouts.inputBuses.getReference (1);
    return side.isDisabled() || side == mono || side == stereo;
}

void BassForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (sharedDirty)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (sl.isLocked())
        {
            engine.profile = shared;
            ++engine.version;
            sharedDirty = false;
        }
    }

    const int request = learnRequest.exchange (0);
    if (request == 1) engine.startLearn();
    if (request == 2) engine.stopLearn();

    auto main = getBusBuffer (buffer, true, 0);
    juce::AudioBuffer<float> side;
    if (getBusCount (true) > 1 && getChannelCountOfBus (true, 1) > 0)
        side = getBusBuffer (buffer, true, 1);
    engine.process (main, side.getNumChannels() > 0 ? &side : nullptr, getSettings());

    if (engine.profileChanged)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (sl.isLocked())
        {
            shared = engine.profile;
            engine.profileChanged = false;
        }
    }
}

bf::Analysis BassForgeProcessor::getProfile() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return shared;
}

void BassForgeProcessor::getStateInformation (juce::MemoryBlock& data)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName ("profile"), nullptr);
    const auto a = getProfile();
    juce::ValueTree t ("profile");
    t.setProperty ("valid", a.valid, nullptr);
    t.setProperty ("peak", a.peakDb, nullptr);
    t.setProperty ("low", a.lowDb, nullptr);
    t.setProperty ("high", a.highDb, nullptr);
    t.setProperty ("spread", a.spreadDb, nullptr);
    t.setProperty ("kickHz", a.kickHz, nullptr);
    t.setProperty ("kickPeak", a.kickPeakDb, nullptr);
    for (int i = 0; i < bf::kBands; ++i)
        t.setProperty ("band" + juce::String (i), a.bands[(size_t) i], nullptr);
    state.appendChild (t, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, data);
}

void BassForgeProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (auto t = state.getChildWithName ("profile"); t.isValid())
    {
        bf::Analysis a;
        a.valid = (bool) t["valid"];
        a.peakDb = t["peak"];     a.lowDb = t["low"];   a.highDb = t["high"];
        a.spreadDb = t["spread"]; a.kickHz = t["kickHz"]; a.kickPeakDb = t["kickPeak"];
        for (int i = 0; i < bf::kBands; ++i)
            a.bands[(size_t) i] = t["band" + juce::String (i)];
        const juce::SpinLock::ScopedLockType sl (lock);
        shared = a;
        sharedDirty = true;
    }
    apvts.replaceState (state);
}

juce::AudioProcessorEditor* BassForgeProcessor::createEditor() { return new BassForgeEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BassForgeProcessor(); }
