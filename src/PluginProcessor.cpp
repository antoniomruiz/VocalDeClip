#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DeclipEngine.h"
#include <atomic>
#include <memory>

class VocalProcessor final : public juce::AudioProcessor {
public:
    using APVTS = juce::AudioProcessorValueTreeState;
    VocalProcessor()
        : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          params(*this, nullptr, "VOCALDECLIP", makeParams()) {}

    static APVTS::ParameterLayout makeParams() {
        APVTS::ParameterLayout p;
        p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"auto",1}, "Auto Detect", true));
        p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"threshold",1}, "Threshold",
            juce::NormalisableRange<float>(-30, 0, 0.1f), -1.0f));
        p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"recovery",1}, "Recovery",
            juce::NormalisableRange<float>(0, 100, 1), 100));
        p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"output",1}, "Output",
            juce::NormalisableRange<float>(-24, 0, 0.1f), -6.0f));
        p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"quality",1}, "High Quality", true));
        p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"compare",1}, "Compare Original", false));
        p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"delta",1}, "Delta", false));
        return p;
    }
    const juce::String getName() const override { return "Vocal DeClip"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        const auto out = layout.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) &&
               layout.getMainInputChannelSet() == out;
    }
    void prepareToPlay(double sampleRate, int) override {
        engine.prepare(sampleRate);
        setLatencySamples(engine.latency());
    }
    void releaseResources() override { engine.reset(); }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { process(b,m,false); }
    void processBlockBypassed(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { process(b,m,true); }
    void getStateInformation(juce::MemoryBlock& dest) override {
        if(auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, dest);
    }
    void setStateInformation(const void* data, int bytes) override {
        if (auto xml = getXmlFromBinary(data, bytes))
            if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
    }

    APVTS params;
    std::atomic<float> inputPeak{0}, outputPeak{0}, detectedLevel{0};
    std::atomic<int> repairedCount{0};
private:
    vocal::DeclipEngine engine;
    float val(const char* id) const { return params.getRawParameterValue(id)->load(); }
    void process(juce::AudioBuffer<float>& b, juce::MidiBuffer& m, bool bypass) {
        juce::ScopedNoDenormals noDenormals;
        m.clear();
        for (int c=getTotalNumInputChannels();c<b.getNumChannels();++c) b.clear(c,0,b.getNumSamples());
        vocal::Settings s;
        s.thresholdDb=val("threshold");
        s.recovery=val("recovery")*0.01f;
        s.outputDb=val("output");
        s.automatic=val("auto")>0.5f;
        s.highQuality=val("quality")>0.5f;
        s.compare=val("compare")>0.5f;
        s.delta=val("delta")>0.5f;
        engine.process(b.getArrayOfWritePointers(),b.getNumChannels(),b.getNumSamples(),s,bypass);
        const auto r=engine.lastReport();
        repairedCount.store(r.samples,std::memory_order_relaxed);
        detectedLevel.store(r.threshold,std::memory_order_relaxed);
        inputPeak.store(r.inputPeak,std::memory_order_relaxed);
        outputPeak.store(r.outputPeak,std::memory_order_relaxed);
    }
};

class VocalEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VocalEditor(VocalProcessor& p) : AudioProcessorEditor(p), processor(p) {
        setOpaque(true);
        setLookAndFeel(&skin);
        skin.setColour(juce::Slider::thumbColourId, accent);
        skin.setColour(juce::Slider::trackColourId, accent);
        skin.setColour(juce::Slider::backgroundColourId, juce::Colour(0xff263744));
        skin.setColour(juce::Slider::textBoxTextColourId, ink);
        skin.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff192632));
        skin.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        skin.setColour(juce::ToggleButton::textColourId, ink);
        skin.setColour(juce::ToggleButton::tickColourId, accent);
        skin.setColour(juce::ToggleButton::tickDisabledColourId, muted);
        configure(threshold,"Threshold"," dB", "Minimum plateau amplitude when Auto Detect is off.");
        configure(recovery,"Recovery"," %", "Blend reconstructed peaks with the original signal.");
        configure(output,"Output"," dB", "Leave headroom for reconstructed peaks; red meter means overload.");
        thresholdAttach=std::make_unique<SliderAttach>(p.params,"threshold",threshold);
        recoveryAttach=std::make_unique<SliderAttach>(p.params,"recovery",recovery);
        outputAttach=std::make_unique<SliderAttach>(p.params,"output",output);
        configureToggle(autoDetect,"Auto detect","Identify flat peaks automatically, even after volume reduction.");
        configureToggle(quality,"High quality","Enable two-sided prediction as well as interpolation.");
        configureToggle(compare,"Compare original","Listen to the delayed original at the same output gain.");
        configureToggle(delta,"Delta","Hear only the estimated reconstruction; compare takes precedence.");
        autoAttach=std::make_unique<ButtonAttach>(p.params,"auto",autoDetect);
        qualityAttach=std::make_unique<ButtonAttach>(p.params,"quality",quality);
        compareAttach=std::make_unique<ButtonAttach>(p.params,"compare",compare);
        deltaAttach=std::make_unique<ButtonAttach>(p.params,"delta",delta);
        setSize(600,415);
        startTimerHz(24);
    }
    ~VocalEditor() override { stopTimer(); setLookAndFeel(nullptr); }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff101b26));
        g.setColour(accent);
        g.fillRoundedRectangle(24,22,6,40,3);
        g.setColour(ink);
        g.setFont(juce::FontOptions(27.0f, juce::Font::bold));
        g.drawText("Vocal DeClip",42,16,450,34,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(12.5f));
        g.setColour(muted);
        g.drawText("Peak reconstruction  /  audio restoration",43,50,510,20,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff182838));
        g.fillRoundedRectangle(24,85,552,86,10);
        meter(g,40,115,248, "INPUT", inputDisplay);
        meter(g,312,115,248,"OUTPUT",outputDisplay);
        g.setColour(muted);
        g.setFont(juce::FontOptions(11.5f));
        const juce::String status=heldCount>0
            ? "Flat peaks detected  •  " + juce::String(toDb(heldLevel),1) + " dBFS"
            : "Listening for clipped peaks";
        g.drawText(status,40,145,520,18,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff243443));
        g.drawHorizontalLine(347,24.0f,576.0f);
        g.setColour(muted);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("Restore digital clipping before EQ or compression.",24,366,552,17,juce::Justification::centredLeft);
        g.drawText("Latency compensated by host  •  v0.1.0",24,386,552,16,juce::Justification::centredLeft);
        g.setColour(ink);
        g.setFont(juce::FontOptions(13.5f,juce::Font::bold));
        g.drawText("Threshold",24,189,175,19,juce::Justification::centredLeft);
        g.drawText("Recovery",212,189,175,19,juce::Justification::centredLeft);
        g.drawText("Output",400,189,175,19,juce::Justification::centredLeft);
    }
    void resized() override {
        threshold.setBounds(24,212,176,77); recovery.setBounds(212,212,176,77); output.setBounds(400,212,176,77);
        autoDetect.setBounds(24,302,132,34); quality.setBounds(164,302,130,34);
        compare.setBounds(308,302,161,34); delta.setBounds(480,302,96,34);
    }

private:
    VocalProcessor& processor;
    using SliderAttach=VocalProcessor::APVTS::SliderAttachment;
    using ButtonAttach=VocalProcessor::APVTS::ButtonAttachment;
    juce::LookAndFeel_V4 skin;
    juce::Slider threshold,recovery,output;
    juce::ToggleButton autoDetect,quality,compare,delta;
    std::unique_ptr<SliderAttach> thresholdAttach,recoveryAttach,outputAttach;
    std::unique_ptr<ButtonAttach> autoAttach,qualityAttach,compareAttach,deltaAttach;
    juce::TooltipWindow tips{this,500};
    const juce::Colour accent{0xff5bd7c4}, ink{0xffe6f0f3}, muted{0xff9cb0bf};
    float inputDisplay=0,outputDisplay=0,heldLevel=0;
    int heldCount=0,holdTicks=0;
    void configure(juce::Slider& sl,const juce::String& name,const juce::String& units,const juce::String& tip) {
        sl.setName(name);
        sl.setSliderStyle(juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle(juce::Slider::TextBoxBelow,false,90,25);
        sl.setTextValueSuffix(units);
        sl.setTooltip(tip);
        addAndMakeVisible(sl);
    }
    void configureToggle(juce::ToggleButton& b,const juce::String& name,const juce::String& tip) {
        b.setButtonText(name); b.setTooltip(tip); addAndMakeVisible(b);
    }
    static float toDb(float v) { return juce::Decibels::gainToDecibels(v,-60.0f); }
    void meter(juce::Graphics& g,int x,int y,int w,const juce::String& label,float peak) {
        const float db=toDb(peak);
        g.setColour(muted); g.setFont(juce::FontOptions(11.5f,juce::Font::bold));
        g.drawText(label,x,y-19,w/2,15,juce::Justification::centredLeft);
        g.drawText(juce::String(db,1)+" dBFS",x+w/2,y-19,w/2,15,juce::Justification::centredRight);
        g.setColour(juce::Colour(0xff0e1923)); g.fillRoundedRectangle(float(x),float(y),float(w),10,4);
        const float fill=std::clamp((db+60.0f)/60.0f,0.0f,1.0f)*float(w);
        g.setColour(db>=0 ? juce::Colour(0xfff46968) : accent);
        if(fill>0) g.fillRoundedRectangle(float(x),float(y),fill,10,4);
    }
    void timerCallback() override {
        inputDisplay=std::max(processor.inputPeak.load(), inputDisplay*.91f);
        outputDisplay=std::max(processor.outputPeak.load(), outputDisplay*.91f);
        const int c=processor.repairedCount.load();
        if(c>0) { heldCount=c; heldLevel=processor.detectedLevel.load(); holdTicks=24; }
        else if(holdTicks>0 && --holdTicks==0) heldCount=0;
        threshold.setEnabled(!autoDetect.getToggleState());
        repaint(24,85,552,86);
    }
};
juce::AudioProcessorEditor* VocalProcessor::createEditor() { return new VocalEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VocalProcessor(); }
