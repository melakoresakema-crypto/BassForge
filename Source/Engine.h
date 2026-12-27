#pragma once
#include <juce_dsp/juce_dsp.h>

namespace bf
{
constexpr int kBands = 8, kSections = kBands + 1; // high-pass + 8 bands
inline constexpr float kEdges[kBands + 1] = { 30, 60, 120, 250, 500, 1000, 2000, 4000, 8000 };
inline constexpr float kFreqs[kBands]     = { 45, 85, 170, 350, 700, 1400, 2800, 5600 };
// Balance of a healthy bass DI (dB relative to the average band)
inline constexpr float kNeutral[kBands]   = { 2, 12, 10, 5, 0, -5, -10, -14 };

// Hand-tuned interpretations of each sound, not measurements of any record
struct Style
{
    const char* name;
    float target[kBands];
    float match, low, mids, clank, squash, grind, duck, release;
    float crossover, driveHp, driveLp;
};

inline const Style kStyles[] = {
    { "Currents style",   { 0, 1, 0, -2, 0, 1, 1, 0 },     50, 1,    -1,    60, 60, 55, 6, 90,  200, 600, 6500 },
    { "Architects style", { 0, 0, 1, 0, 1, 1, 0, -1 },     50, 1,    1,     50, 55, 65, 5, 110, 220, 450, 6000 },
    { "Bad Omens style",  { 2, 1, 0, -2, -1, -1, -1, -1 }, 55, 2.5f, -2,    30, 60, 30, 8, 140, 180, 500, 4500 },
    { "Northlane style",  { 1, 1, -1, -2, 0, 1, 2, 1 },    55, 2,    -2,    55, 70, 75, 8, 80,  160, 700, 7500 },
    { "Spiritbox style",  { 1, 1, 0, -2, 0, 0, 1, 0 },     50, 1.5f, -1.5f, 55, 60, 50, 7, 100, 200, 600, 6500 },
    { "Periphery style",  { -1, 0, 0, -1, 1, 2, 2, 1 },    45, 0,    0,     75, 45, 45, 4, 70,  250, 800, 8000 },
    { "Neutral modern",   { 0, 0, 0, 0, 0, 0, 0, 0 },      40, 0,    0,     25, 40, 15, 5, 100, 200, 600, 6000 },
};
constexpr int kNumStyles = (int) (sizeof (kStyles) / sizeof (kStyles[0]));

enum DuckMode { lowsOnly = 0, kickOnly, wholeBass };

struct Analysis
{
    bool valid = false;
    float peakDb = -6, lowDb = -15, highDb = -30, spreadDb = 2, kickHz = 0, kickPeakDb = -100;
    std::array<float, kBands> bands {};
};

struct Settings
{
    int style = 0, duckMode = lowsOnly;
    float match = 50, low = 1, mids = -1, clank = 60, squash = 60, grind = 55,
          duck = 6, release = 90, output = 0;
    bool listen = false, compare = false;
};

using Biquad = std::array<float, 6>;
using Svf = juce::dsp::StateVariableTPTFilter<float>;

inline void setupSvf (Svf& f, const juce::dsp::ProcessSpec& spec, juce::dsp::StateVariableTPTFilterType type, float hz)
{
    f.prepare (spec);
    f.setType (type);
    f.setCutoffFrequency (hz);
}

// Isolates the kick from whatever arrives on the sidechain (35 to 110 Hz)
struct KickFilter
{
    Svf hp, lp1, lp2;
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        using T = juce::dsp::StateVariableTPTFilterType;
        setupSvf (hp, spec, T::highpass, 35.0f);
        setupSvf (lp1, spec, T::lowpass, 110.0f);
        setupSvf (lp2, spec, T::lowpass, 110.0f);
    }
    void reset() { hp.reset(); lp1.reset(); lp2.reset(); }
    float operator() (float x) { return lp2.processSample (0, lp1.processSample (0, hp.processSample (0, x))); }
};

inline double responseDb (const Biquad& c, double f, double sr)
{
    const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * f / sr);
    const auto num = (double) c[0] + (double) c[1] * z + (double) c[2] * z * z;
    const auto den = (double) c[3] + (double) c[4] * z + (double) c[5] * z * z;
    return 20.0 * std::log10 (std::abs (num / den) + 1e-12);
}

