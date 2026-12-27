#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <cmath>

static const char* KN[] = {"Range","Rate","Depth","FM","PM","Humanize","Space","Volume"};
static const char* CH[] = {"Type","Style","Tone","Direction","Bars"};
static const juce::StringArray OPT[] = {{"Riser","Sweep"}, {"Clean","Glitch","Automated","Gated","LFO","Laser","Mechanical"},
    {"Air","Tone","Hybrid"}, {"Up","Down"}, {"1 bar","4 bars","8 bars","16 bars"}};
static const float TONEDEF[3][8] = {{.55f,.4f,.2f,0,0,.1f,.25f,.85f},{.65f,.6f,.45f,.25f,.1f,.2f,.2f,.85f},{.75f,.5f,.6f,.1f,.35f,.35f,.45f,.85f}};
using APVTS = juce::AudioProcessorValueTreeState;

struct Params { int cat, style, tone, down, bars, seed; float k[8]; double bpm, sr; };

static juce::AudioBuffer<float> renderSweep(const Params& s) {
    const double beat = s.sr * 60 / s.bpm; const int bars[] = {1,4,8,16};
    const int len = (int)(beat * 4 * bars[s.bars]), d = (int)(beat * .75), step = juce::jmax(1, (int)(beat / 4));
    juce::AudioBuffer<float> out(2, len);
    juce::Random rng(s.seed * 7919 + 1);
    const float rg = s.k[0], rate = s.k[1], dp = s.k[2], fm = s.k[3], pm = s.k[4], hu = s.k[5], sp = s.k[6], vol = s.k[7];
    const float cycles[] = {.5f,1,2,4,8,16}; const float cyc = cycles[juce::roundToInt(rate * 5)];
    const float twoPi = juce::MathConstants<float>::twoPi;
    double ph = 0, mph = 0; float drift = 0, goal = 0, z[2][2] = {}, hold = 0, jump = 1; bool glitch = false;
    const double ramp = juce::jmin(len / 2.0, s.sr * .01);
    for (int i = 0; i < len; ++i) {
        const double t = i / (double)len, b = i / beat;
        if (i % 2048 == 0) goal = (rng.nextFloat() - .5f) * hu * .2f;
        drift += (goal - drift) * .0005f;
        if (i % step == 0) {
            glitch = s.style == 1 && rng.nextFloat() < .2f + dp * .3f;
            const float j[] = {.5f, 2, 3};
            jump = s.style == 1 && rng.nextFloat() < .35f ? j[rng.nextInt(3)] : 1;
        }
        double x = s.down ? 1 - t : t;
        if (s.style == 2) { const double n = bars[s.bars] * 8, q = x * n; x = (std::floor(q) + juce::jmin(1.0, std::fmod(q, 1.0) * 5)) / n; }
        x = juce::jlimit(0.0, 1.0, x + drift);
        const float lfo = std::sin(twoPi * (float)std::fmod(b * cyc, 1.0));
        const double oct = x * (2 + rg * 4) + (s.style == 4 ? lfo * (.3 + dp * 1.5) : lfo * dp * .3);
        double f = 55 * std::pow(2.0, oct) * jump;
        if (s.style == 5) f *= 1 + 7 * std::exp(-std::fmod(b * cyc, 1.0) * 9);
        if (s.style == 6) f *= .5;
        mph += f * 2 / s.sr; ph += f / s.sr;
        const double p = ph + std::sin(twoPi * mph / 4) * pm * .6 + std::sin(twoPi * mph) * fm * .9;
        const double frac = p - std::floor(p);
        const float tone = s.style == 5 ? (float)std::sin(twoPi * frac)
                         : s.style == 6 ? (frac < .5 ? .6f : -.6f) * (float)std::sin(twoPi * p * 1.41)
                         : (float)(2 * frac - 1);
        const double cut = juce::jmin(s.sr / 7, 200 * std::pow(2.0, oct));
        const float g = (float)(2 * std::sin(juce::MathConstants<double>::pi * cut / s.sr));
        const float mixes[] = {.08f, .85f, .45f}; const float mix = mixes[s.tone];
        float o[2];
        for (int c = 0; c < 2; ++c) {
            z[c][0] += g * z[c][1];
            const float hi = rng.nextFloat() * 2 - 1 - z[c][0] - .45f * z[c][1];
            z[c][1] += g * hi;
            o[c] = z[c][1] * (1 - mix) * .7f + tone * mix * .5f;
        }
        double a = s.cat == 0 ? .04 + .96 * std::pow(s.down ? 1 - t : t, 1.7)
                              : std::pow(std::sin(juce::MathConstants<double>::pi * juce::jmin(1.0, t * .94 + .03)), .7);
        if (s.style == 3) {
            const double q = std::fmod(b * juce::jmax(2.0f, cyc), 1.0);
            a *= juce::jmin(1.0, q * 30) * juce::jlimit(0.0, 1.0, (.55 - q) * 30) * (.4 + dp * .6) + (1 - dp) * .6;
        }
        if (s.style == 6) a *= .55 + .45 * std::exp(-std::fmod(b * (x > .5 ? 4 : 2), 1.0) * 7);
        if (glitch) {
            if (i % 64 == 0) hold = o[0];
            o[0] = o[1] = ((int)(i / (beat / 32)) % 2) ? hold : 0.0f;
        }
        a *= juce::jmin(1.0, i / ramp, (len - i) / ramp);
        for (int c = 0; c < 2; ++c) {
            float v = o[c] * (float)a;
            if (i >= d) v += out.getSample(1 - c, i - d) * sp * .5f;
            out.setSample(c, i, v);
        }
    }
    const float m = out.getMagnitude(0, len);
    out.applyGain(vol * .95f / (m > 0 ? m : 1));
    return out;
}

