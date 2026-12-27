#include "PluginEditor.h"

namespace colours
{
    const juce::Colour shell { 0xff232a33 }, well { 0xff1a2028 }, head { 0xffe9e5da },
                       accent { 0xff6fc2b2 }, steel { 0xff8696a7 }, lug { 0xff3a4553 };
}

ForgeLook::ForgeLook()
{
    using namespace colours;
    setColour (juce::Slider::textBoxTextColourId, steel);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, head);
    setColour (juce::ComboBox::backgroundColourId, well);
    setColour (juce::ComboBox::textColourId, head);
    setColour (juce::ComboBox::outlineColourId, lug);
    setColour (juce::PopupMenu::backgroundColourId, well);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lug);
    setColour (juce::TextButton::buttonColourId, lug);
    setColour (juce::TextButton::textColourOffId, head);
    setColour (juce::ToggleButton::textColourId, head);
    setColour (juce::ToggleButton::tickColourId, accent);
}

// Each knob is a knurled bass control seen from above
void ForgeLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                  float startAngle, float endAngle, juce::Slider&)
{
    using namespace colours;
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);

    auto arc = [&] (float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0, startAngle, to, true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (3.0f));
    };
    arc (endAngle, lug);
    arc (angle, accent);

    const float cap = r - 6;
    g.setColour (steel);
    for (int i = 0; i < 32; ++i)
    {
        const float a = (float) i * juce::MathConstants<float>::twoPi / 32;
        g.drawLine ({ c.getPointOnCircumference (cap - 4, a), c.getPointOnCircumference (cap, a) }, 1.6f);
    }
    g.setColour (head);
    g.fillEllipse (juce::Rectangle<float> (2 * cap - 8, 2 * cap - 8).withCentre (c));
    g.setColour (shell);
    g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre (c.getPointOnCircumference (cap - 10, angle)));
}

BassForgeEditor::BassForgeEditor (BassForgeProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&look);

    for (int i = 0; i < bf::kNumStyles; ++i) style.addItem (bf::kStyles[i].name, i + 1);
    style.setSelectedId (p.getSettings().style + 1, juce::dontSendNotification);
    style.onChange = [this] { processor.applyStyle (style.getSelectedId() - 1); };
    addAndMakeVisible (style);

    duckMode.addItemList (p.apvts.getParameter ("duckMode")->getAllValueStrings(), 1);
    addAndMakeVisible (duckMode);
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "duckMode", duckMode);

    learn.onClick = [this] { processor.learnRequest = processor.engine.learning ? 2 : 1; };
    learn.setColour (juce::TextButton::buttonColourId, colours::accent);
    learn.setColour (juce::TextButton::textColourOffId, colours::well);
    addAndMakeVisible (learn);

    const char* ids[]   = { "match", "low", "mids", "clank", "squash", "grind", "output", "duck", "release" };
    const char* names[] = { "Tone match", "Low", "Mids", "Clank", "Squash", "Grind", "Output", "Duck", "Release" };
    for (int i = 0; i < kKnobs; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        addAndMakeVisible (k);
        k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
        attachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, ids[i], k));
        k.setTextValueSuffix (juce::String (" ") + p.apvts.getParameter (ids[i])->getLabel());
        k.updateText();
        labels[(size_t) i].setText (names[i], juce::dontSendNotification);
        labels[(size_t) i].setJustificationType (juce::Justification::centred);
        addAndMakeVisible (labels[(size_t) i]);
    }
    addAndMakeVisible (compare);
    addAndMakeVisible (listen);
    compareAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "compare", compare);
    listenAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "listen", listen);

    setSize (900, 600);
    timerCallback();
    startTimerHz (20);
}

BassForgeEditor::~BassForgeEditor() { setLookAndFeel (nullptr); }

void BassForgeEditor::timerCallback()
{
    learn.setButtonText (processor.engine.learning
        ? "Listening " + juce::String (juce::roundToInt (processor.engine.progress * 100)) + "%"
        : juce::String ("Learn bass and kick"));
    style.setSelectedId (processor.getSettings().style + 1, juce::dontSendNotification);

    std::rotate (history.begin(), history.begin() + 1, history.end());
    history.back() = processor.engine.duckMeter.exchange (0.0f);
    ticksSinceKey = processor.engine.keyMeter.exchange (0.0f) > 0.001f ? 0 : juce::jmin (1000, ticksSinceKey + 1);
    repaint();
}

void BassForgeEditor::drawCurve (juce::Graphics& g, juce::Rectangle<float> area, const bf::EqDesign& design, double sr)
{
    using namespace colours;
    g.setColour (well);
    g.fillRoundedRectangle (area, 6);
    auto plot = area.reduced (10, 14);
    auto xFor = [&] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / 25.0) / std::log (400.0)); };
    auto yFor = [&] (double db) { return plot.getCentreY() - (float) juce::jlimit (-12.0, 12.0, db) / 12.0f * plot.getHeight() / 2; };

    g.setFont (12.0f);
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f })
    {
        g.setColour (lug.withAlpha (0.6f));
        g.drawVerticalLine ((int) xFor (f), plot.getY(), plot.getBottom());
        g.setColour (steel);
        g.drawText (f < 1000 ? juce::String ((int) f) : juce::String ((int) f / 1000) + "k",
                    (int) xFor (f) + 3, (int) plot.getBottom() - 12, 36, 14, juce::Justification::left);
    }
    for (int db : { -6, 0, 6 })
    {
        g.setColour (lug.withAlpha (db == 0 ? 1.0f : 0.4f));
        g.drawHorizontalLine ((int) yFor (db), plot.getX(), plot.getRight());
        g.setColour (steel);
        g.drawText (juce::String (db > 0 ? "+" : "") + juce::String (db), (int) plot.getX(), (int) yFor (db) - 13, 30, 12, juce::Justification::left);
    }

    juce::Path line;
    for (int i = 0; i <= 300; ++i)
    {
        const double f = 25.0 * std::pow (400.0, i / 300.0);
        const juce::Point<float> point (xFor (f), yFor (design.magnitudeDb (f, sr)));
        if (i == 0) line.startNewSubPath (point); else line.lineTo (point);
    }
    g.setColour (accent);
    g.strokePath (line, juce::PathStrokeType (2.5f));
}

