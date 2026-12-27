#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

constexpr double kBeat = 60.0 / 140.0;

// Uneven 8th notes on a low A with harmonics
static float bassAt (double t)
{
    const double note = std::fmod (t, kBeat / 2);
    const float velocity = ((int) (t / (kBeat / 2)) % 3 == 0) ? 0.2f : 0.11f;
    double v = 0;
    for (int h = 1; h <= 12; ++h) v += std::sin (juce::MathConstants<double>::twoPi * 55.0 * h * t) / h;
    return (float) (v * std::exp (-note * 3) * juce::jmin (1.0, note * 400)) * velocity;
}

// Kick on every other beat, snare on the rest
static float drumsAt (double t, bool kick, bool snare, juce::Random& r)
{
    const int beat = (int) (t / kBeat);
    const double s = std::fmod (t, kBeat);
    if (beat % 2 == 0)
        return kick ? (float) (std::sin (juce::MathConstants<double>::twoPi * 62.0 * s) * std::exp (-s * 16)) * 0.5f : 0.0f;
    return snare ? (float) (((r.nextFloat() * 2 - 1) * 0.25 + std::sin (juce::MathConstants<double>::twoPi * 200 * s) * 0.2)
                            * std::exp (-s * 20)) : 0.0f;
}

static juce::AudioBuffer<float> makeInput (double sr, bool sidechain, bool kick = true, bool snare = true)
{
    juce::AudioBuffer<float> out (sidechain ? 4 : 2, (int) (sr * 13.0));
    out.clear();
    juce::Random r (3);
    for (int i = 0; i < out.getNumSamples(); ++i)
    {
        const double t = i / sr;
        const float b = bassAt (t), d = drumsAt (t, kick, snare, r);
        out.setSample (0, i, b);
        out.setSample (1, i, b);
        if (sidechain) { out.setSample (2, i, d); out.setSample (3, i, d); }
    }
    return out;
}

static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what); failures += ! ok; }

static juce::AudioBuffer<float> run (BassForgeProcessor& p, const juce::AudioBuffer<float>& in, int block = 512)
{
    juce::AudioBuffer<float> out;
    out.makeCopyOf (in);
    juce::MidiBuffer midi;
    for (int s = 0; s < out.getNumSamples(); s += block)
    {
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), out.getNumChannels(), s,
                                       juce::jmin (block, out.getNumSamples() - s));
        p.processBlock (part, midi);
    }
    return out;
}

