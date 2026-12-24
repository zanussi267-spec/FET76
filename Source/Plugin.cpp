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
    add ("in", "Input", 0, 48, 18);
    add ("out", "Output", -24, 24, 0);
    add ("att", "Attack", 1, 7, 3);
    add ("rel", "Release", 1, 7, 5);
    add ("hpf", "Post HPF", 19, 60, 19);   // 19 = выключен
    p.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "ratio", 1 }, "Ratio",
           juce::StringArray { "4:1", "8:1", "12:1", "20:1", "All" }, 0));
    return p;
}

struct Proc : juce::AudioProcessor
{
    APVTS state { *this, nullptr, "state", layout() };
    Fet76 dsp;
    std::atomic<float> meter { 0 };

    Proc() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                              .withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    float get (const char* id) { return state.getRawParameterValue (id)->load(); }
    void update()
    {
        dsp.inDb = get ("in"); dsp.outDb = get ("out"); dsp.attack = get ("att");
        dsp.release = get ("rel"); dsp.hpfHz = get ("hpf"); dsp.ratioIdx = (int) get ("ratio");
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
        dsp.process (b.getWritePointer (0), b.getNumChannels() > 1 ? b.getWritePointer (1) : nullptr,
                     b.getNumSamples());
        meter = (float) dsp.gr;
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

struct Editor : juce::AudioProcessorEditor, juce::Timer
{
    Proc& p;
    juce::Slider knob[5];
    juce::Label label[5];
    juce::ComboBox ratio;
    std::unique_ptr<APVTS::SliderAttachment> att[5];
    std::unique_ptr<APVTS::ComboBoxAttachment> ratioAtt;
    float shown = 0;

    Editor (Proc& pr) : AudioProcessorEditor (pr), p (pr)
    {
        const char* ids[] { "in", "out", "att", "rel", "hpf" };
        const char* names[] { "INPUT", "OUTPUT", "ATTACK", "RELEASE", "POST HPF" };
        for (int i = 0; i < 5; ++i)
        {
            knob[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            knob[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
            addAndMakeVisible (knob[i]);
            label[i].setText (names[i], juce::dontSendNotification);
            label[i].setJustificationType (juce::Justification::centred);
            addAndMakeVisible (label[i]);
            att[i] = std::make_unique<APVTS::SliderAttachment> (p.state, ids[i], knob[i]);
        }
        knob[4].textFromValueFunction = [] (double v)
        { return v < 20 ? juce::String ("OFF") : juce::String (juce::roundToInt (v)) + " Hz"; };
        knob[4].updateText();
        ratio.addItemList ({ "4:1", "8:1", "12:1", "20:1", "All" }, 1);
        addAndMakeVisible (ratio);
        ratioAtt = std::make_unique<APVTS::ComboBoxAttachment> (p.state, "ratio", ratio);
        setSize (620, 230);
        startTimerHz (30);
    }
    void timerCallback() override { shown += 0.4f * (p.meter.load() - shown); repaint(); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff222325));
        g.setColour (juce::Colours::white);
        g.drawText ("FET76", 16, 10, 100, 24, juce::Justification::left);
        g.drawText ("GR " + juce::String (shown, 1) + " dB", 140, 188, 100, 20, juce::Justification::left);
        g.setColour (juce::Colours::black);  g.fillRect (245, 192, 355, 12);
        g.setColour (juce::Colours::orange); g.fillRect (245.0f, 192.0f, 355.0f * juce::jmin (1.0f, shown / 30), 12.0f);
    }
    void resized() override
    {
        for (int i = 0; i < 5; ++i)
        {
            label[i].setBounds (10 + i * 120, 40, 120, 20);
            knob[i].setBounds (10 + i * 120, 62, 120, 110);
        }
        ratio.setBounds (16, 186, 100, 24);
    }
};

juce::AudioProcessorEditor* Proc::createEditor() { return new Editor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