// Scrolling view: each notch is the bass stepping back for a kick
void BassForgeEditor::drawDucking (juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace colours;
    g.setColour (shell);
    g.fillRoundedRectangle (area, 4);
    const float step = area.getWidth() / (float) history.size();
    g.setColour (accent);
    for (size_t i = 0; i < history.size(); ++i)
        g.fillRect (area.getX() + step * (float) i, area.getY(), step - 1,
                    area.getHeight() * juce::jlimit (0.0f, 1.0f, history[i] / 18.0f));
    g.setColour (steel);
    g.setFont (12.0f);
    g.drawText (juce::String (history.back(), 1) + " dB ducked", area.reduced (6, 2), juce::Justification::bottomRight);
}

juce::StringArray BassForgeEditor::describe (const bf::Analysis& a, const bf::EqDesign& d) const
{
    if (! a.valid)
        return { "Set up the sidechain below,", "loop your loudest section", "with bass and drums playing,",
                 "then press Learn and hit play." };

    juce::StringArray lines;
    const float gain = juce::jlimit (-24.0f, 30.0f, -6.0f - a.peakDb);
    lines.add ("Input " + juce::String (gain >= 0 ? "raised " : "lowered ") + juce::String (std::abs (gain), 1) + " dB");

    std::array<int, bf::kBands> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    std::sort (order.begin(), order.end(), [&d] (int x, int y) { return std::abs (d.moves[(size_t) x]) > std::abs (d.moves[(size_t) y]); });
    const char* what[] = { "sub", "weight", "body", "low mids", "mids", "attack", "clank", "string noise" };
    for (int i = 0; i < 3; ++i)
    {
        const int b = order[(size_t) i];
        const float db = d.moves[(size_t) b];
        if (std::abs (db) >= 0.5f)
            lines.add (juce::String (db > 0 ? "Boosted " : "Cut ") + what[b] + " " + juce::String (std::abs (db), 1) + " dB");
    }
    lines.add ("Low notes vary by " + juce::String (a.spreadDb, 1) + " dB");
    return lines;
}

void BassForgeEditor::paint (juce::Graphics& g)
{
    using namespace colours;
    g.fillAll (shell);
    g.setColour (head);
    g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
    g.drawText ("BassForge", 20, 12, 220, 34, juce::Justification::left);

    const auto profile = processor.getProfile();
    const double sr = processor.getSampleRate() > 0 ? processor.getSampleRate() : 48000.0;
    const auto design = bf::designEq (profile, processor.getSettings(), sr);
    drawCurve (g, { 20, 60, 610, 220 }, design, sr);

    g.setColour (head);
    g.setFont (14.0f);
    int y = 116;
    for (auto& text : describe (profile, design))
    {
        g.drawText (text, 646, y, 240, 18, juce::Justification::left);
        y += 20;
    }
    g.setColour (steel);
    g.drawText ("Compression " + juce::String (processor.engine.compMeter.load(), 1) + " dB", 646, 262, 240, 18, juce::Justification::left);

    // sidechain panel
    g.setColour (well);
    g.fillRoundedRectangle (20, 292, 860, 140, 6);
    g.setColour (head);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawText ("Kick sidechain", 34, 302, 220, 22, juce::Justification::left);

    const bool connected = ticksSinceKey < 40;
    juce::String status = "No drum signal yet. Send your kick or drum bus to this plugin's sidechain and press play.";
    if (connected)
        status = profile.kickHz > 0 ? "Drums connected. Kick found at " + juce::String (juce::roundToInt (profile.kickHz)) + " Hz."
                                    : juce::String ("Drums connected. Press Learn to find your kick.");
    g.setFont (13.0f);
    g.setColour (connected ? accent : head);
    g.drawFittedText (status, 472, 298, 394, 34, juce::Justification::centredLeft, 2);
    drawDucking (g, { 472, 336, 394, 84 });
}

void BassForgeEditor::resized()
{
    style.setBounds (646, 16, 234, 28);
    learn.setBounds (646, 60, 234, 44);
    duckMode.setBounds (34, 334, 230, 28);
    listen.setBounds (30, 372, 220, 24);
    for (int i = 0; i < 7; ++i)
    {
        const int x = 20 + i * 123;
        labels[(size_t) i].setBounds (x, 442, 120, 20);
        knobs[(size_t) i].setBounds (x, 462, 120, 96);
    }
    for (int i = 7; i < kKnobs; ++i)
    {
        const int x = 280 + (i - 7) * 92;
        labels[(size_t) i].setBounds (x, 298, 90, 20);
        knobs[(size_t) i].setBounds (x, 320, 90, 102);
    }
    compare.setBounds (20, 566, 340, 24);
}