static void set (BassForgeProcessor& p, const char* id, float v)
{
    auto* q = p.apvts.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

// level of ducked vs unducked output inside a window after each hit on the given beat parity
static float change (const juce::AudioBuffer<float>& ducked, const juce::AudioBuffer<float>& plain,
                     double sr, int latency, int parity, double from, double to, double lowpassHz)
{
    juce::dsp::IIR::Filter<float> a, b;
    a.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (sr, (float) lowpassHz);
    b.coefficients = a.coefficients;
    double x = 0, y = 0;
    for (int i = 0; i < ducked.getNumSamples(); ++i)
    {
        const float da = a.processSample (ducked.getSample (0, i)), db = b.processSample (plain.getSample (0, i));
        const double t = (i - latency) / sr;
        if (t < 2.0 || (int) (t / kBeat) % 2 != parity) continue;
        const double s = std::fmod (t, kBeat);
        if (s >= from && s < to) { x += (double) da * da; y += (double) db * db; }
    }
    return (float) (10.0 * std::log10 ((x + 1e-20) / (y + 1e-20)));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n== %.0f Hz\n", sr);
        BassForgeProcessor p;
        p.setRateAndBufferSizeDetails (sr, 512);
        p.prepareToPlay (sr, 512);
        const int latency = p.getLatencySamples();
        const auto input = makeInput (sr, true);

        p.learnRequest = 1;
        run (p, input);
        const auto a = p.getProfile();
        std::printf ("peak %.1f  kick %.1f Hz  spread %.1f dB  latency %d\n", a.peakDb, a.kickHz, a.spreadDb, latency);
        check (a.valid && ! p.engine.learning, "learn completes");
        check (std::abs (a.kickHz - 62.0f) < 6.0f, "finds the kick frequency on the sidechain");

        for (int s = 0; s < bf::kNumStyles; ++s)
        {
            p.applyStyle (s);
            const auto out = run (p, input, 479);
            const float peak = juce::Decibels::gainToDecibels (out.getMagnitude (0, 0, out.getNumSamples()));
            const float rms = juce::Decibels::gainToDecibels (out.getRMSLevel (0, 0, out.getNumSamples()));
            std::printf ("%-18s peak %6.1f  rms %6.1f\n", bf::kStyles[s].name, peak, rms);
            check (std::isfinite (rms) && peak < -3.5f && peak > -12.0f, "output sane");
        }

        p.applyStyle (0);
        set (p, "duck", 9.0f);
        const char* modes[] = { "lows", "kick frequency", "whole" };
        for (int mode = 0; mode < 3; ++mode)
        {
            set (p, "duckMode", (float) mode);
            set (p, "duck", 0.0f); run (p, input); const auto plain = run (p, input);
            set (p, "duck", 9.0f); run (p, input); const auto ducked = run (p, input);
            const float onKick  = change (ducked, plain, sr, latency, 0, 0.0, 0.05, 100.0);
            const float onStart = change (ducked, plain, sr, latency, 0, 0.0, 0.008, 100.0);
            const float between = change (ducked, plain, sr, latency, 0, 0.33, 0.42, 100.0);
            const float onSnare = change (ducked, plain, sr, latency, 1, 0.0, 0.08, 100.0);
            std::printf ("%-15s kick %.1f  first 8 ms %.1f  between %.1f  snare %.1f dB\n", modes[mode], onKick, onStart, between, onSnare);
            // the narrow dip removes less of the whole low end than the other modes
            check (onKick < -4.0f && onStart < (mode == 1 ? -2.0f : -3.0f), "ducks as the kick lands");
            check (between > -1.0f && onSnare > -1.0f, "recovers, and ignores the snare");
        }
        set (p, "duckMode", 0.0f);

        // ducking has to work before anyone presses Learn
        {
            BassForgeProcessor fresh;
            fresh.setRateAndBufferSizeDetails (sr, 512);
            set (fresh, "duck", 0.0f); fresh.prepareToPlay (sr, 512); const auto plain = run (fresh, input);
            set (fresh, "duck", 9.0f); fresh.prepareToPlay (sr, 512); const auto ducked = run (fresh, input);
            const float onKick  = change (ducked, plain, sr, latency, 0, 0.0, 0.05, 100.0);
            const float between = change (ducked, plain, sr, latency, 0, 0.33, 0.42, 100.0);
            const float onSnare = change (ducked, plain, sr, latency, 1, 0.0, 0.08, 100.0);
            std::printf ("unlearned       kick %.1f  between %.1f  snare %.1f dB\n", onKick, between, onSnare);
            check (onKick < -4.0f && between > -1.0f && onSnare > -1.0f, "ducks correctly before Learn");
        }

        // without a sidechain the duck control must do nothing
        BassForgeProcessor q;
        q.getBus (true, 1)->enable (false);
        q.setRateAndBufferSizeDetails (sr, 512);
        const auto dryInput = makeInput (sr, false);
        set (q, "duck", 0.0f);  q.prepareToPlay (sr, 512); const auto one = run (q, dryInput);
        set (q, "duck", 18.0f); q.prepareToPlay (sr, 512); const auto two = run (q, dryInput);
        float difference = 0;
        for (int i = 0; i < one.getNumSamples(); ++i)
            difference = juce::jmax (difference, std::abs (one.getSample (0, i) - two.getSample (0, i)));
        check (difference < 1.0e-6f, "no sidechain, no ducking");

        juce::MemoryBlock state;
        p.getStateInformation (state);
        BassForgeProcessor restored;
        restored.setStateInformation (state.getData(), (int) state.getSize());
        check (restored.getProfile().valid && std::abs (restored.getProfile().kickHz - a.kickHz) < 0.1f, "state restores");

        set (p, "compare", 1.0f);
        const auto compared = run (p, input, 2048);
        set (p, "compare", 0.0f);
        set (p, "listen", 1.0f);
        const auto heard = run (p, input);
        set (p, "listen", 0.0f);
        check (std::isfinite (compared.getRMSLevel (0, 0, compared.getNumSamples()))
               && heard.getMagnitude (0, 0, heard.getNumSamples()) > 0.1f, "compare and hear-the-trigger");

        if (sr == 48000.0 && argc > 1)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
            const juce::File file { juce::String (argv[1]) };
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
        }
    }
    std::printf ("\n%d failures\n", failures);
    return failures > 0;
}