class Proc : public juce::AudioProcessor, private juce::Timer {
public:
    APVTS state;
    std::atomic<int> seed{1};
    std::atomic<bool> audition{false}, halt{false};
    std::atomic<float> progress{0};
    juce::AudioBuffer<float> sound; // written on the message thread under lock
    juce::SpinLock lock;

    static APVTS::ParameterLayout layout() {
        APVTS::ParameterLayout l;
        for (int i = 0; i < 5; ++i) l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{CH[i], 1}, CH[i], OPT[i], i == 4 ? 1 : 0));
        for (int i = 0; i < 8; ++i) l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{KN[i], 1}, KN[i], 0.0f, 1.0f, TONEDEF[0][i]));
        return l;
    }
    Proc() : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)), state(*this, nullptr, "RiserPrism", layout()) { startTimerHz(10); }
    ~Proc() override { stopTimer(); }

    Params current() const {
        Params p{};
        int* c[] = {&p.cat, &p.style, &p.tone, &p.down, &p.bars};
        for (int i = 0; i < 5; ++i) *c[i] = (int)state.getRawParameterValue(CH[i])->load();
        for (int i = 0; i < 8; ++i) p.k[i] = state.getRawParameterValue(KN[i])->load();
        p.seed = seed; p.bpm = bpm; p.sr = sr; return p;
    }
    void rebuild() {
        const Params p = current();
        juce::String key; key << p.cat << p.style << p.tone << p.down << p.bars << "/" << p.seed << "/" << p.bpm << "/" << p.sr;
        for (float v : p.k) key << "," << v;
        if (key == last) return;
        auto fresh = renderSweep(p);
        { const juce::SpinLock::ScopedLockType sl(lock); std::swap(sound, fresh); }
        last = key;
    }
    void set(const char* id, float v) { auto* p = state.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(v)); }
    void mutate() {
        juce::Random r; seed = 1 + r.nextInt(99999);
        set("Style", (float)r.nextInt(7)); set("Tone", (float)r.nextInt(3));
        for (int i = 0; i < 7; ++i) set(KN[i], r.nextFloat());
        rebuild(); audition = true;
    }

    void prepareToPlay(double rate, int) override { sr = rate; pos = -1; rebuild(); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals nd; out.clear();
        if (auto* ph = getPlayHead()) if (auto info = ph->getPosition()) if (auto b = info->getBpm()) bpm = *b;
        if (audition.exchange(false)) { pos = 0; note = -1; }
        if (halt.exchange(false)) pos = -1;
        const juce::SpinLock::ScopedTryLockType sl(lock);
        if (!sl.isLocked()) return;
        auto ev = midi.begin();
        for (int i = 0; i < out.getNumSamples(); ++i) {
            while (ev != midi.end() && (*ev).samplePosition <= i) {
                const auto m = (*ev).getMessage();
                if (m.isNoteOn()) { pos = 0; note = m.getNoteNumber(); gain = 1; fading = false; }
                else if (m.isNoteOff() && m.getNoteNumber() == note) fading = true;
                ++ev;
            }
            if (pos < 0 || pos >= sound.getNumSamples()) continue;
            if (fading) { gain *= .998f; if (gain < .001f) { pos = -1; fading = false; gain = 1; continue; } }
            for (int c = 0; c < 2; ++c) out.setSample(c, i, sound.getSample(c, pos) * gain);
            ++pos;
        }
        progress = pos >= 0 && sound.getNumSamples() > 0 ? juce::jmin(1.0f, pos / (float)sound.getNumSamples()) : 0.0f;
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Riser Prism"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& m) override {
        auto t = state.copyState(); t.setProperty("seed", seed.load(), nullptr);
        if (auto x = t.createXml()) copyXmlToBinary(*x, m);
    }
    void setStateInformation(const void* data, int size) override {
        if (auto x = getXmlFromBinary(data, size)) { auto t = juce::ValueTree::fromXml(*x); seed = (int)t.getProperty("seed", 1); state.replaceState(t); }
    }