struct EqDesign
{
    std::array<Biquad, kSections> sections {};
    std::array<float, kBands> moves {};
    float trimDb = 0;
    double magnitudeDb (double f, double sr) const
    {
        double db = 0;
        for (auto& s : sections) db += responseDb (s, f, sr);
        return db;
    }
};

inline EqDesign designEq (const Analysis& a, const Settings& s, double sr)
{
    using C = juce::dsp::IIR::ArrayCoefficients<float>;
    EqDesign d;
    const auto& style = kStyles[juce::jlimit (0, kNumStyles - 1, s.style)];
    std::array<float, kBands> want {}, gain {};
    if (a.valid)
        for (int i = 0; i < kBands; ++i)
            want[(size_t) i] = s.match / 100.0f
                * juce::jlimit (-6.0f, i == 0 ? 3.0f : 5.0f, (kNeutral[i] + style.target[i] - a.bands[(size_t) i]) * 0.75f);

    auto band = [sr] (int i, float db) -> Biquad
    {
        const float g = juce::Decibels::decibelsToGain (db);
        if (i == 0)          return C::makeLowShelf (sr, kFreqs[0], 0.707f, g);
        if (i == kBands - 1) return C::makeHighShelf (sr, kFreqs[i], 0.707f, g);
        return C::makePeakFilter (sr, kFreqs[i], 1.1f, g);
    };
    auto probe = [] (int i) { return i == 0 ? 35.0 : i == kBands - 1 ? 7000.0 : (double) kFreqs[i]; };

    gain = want;
    for (int pass = 0; pass < 10; ++pass)
        for (int i = 0; i < kBands; ++i)
        {
            double total = 0;
            for (int j = 0; j < kBands; ++j) total += responseDb (band (j, gain[(size_t) j]), probe (i), sr);
            gain[(size_t) i] = juce::jlimit (-9.0f, 8.0f, gain[(size_t) i] + 0.6f * (want[(size_t) i] - (float) total));
        }

    d.sections[0] = C::makeHighPass (sr, 28.0f, 0.707f);
    for (int i = 0; i < kBands; ++i) d.sections[(size_t) i + 1] = band (i, gain[(size_t) i]);

    double before = 0, after = 0;
    for (int i = 0; i < kBands; ++i)
    {
        double m = 0;
        for (int j = 1; j <= kBands; ++j) m += responseDb (d.sections[(size_t) j], probe (i), sr);
        d.moves[(size_t) i] = (float) m;
        const double p = std::pow (10.0, a.bands[(size_t) i] / 10.0);
        before += p;
        after += p * std::pow (10.0, m / 10.0);
    }
    d.trimDb = a.valid ? juce::jlimit (-6.0f, 6.0f, (float) (-10.0 * std::log10 (after / before))) : 0.0f;
    return d;
}

//==============================================================================
// Listens to the bass and, at the same time, to the kick on the sidechain
class Learner
{
public:
    void prepare (double rate)
    {
        sr = rate;
        const juce::dsp::ProcessSpec spec { rate, 512, 1 };
        using T = juce::dsp::StateVariableTPTFilterType;
        setupSvf (lowF, spec, T::lowpass, 200.0f);
        setupSvf (highF, spec, T::highpass, 200.0f);
        kick.prepare (spec);
        start();
    }

    void start()
    {
        lowF.reset(); highF.reset(); kick.reset();
        power.fill (0.0); keyPower.fill (0.0);
        fill = frames = keyFrames = 0;
        lowSum = highSum = dbSum = dbSquares = frameLow = frameHigh = frameAll = frameKey = 0;
        peak = framePeak = keyPeak = 0;
    }

    int needed() const     { return juce::roundToInt (10.0 * sr / N); }
    bool full() const      { return frames >= needed(); }
    bool usable() const    { return frames >= (int) (2.0 * sr / N); }
    float progress() const { return (float) frames / (float) needed(); }

    void push (float bass, float key)
    {
        if (full()) return;
        const float l = lowF.processSample (0, bass), h = highF.processSample (0, bass), k = kick (key);
        frame[(size_t) fill] = bass;
        keyFrame[(size_t) fill] = k;
        frameAll += bass * bass;
        frameLow += l * l;
        frameHigh += h * h;
        frameKey += k * k;
        framePeak = juce::jmax (framePeak, std::abs (bass));
        keyPeak = juce::jmax (keyPeak, std::abs (k));
        if (++fill == N) commit();
    }

