#include <juce_audio_utils/juce_audio_utils.h>
#include "Dsp.h"
using APVTS = juce::AudioProcessorValueTreeState;

static APVTS::ParameterLayout layout()
{
    APVTS::ParameterLayout p;
    auto add = [&] (const char* id, const char* name, float lo, float hi, float def)
    {
        p.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
               juce::NormalisableRange<float> (lo, hi, 0.1f), def));
    };
    add ("in2", "Input", -60, 0, -30);      // -60 = тишина, 0 = максимум
    add ("out2", "Output", -60, 0, -24);
    add ("att", "Attack", 1, 7, 3);
    add ("rel", "Release", 1, 7, 5);
    add ("hpf", "Post HPF", 19, 60, 19);   // 19 = выключен
    p.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "ratio", 1 }, "Ratio",
           juce::StringArray { "4:1", "8:1", "12:1", "20:1", "All" }, 0));
    p.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "warm", 1 }, "Warm", false));
    return p;
}

struct Proc : juce::AudioProcessor
{
    APVTS state { *this, nullptr, "state", layout() };
    Fet76 dsp;
    std::atomic<float> meter { 0 }, inPeak { 0 }, outPeak { 0 };

    Proc() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                              .withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    float get (const char* id) { return state.getRawParameterValue (id)->load(); }
    void update()
    {
        auto db = [] (float v, float top) { return v <= -60 ? -200.0f : v + top; };
        dsp.inDb = db (get ("in2"), 48); dsp.outDb = db (get ("out2"), 24); dsp.attack = get ("att");
        dsp.release = get ("rel"); dsp.hpfHz = get ("hpf"); dsp.ratioIdx = (int) get ("ratio");
        dsp.warm = get ("warm") > 0.5f;
    }
    void prepareToPlay (double sr, int) override { update(); dsp.prepare (sr); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet()
            && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
    }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        update();
        inPeak = juce::jmax (inPeak.load(),   // уровень после ручки Input
                             b.getMagnitude (0, b.getNumSamples()) * juce::Decibels::decibelsToGain (dsp.inDb));
        dsp.process (b.getWritePointer (0), b.getNumChannels() > 1 ? b.getWritePointer (1) : nullptr,
                     b.getNumSamples());
        meter = (float) dsp.gr;
        outPeak = juce::jmax (outPeak.load(), b.getMagnitude (0, b.getNumSamples()));
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FET76"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override
    {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary (*xml, m);
    }
    void setStateInformation (const void* d, int n) override
    {
        if (auto xml = getXmlFromBinary (d, n)) state.replaceState (juce::ValueTree::fromXml (*xml));
    }
};

const juce::Colour cream (0xffeadfc4), amber (0xffffa436), dark (0xff17181b);

struct Look : juce::LookAndFeel_V4
{
    Look()
    {
        setColour (juce::Slider::textBoxTextColourId, amber);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::textColourOffId, cream);
        setColour (juce::TextButton::textColourOnId, dark);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider&) override
    {
        const auto c = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
        const float r = juce::jmin (w, h) * 0.5f - 9, angle = start + pos * (end - start);
        for (int i = 0; i <= 10; ++i)   // риски вокруг ручки
        {
            const float a = start + (end - start) * i / 10.0f;
            g.setColour (cream.withAlpha (0.6f));
            g.drawLine ({ c.getPointOnCircumference (r + 3, a), c.getPointOnCircumference (r + 8, a) }, 1.3f);
        }
        auto circle = [&] (float rad) { return juce::Rectangle<float> (rad * 2, rad * 2).withCentre (c); };
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (circle (r).translated (0, 4));
        g.setGradientFill ({ juce::Colour (0xff4a4c52), c.x, c.y - r, juce::Colour (0xff0d0e10), c.x, c.y + r, false });
        g.fillEllipse (circle (r));
        g.setGradientFill ({ juce::Colour (0xffe8eaec), c.x - r * 0.5f, c.y - r * 0.6f,
                             juce::Colour (0xff74777d), c.x + r * 0.5f, c.y + r * 0.6f, false });
        g.fillEllipse (circle (r * 0.7f));
        g.setColour (dark);
        g.drawLine ({ c.getPointOnCircumference (r * 0.2f, angle), c.getPointOnCircumference (r * 0.68f, angle) }, 3.5f);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool) override
    {
        auto a = b.getLocalBounds().toFloat().reduced (1.5f);
        auto col = b.getToggleState() ? amber : juce::Colour (0xff34363c);
        g.setColour (over ? col.brighter (0.15f) : col);
        g.fillRoundedRectangle (a, 4);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (a, 4, 1.5f);
    }
};