private:
    void timerCallback() override { rebuild(); }
    std::atomic<double> bpm{128}; double sr = 44100; juce::String last;
    int pos = -1, note = -1; float gain = 1; bool fading = false;
};

// wedge-shaped controls instead of round knobs
struct Wedge : juce::LookAndFeel_V4 {
    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float, float, juce::Slider::SliderStyle, juce::Slider&) override {
        juce::Path p; p.addTriangle((float)x, (float)(y + h - 3), (float)(x + w), (float)y, (float)(x + w), (float)(y + h));
        g.setColour(juce::Colour(0xffe8e9ef)); g.fillPath(p);
        g.saveState(); g.reduceClipRegion(x, y, juce::jmax(0, (int)sliderPos - x), h);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3b2cff), (float)x, 0, juce::Colour(0xff00b8d9), (float)(x + w), 0, false));
        g.fillPath(p); g.restoreState();
    }
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit Editor(Proc& pr) : AudioProcessorEditor(pr), p(pr) {
        const juce::Colour ink(0xff15161c);
        look.setColour(juce::ComboBox::backgroundColourId, juce::Colours::white);
        look.setColour(juce::ComboBox::textColourId, ink);
        look.setColour(juce::ComboBox::arrowColourId, ink);
        look.setColour(juce::PopupMenu::backgroundColourId, juce::Colours::white);
        look.setColour(juce::PopupMenu::textColourId, ink);
        look.setColour(juce::Label::textColourId, ink);
        look.setColour(juce::TextButton::buttonColourId, juce::Colours::white);
        look.setColour(juce::TextButton::textColourOffId, ink);
        look.setColour(juce::ComboBox::outlineColourId, ink);
        setLookAndFeel(&look);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 21; ++i)
            presets.addItem(OPT[1][i / 3] + " " + OPT[2][i % 3].toLowerCase() + (c ? " sweep" : " riser"), c * 21 + i + 1);
        presets.setTextWhenNothingSelected("Choose a preset");
        presets.onChange = [this] {
            const int i = presets.getSelectedId() - 1, n = i % 21;
            p.seed = n + 1; p.set("Type", (float)(i / 21)); p.set("Style", (float)(n / 3)); p.set("Tone", (float)(n % 3));
            for (int k = 0; k < 8; ++k) p.set(KN[k], TONEDEF[n % 3][k]);
        };
        addAndMakeVisible(presets);
        for (int i = 0; i < 5; ++i) {
            combo[i].addItemList(OPT[i], 1); addAndMakeVisible(combo[i]);
            comboAtt[i] = std::make_unique<APVTS::ComboBoxAttachment>(p.state, CH[i], combo[i]);
        }
        for (int i = 0; i < 8; ++i) {
            knob[i].setSliderStyle(juce::Slider::LinearHorizontal); knob[i].setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            name[i].setText(KN[i], juce::dontSendNotification); addAndMakeVisible(knob[i]); addAndMakeVisible(name[i]);
            att[i] = std::make_unique<APVTS::SliderAttachment>(p.state, KN[i], knob[i]);
        }
        play.setButtonText("Play"); stop.setButtonText("Stop"); save.setButtonText("Save WAV"); red.setButtonText("MUTATE");
        red.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff8a0303));
        red.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        for (auto* b : {&play, &stop, &save, &red}) addAndMakeVisible(*b);
        play.onClick = [this] { p.rebuild(); p.audition = true; };
        stop.onClick = [this] { p.halt = true; };
        red.onClick = [this] { p.mutate(); presets.setSelectedId(0, juce::dontSendNotification); };
        save.onClick = [this] { saveWav(); };
        setSize(720, 620); startTimerHz(30);
    }
    ~Editor() override { setLookAndFeel(nullptr); }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::white);
        g.setColour(juce::Colour(0xff15161c)); g.setFont(juce::Font(juce::FontOptions(32.0f, juce::Font::bold)));
        g.drawText("Riser Prism", 20, 10, 300, 40, juce::Justification::left);
        g.setColour(juce::Colour(0xff3b2cff));
        {
            const int n = p.sound.getNumSamples() / 340;
            if (n > 0) for (int x = 0; x < 340; ++x) {
                const float m = p.sound.getMagnitude(0, x * n, n);
                g.fillRect(20.0f + x * 2, 190 - m * 55, 1.3f, m * 110 + 1);
            }
        }
        g.setColour(juce::Colour(0xff8a0303)); g.fillRect(20.0f + p.progress * 678, 132.0f, 2.0f, 116.0f);
    }
    void resized() override {
        presets.setBounds(340, 16, 360, 30);
        for (int i = 0; i < 5; ++i) combo[i].setBounds(20 + i * 137, 66, 132, 30);
        play.setBounds(20, 262, 100, 32); stop.setBounds(128, 262, 100, 32); save.setBounds(236, 262, 120, 32);
        for (int i = 0; i < 8; ++i) { const int x = 20 + (i % 2) * 350, y = 310 + (i / 2) * 56; name[i].setBounds(x, y, 200, 18); knob[i].setBounds(x, y + 18, 330, 34); }
        red.setBounds(20, 545, 680, 56);
    }
private:
    void timerCallback() override { repaint(0, 130, getWidth(), 120); }
    void saveWav() {
        p.rebuild();
        chooser = std::make_unique<juce::FileChooser>("Save sweep", juce::File(), "*.wav");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [this](const juce::FileChooser& fc) {
                auto f = fc.getResult(); if (f == juce::File()) return;
                const auto params = p.current(); const auto audio = renderSweep(params);
                f.deleteFile(); auto os = f.createOutputStream(); if (os == nullptr) return;
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), params.sr, 2, 24, {}, 0));
                if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()); }
            });
    }
    Proc& p; Wedge look;
    juce::ComboBox presets, combo[5]; juce::Slider knob[8]; juce::Label name[8]; juce::TextButton play, stop, save, red;
    std::unique_ptr<APVTS::ComboBoxAttachment> comboAtt[5];
    std::unique_ptr<APVTS::SliderAttachment> att[8];
    std::unique_ptr<juce::FileChooser> chooser;
};

juce::AudioProcessorEditor* Proc::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