    Analysis result()
    {
        Analysis a;
        if (! usable()) return a;
        auto db = [] (double v) { return (float) (10.0 * std::log10 (v + 1e-20)); };
        const double count = (double) frames * N, hz = sr / N;
        a.valid = true;
        a.peakDb = juce::Decibels::gainToDecibels (peak);
        a.lowDb = db (lowSum / count);
        a.highDb = db (highSum / count);
        const double meanDb = dbSum / frames;
        a.spreadDb = (float) std::sqrt (juce::jmax (0.0, dbSquares / frames - meanDb * meanDb));

        float mean = 0;
        for (int b = 0; b < kBands; ++b)
        {
            double sum = 0;
            for (int i = (int) (kEdges[b] / hz); i < (int) (kEdges[b + 1] / hz); ++i) sum += power[(size_t) i];
            a.bands[(size_t) b] = db (sum);
            mean += a.bands[(size_t) b] / kBands;
        }
        for (auto& b : a.bands) b -= mean;

        if (keyFrames >= 3 && juce::Decibels::gainToDecibels (keyPeak) > -40.0f)
        {
            int best = (int) (35 / hz);
            for (int i = best; i <= (int) (130 / hz); ++i)
                if (keyPower[(size_t) i] > keyPower[(size_t) best]) best = i;
            // parabolic fit between bins for a finer frequency
            const float l = db (keyPower[(size_t) best - 1]), c = db (keyPower[(size_t) best]), r = db (keyPower[(size_t) best + 1]);
            const float curve = l - 2 * c + r;
            const float offset = curve < -0.001f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (l - r) / curve) : 0.0f;
            a.kickHz = (float) ((best + offset) * hz);
            a.kickPeakDb = juce::Decibels::gainToDecibels (keyPeak);
        }
        return a;
    }

private:
    static constexpr int order = 13, N = 1 << order;

    void addSpectrum (const std::array<float, N>& in, std::array<double, N / 2>& sum)
    {
        for (int i = 0; i < N; ++i)
            data[(size_t) i] = in[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / N));
        std::fill (data.begin() + N, data.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (data.data());
        for (int i = 0; i < N / 2; ++i) sum[(size_t) i] += (double) data[(size_t) i] * data[(size_t) i];
    }

    void commit()
    {
        if (frameAll / N > 1.0e-5)
        {
            addSpectrum (frame, power);
            lowSum += frameLow;
            highSum += frameHigh;
            const double frameDb = 10.0 * std::log10 (frameLow / N + 1e-9);
            dbSum += frameDb;
            dbSquares += frameDb * frameDb;
            peak = juce::jmax (peak, framePeak);
            ++frames;
        }
        if (frameKey / N > 1.0e-6)
        {
            addSpectrum (keyFrame, keyPower);
            ++keyFrames;
        }
        fill = 0;
        frameAll = frameLow = frameHigh = frameKey = 0;
        framePeak = 0;
    }

    double sr = 48000;
    juce::dsp::FFT fft { order };
    Svf lowF, highF;
    KickFilter kick;
    std::array<float, N> frame {}, keyFrame {};
    std::array<float, 2 * N> data {};
    std::array<double, N / 2> power {}, keyPower {};
    int fill = 0, frames = 0, keyFrames = 0;
    double lowSum = 0, highSum = 0, dbSum = 0, dbSquares = 0, frameLow = 0, frameHigh = 0, frameAll = 0, frameKey = 0;
    float peak = 0, framePeak = 0, keyPeak = 0;
};

//==============================================================================
struct Env
{
    float a = 0, r = 0, v = 0;
    void set (double sr, float attackMs, float releaseMs)
    {
        a = (float) std::exp (-1.0 / (0.001 * attackMs * sr));
        r = (float) std::exp (-1.0 / (0.001 * releaseMs * sr));
    }
    float operator() (float x) { v = x + (x > v ? a : r) * (v - x); return v; }
};

inline float gainReduction (float levelDb, float thresholdDb, float ratio)
{
    constexpr float knee = 6.0f;
    const float over = levelDb - thresholdDb, slope = 1.0f - 1.0f / ratio;
    if (over <= -knee / 2) return 0.0f;
    if (over < knee / 2)   return slope * (over + knee / 2) * (over + knee / 2) / (2 * knee);
    return slope * over;
}