// Тумблер: вверх = DEFAULT, вниз = WARM
struct WarmSwitch : juce::Button
{
    WarmSwitch() : juce::Button ("Warm") { setClickingTogglesState (true); }
    void paintButton (juce::Graphics& g, bool, bool) override
    {
        const bool on = getToggleState();
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (4, 2, 20, 48, 10);
        g.setColour (on ? amber : juce::Colour (0xffc9ccd1));
        g.fillEllipse (2, on ? 26.0f : 2.0f, 24, 24);
        g.setColour (dark);
        g.fillEllipse (10, on ? 34.0f : 10.0f, 8, 8);
    }
};

struct Editor : juce::AudioProcessorEditor, juce::Timer
{
    Look look;
    Proc& p;
    juce::Slider knob[5];
    std::unique_ptr<APVTS::SliderAttachment> att[5];
    juce::TextButton button[5];
    WarmSwitch warmSwitch;
    std::unique_ptr<APVTS::ButtonAttachment> warmAtt;
    std::unique_ptr<juce::ParameterAttachment> ratioAtt;
    float shown = 0, inDbShown = -60, outDbShown = -60;

    Editor (Proc& pr) : AudioProcessorEditor (pr), p (pr)
    {
        const char* ids[] { "in2", "out2", "att", "rel", "hpf" };
        for (int i = 0; i < 5; ++i)
        {
            knob[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knob[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
            addAndMakeVisible (knob[i]);
            att[i] = std::make_unique<APVTS::SliderAttachment> (p.state, ids[i], knob[i]);
        }
        for (int i = 0; i < 2; ++i)
            knob[i].textFromValueFunction = [] (double v)
            { return v <= -60 ? "-" + juce::String::fromUTF8 ("\xe2\x88\x9e") : juce::String (v, 1); };
        knob[4].textFromValueFunction = [] (double v)
        { return v < 20 ? juce::String ("OFF") : juce::String (juce::roundToInt (v)) + " Hz"; };

        ratioAtt = std::make_unique<juce::ParameterAttachment> (*p.state.getParameter ("ratio"),
            [this] (float v) { button[juce::roundToInt (v)].setToggleState (true, juce::dontSendNotification); });
        const char* names[] { "4", "8", "12", "20", "ALL" };
        for (int i = 0; i < 5; ++i)
        {
            button[i].setButtonText (names[i]);
            button[i].setRadioGroupId (1);
            button[i].setClickingTogglesState (true);
            button[i].onClick = [this, i] { if (button[i].getToggleState()) ratioAtt->setValueAsCompleteGesture ((float) i); };
            addAndMakeVisible (button[i]);
        }
        ratioAtt->sendInitialUpdate();
        addAndMakeVisible (warmSwitch);
        warmAtt = std::make_unique<APVTS::ButtonAttachment> (p.state, "warm", warmSwitch);
        setLookAndFeel (&look);
        for (auto& k : knob) k.updateText();
        setSize (860, 340);
        startTimerHz (30);
    }
    ~Editor() override { setLookAndFeel (nullptr); }
    void timerCallback() override
    {
        shown += 0.35f * (p.meter.load() - shown);
        auto fall = [] (float& v, std::atomic<float>& peak)   // быстрый подъём, плавный спад
        { v = juce::jmax (v - 1.2f, juce::Decibels::gainToDecibels (peak.exchange (0), -60.0f)); };
        fall (inDbShown, p.inPeak);
        fall (outDbShown, p.outPeak);
        repaint();
    }
    void level (juce::Graphics& g, int x, const char* name, float db, float lo, float warm, float hot)
    {
        text (g, name, x - 12, 32, 48, 12, cream);
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle ((float) x, 56.0f, 24.0f, 244.0f, 4);
        for (int i = 0; i < 40; ++i)   // 40 сегментов по 1.2 дБ
        {
            const float at = lo + i * 1.2f;
            auto col = at >= hot ? juce::Colour (0xffe0392b) : at >= warm ? amber : juce::Colour (0xff5fd068);
            g.setColour (db > at ? col : col.withAlpha (0.12f));
            g.fillRect (x + 4, 292 - i * 6, 16, 4);
        }
        text (g, db <= -59 ? juce::String ("-inf") : juce::String (juce::roundToInt (db)), x - 12, 304, 48, 12, amber);
    }

    void text (juce::Graphics& g, const juce::String& s, int x, int y, int w, float size, juce::Colour col)
    {
        g.setColour (col);
        g.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
        g.drawText (s, x, y, w, 22, juce::Justification::centred);
    }
    void paint (juce::Graphics& g) override
    {
        g.setGradientFill ({ juce::Colour (0xff2e3035), 0, 0, dark, 0, 340, false });
        g.fillAll();
        for (int y = 0; y < 340; y += 3)   // шлифованный металл
        {
            g.setColour (juce::Colours::white.withAlpha (0.025f));
            g.drawHorizontalLine (y, 0, 860);
        }
        for (auto s : { juce::Point<float> (10, 10), { 840, 10 }, { 10, 320 }, { 840, 320 } })
        {
            g.setColour (juce::Colour (0xff8b8e94));
            g.fillEllipse (s.x, s.y, 10, 10);
            g.setColour (dark);
            g.drawLine (s.x + 2, s.y + 8, s.x + 8, s.y + 2, 1.5f);
        }
        level (g, 18, "IN", inDbShown, -36, -18, 0);     // жёлтый = выше порога
        level (g, 818, "OUT", outDbShown, -48, -12, -3);
        g.setOrigin (50, 0);   // середина панели
        text (g, "FET76", 40, 45, 190, 36, cream);
        text (g, "LIMITING AMPLIFIER", 40, 80, 190, 12, amber);

        // стрелочный индикатор подавления
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (270, 14, 220, 130, 10);
        g.setGradientFill ({ juce::Colour (0xfffff0c4), 380, 30, juce::Colour (0xffe0b566), 380, 140, false });
        g.fillRoundedRectangle (277, 21, 206, 116, 6);
        const juce::Point<float> c (380, 134);
        auto angle = [] (float db) { return -0.8f + 1.6f * (juce::jlimit (-20.0f, 3.0f, db) + 20.0f) / 23.0f; };
        for (int db : { -20, -15, -10, -5, 0, 3 })
        {
            const float a = angle ((float) db);
            g.setColour (dark);
            g.drawLine ({ c.getPointOnCircumference (80, a), c.getPointOnCircumference (89, a) }, 1.5f);
            auto t = c.getPointOnCircumference (99, a);
            text (g, (db > 0 ? "+" : "") + juce::String (db), (int) t.x - 15, (int) t.y - 11, 30, 11, dark);
        }
        text (g, "GR  dB", 330, 82, 100, 13, dark);
        g.setColour (juce::Colour (0xffb0261c));
        g.drawLine ({ c, c.getPointOnCircumference (88, angle (-shown)) }, 2.0f);
        g.setColour (dark);
        g.fillEllipse (373, 126, 14, 11);

        text (g, "DEFAULT", 210, 30, 60, 11, cream);
        text (g, "WARM", 210, 108, 60, 11, amber);
        text (g, "RATIO", 530, 40, 190, 13, cream);
        const char* names[] { "INPUT", "OUTPUT", "ATTACK", "RELEASE", "POST HPF" };
        for (int i = 0; i < 5; ++i)
            text (g, names[i], 20 + i * 144, 158, 144, 14, cream);
    }
    void resized() override
    {
        warmSwitch.setBounds (276, 54, 28, 52);
        for (int i = 0; i < 5; ++i)
        {
            knob[i].setBounds (70 + i * 144, 182, 144, 135);
            button[i].setBounds (580 + i * 38, 66, 38, 32);
        }
    }
};

juce::AudioProcessorEditor* Proc::createEditor() { return new Editor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