//==============================================================================
class Engine
{
public:
    Analysis profile;             // owned by the audio thread
    bool profileChanged = false;
    int version = 0;
    std::atomic<bool> learning { false };
    std::atomic<float> progress { 0 }, compMeter { 0 };
    std::atomic<float> duckMeter { 0 }, keyMeter { 0 }; // peaks since the UI last read them

    void prepare (double rate, int maxBlock)
    {
        sr = rate;
        blockSize = juce::jmax (16, maxBlock);
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) blockSize, 1 };
        using T = juce::dsp::StateVariableTPTFilterType;

        for (auto* f : { &eq[0], &eq[1], &eq[2], &eq[3], &eq[4], &eq[5], &eq[6], &eq[7], &eq[8], &midsEq, &clankEq })
        {
            f->coefficients = new juce::dsp::IIR::Coefficients<float> (1, 0, 0, 1, 0, 0);
            f->reset();
        }
        split.prepare (spec);
        setupSvf (preHp, spec, T::highpass, 600.0f);
        setupSvf (postLp, spec, T::lowpass, 6500.0f);
        setupSvf (postHp, spec, T::highpass, 200.0f);
        setupSvf (kickBand, spec, T::bandpass, 60.0f);
        kickBand.setResonance (1.2f);
        keyFilter.prepare (spec);

        over = std::make_unique<juce::dsp::Oversampling<float>> ((size_t) 1, (size_t) 2,
                  juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        over->initProcessing ((size_t) blockSize);
        osLatency = juce::roundToInt (over->getLatencyInSamples());
        lookahead = juce::roundToInt (0.008 * sr); // lets the duck arrive with the kick

        auto delay = [&spec] (Delay& d, int samples)
        {
            d.prepare (spec);
            d.setMaximumDelayInSamples (samples + 1);
            d.setDelay ((float) samples);
        };
        delay (lowDelay, osLatency + lookahead);
        delay (highDelay, osLatency + lookahead);
        delay (dryDelay, osLatency + lookahead);
        delay (dirtyDelay, lookahead);
        delay (keyDelay, osLatency);

        for (auto* b : { &work, &key, &dry, &dirty, &cleanBuffer }) b->setSize (1, blockSize);
        learner.prepare (sr);
        for (auto* e : { &lowEnv, &highEnv, &gateEnv, &keyEnv, &keyPeakHold }) e->v = 0;
        lowEnv.set (sr, 12, 120);
        highEnv.set (sr, 6, 90);
        gateEnv.set (sr, 1, 60);
        keyEnv.set (sr, 0.5f, 30);
        keyPeakHold.set (sr, 0.1f, 4000);
        duckState = 0;
        dryPower = wetPower = 1.0e-6f;
        inGain.reset (sr, 0.05);
        outGain.reset (sr, 0.05);
        learning = false;
        needsUpdate = true;
    }

    int latency() const { return osLatency + lookahead; }

    void startLearn() { learner.start(); progress = 0; learning = true; }
    void stopLearn()  { if (learning && learner.usable()) finishLearn(); learning = false; }

    // main is replaced in place (mono bass, copied to every channel); side may be null
    void process (juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* side, const Settings& s)
    {
        for (int start = 0; start < main.getNumSamples(); start += blockSize)
            processBlock (main, side, start, juce::jmin (blockSize, main.getNumSamples() - start), s);
    }

private:
    using Delay = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None>;
    using Iir = juce::dsp::IIR::Filter<float>;

    static float tick (Delay& d, float x) { d.pushSample (0, x); return d.popSample (0); }

    static void monoSum (const juce::AudioBuffer<float>& in, float* out, int start, int n)
    {
        const int channels = in.getNumChannels();
        juce::FloatVectorOperations::clear (out, n);
        for (int ch = 0; ch < channels; ++ch)
            juce::FloatVectorOperations::addWithMultiply (out, in.getReadPointer (ch, start), 1.0f / (float) channels, n);
    }

    void finishLearn()
    {
        profile = learner.result();
        profileChanged = true;
        ++version;
        learning = false;
    }

    void update (const Settings& s)
    {
        using C = juce::dsp::IIR::ArrayCoefficients<float>;
        const auto& style = kStyles[juce::jlimit (0, kNumStyles - 1, s.style)];
        if (needsUpdate || s.style != last.style || ! juce::exactlyEqual (s.match, last.match) || version != lastVersion)
        {
            design = designEq (profile, s, sr);
            for (int i = 0; i < kSections; ++i) *eq[(size_t) i].coefficients = design.sections[(size_t) i];
        }
        *midsEq.coefficients = C::makePeakFilter (sr, 500.0f, 0.8f, juce::Decibels::decibelsToGain (s.mids));
        *clankEq.coefficients = C::makePeakFilter (sr, 2200.0f, 0.7f, juce::Decibels::decibelsToGain (s.clank * 0.09f));
        split.setCutoffFrequency (style.crossover);
        preHp.setCutoffFrequency (style.driveHp);
        postLp.setCutoffFrequency (style.driveLp);
        kickBand.setCutoffFrequency (profile.kickHz > 30 ? profile.kickHz : 60.0f);
        last = s;
        lastVersion = version;
        needsUpdate = false;
    }

    void processBlock (juce::AudioBuffer<float>& main, const juce::AudioBuffer<float>* side,
                       int start, int n, const Settings& s)
    {
        const auto db = [] (float g) { return juce::Decibels::gainToDecibels (g, -100.0f); };
        const auto lin = [] (float d) { return juce::Decibels::decibelsToGain (d, -100.0f); };

        auto* x = work.getWritePointer (0);
        auto* k = key.getWritePointer (0);
        auto* original = dry.getWritePointer (0);
        auto* drive = dirty.getWritePointer (0);
        monoSum (main, x, start, n);
        if (side != nullptr) monoSum (*side, k, start, n);
        else juce::FloatVectorOperations::clear (k, n);
        keyMeter = juce::jmax (keyMeter.load(), key.getMagnitude (0, 0, n));

        if (learning)
        {
            for (int i = 0; i < n; ++i) learner.push (x[i], k[i]);
            progress = learner.progress();
            if (learner.full()) finishLearn();
        }
        for (int i = 0; i < n; ++i) original[i] = tick (dryDelay, x[i]);
        update (s);

        const float autoGain = profile.valid ? juce::jlimit (-24.0f, 30.0f, -6.0f - profile.peakDb) : 0.0f;
        inGain.setTargetValue (lin (autoGain + design.trimDb));
        for (int i = 0; i < n; ++i) x[i] *= inGain.getNextValue();
        juce::dsp::AudioBlock<float> block (work.getArrayOfWritePointers(), 1, (size_t) n);
        juce::dsp::ProcessContextReplacing<float> context (block);
        for (auto& f : eq) f.process (context);

        // thresholds come from what was heard while learning
        const float highLevel = profile.valid ? profile.highDb + autoGain + design.trimDb
                                  + (design.moves[4] + design.moves[5] + design.moves[6]) / 3.0f : -30.0f;
        const float lowThresh = profile.valid ? profile.lowDb + autoGain + design.trimDb + 6.0f - s.squash * 0.12f
                                              : -12.0f - s.squash * 0.1f;
        const float highThresh = highLevel + 10.0f - s.squash * 0.1f;
        const float engage = juce::jmin (1.0f, s.squash / 40.0f);
        const float lowRatio = 1.0f + (juce::jlimit (3.0f, 8.0f, 2.0f + profile.spreadDb) - 1.0f) * engage;
        const float highRatio = 1.0f + 2.0f * engage;
        const float lowMakeup = s.squash * 0.035f + s.low, highMakeup = s.squash * 0.025f;

        const float amount = 1.0f + s.grind * 0.08f;
        const float preGain = amount * 0.35f * lin (-highLevel - highMakeup);
        const float postGain = lin (highLevel + highMakeup) / std::tanh (0.35f * amount);
        float maxComp = 0;
        auto* cleanTop = cleanBuffer.getWritePointer (0);

        for (int i = 0; i < n; ++i)
        {
            float low = 0, top = 0;
            split.processSample (0, x[i], low, top);

            const float lowGr = gainReduction (db (lowEnv (std::abs (low))), lowThresh, lowRatio);
            low *= lin (lowMakeup - lowGr);
            const float highGr = gainReduction (db (highEnv (std::abs (top))), highThresh, highRatio);
            top = clankEq.processSample (midsEq.processSample (top * lin (highMakeup - highGr)));
            maxComp = juce::jmax (maxComp, lowGr);

            // keep string noise between notes out of the distortion
            const float gate = juce::jlimit (0.0f, 1.0f, (db (gateEnv (std::abs (top))) - (highLevel - 30.0f)) / 10.0f);
            drive[i] = preHp.processSample (0, top) * preGain * gate;
            x[i] = tick (lowDelay, low);
            cleanTop[i] = tick (highDelay, top);
            k[i] = tick (keyDelay, k[i]);
        }

        juce::dsp::AudioBlock<float> driveBlock (dirty.getArrayOfWritePointers(), 1, (size_t) n);
        auto up = over->processSamplesUp (driveBlock);
        auto* u = up.getChannelPointer (0);
        const float bias = std::tanh (0.2f);
        for (size_t i = 0; i < up.getNumSamples(); ++i) u[i] = std::tanh (u[i] + 0.2f) - bias;
        over->processSamplesDown (driveBlock);

        const float dirtyMix = s.grind / 100.0f * 2.0f, cleanMix = 1.0f - 0.4f * s.grind / 100.0f;
        const float thresholdDb = profile.kickPeakDb > -60.0f ? profile.kickPeakDb - 14.0f : -200.0f;
        const float attack = (float) std::exp (-1.0 / (0.001 * sr));
        const float release = (float) std::exp (-1.0 / (0.001 * s.release * sr));
        const float ceiling = lin (-5.0f), knee = lin (-7.0f);
        outGain.setTargetValue (lin (s.output));
        float maxDuck = 0;

        for (int i = 0; i < n; ++i)
        {
            const float wetDrive = postLp.processSample (0, postHp.processSample (0, drive[i])) * postGain;
            float low = x[i];
            const float top = cleanTop[i] * cleanMix + tick (dirtyDelay, wetDrive) * dirtyMix;

            // kick detector
            const float kick = keyFilter (k[i]);
            const float level = keyEnv (std::abs (kick));
            const float held = keyPeakHold (level);
            const float thresh = thresholdDb > -100.0f ? thresholdDb : juce::jmax (-50.0f, db (held) - 14.0f);
            const float target = juce::jlimit (0.0f, 1.0f, (db (level) - thresh) / 8.0f);
            duckState = target + (target > duckState ? attack : release) * (duckState - target);
            const float duckDb = s.duck * duckState;
            const float duckGain = lin (-duckDb);
            maxDuck = juce::jmax (maxDuck, duckDb);

            if (s.duckMode == lowsOnly) low *= duckGain;
            float y = low + top;
            const float band = kickBand.processSample (0, y) / 1.2f; // unity gain at the kick
            if (s.duckMode == kickOnly)  y -= (1.0f - duckGain) * band;
            if (s.duckMode == wholeBass) y *= duckGain;

            if (const float a = std::abs (y); a > knee)
                y = std::copysign (knee + (ceiling - knee) * std::tanh ((a - knee) / (ceiling - knee)), y);
            y *= outGain.getNextValue();
            x[i] = s.listen ? kick : y;
        }

        // level-matched compare with the untouched DI
        const float dp = std::pow (dry.getRMSLevel (0, 0, n), 2.0f), wp = std::pow (work.getRMSLevel (0, 0, n), 2.0f);
        if (dp > 1.0e-6f && ! s.listen)
        {
            const float c = (float) std::exp (-n / (1.5 * sr));
            dryPower = dp + c * (dryPower - dp);
            wetPower = wp + c * (wetPower - wp);
        }
        if (s.compare && ! s.listen)
            juce::FloatVectorOperations::copyWithMultiply (x, original, juce::jmin (32.0f, std::sqrt (wetPower / dryPower)), n);

        for (int ch = 0; ch < main.getNumChannels(); ++ch) main.copyFrom (ch, start, x, n);
        compMeter = maxComp;
        duckMeter = juce::jmax (duckMeter.load(), maxDuck);
    }

    double sr = 48000;
    int blockSize = 512, osLatency = 0, lookahead = 0, lastVersion = -1;
    bool needsUpdate = true;
    Settings last;
    EqDesign design;
    std::array<Iir, kSections> eq;
    Iir midsEq, clankEq;
    juce::dsp::LinkwitzRileyFilter<float> split;
    Svf preHp, postLp, postHp, kickBand;
    KickFilter keyFilter;
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    Delay lowDelay, highDelay, dryDelay, dirtyDelay, keyDelay;
    juce::AudioBuffer<float> work, key, dry, dirty, cleanBuffer;
    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f };
    Env lowEnv, highEnv, gateEnv, keyEnv, keyPeakHold;
    float duckState = 0, dryPower = 1.0e-6f, wetPower = 1.0e-6f;
    Learner learner;
};
} // namespace bf
