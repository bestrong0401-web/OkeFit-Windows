#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <BinaryData.h>
#include "OkeDsp.h"
#include "Demo.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <set>

using APVTS = juce::AudioProcessorValueTreeState;
static const char* const kKeys[] = { "pocket", "depth", "focus", "natural", "center", "mix", "output",
    "c0", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "c8", "c9", "c10", "c11", "c12", "c13", "comp", "power" };
static constexpr int kCap0 = 7, kComp = 7 + ok::kBands, kPower = kComp + 1;

static APVTS::ParameterLayout makeLayout() {
    APVTS::ParameterLayout p;
    auto num = [&p](const juce::String& id, const juce::String& name, float lo, float hi, float def) {
        p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float>(lo, hi), def));
    };
    num("pocket", "Pocket", 0, 10, 6); num("depth", "Depth", 0, 12, 6); num("focus", "Focus", 0, 10, 4); num("natural", "Natural", 0, 10, 6);
    num("center", "Center", 0, 10, 5); num("mix", "Mix", 0, 10, 10); num("output", "Output", 0, 10, 8);
    const ok::Settings d;
    for (int i = 0; i < ok::kBands; ++i) num("c" + juce::String(i), "Cut " + juce::String(i + 1), 0, 10, d.cap[i]);
    p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "comp", 1 }, "Compensate", true));
    p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "power", 1 }, "Power", true));
    return p;
}

class OkeProcessor : public juce::AudioProcessor {
public:
    OkeProcessor()
        : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true).withInput("Vocal Sidechain", juce::AudioChannelSet::stereo(), false)),
          params(*this, nullptr, "OKEFIT", makeLayout()) {
        for (auto* k : kKeys) raw.push_back(params.getRawParameterValue(k));
       #if DAIV_DEMO
        trial.init("OkeFit");
       #endif
    }
    void prepareToPlay(double sr, int blockSize) override { engine.prepare(sr); scratch.setSize(1, juce::jmax(1, blockSize)); voc.setSize(2, juce::jmax(1, blockSize)); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        const auto sc = l.getChannelSet(true, 1);
        if (!(sc.isDisabled() || sc == mono || sc == stereo)) return false;
        return (out == stereo && (in == stereo || in == mono)) || (in == mono && out == mono);
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples(), ins = getChannelCountOfBus(true, 0), outs = getChannelCountOfBus(false, 0);
        if (n == 0 || outs == 0) return;
#if DAIV_DEMO
 trial.tick();
 if (trial.expired.load()) { if (outs >= 2 && ins == 1) buffer.copyFrom(1, 0, buffer, 0, 0, n); return; } // demo over: audio passes through untouched
#endif
        const auto s = settings();
        const float* vl = nullptr; const float* vr = nullptr;
        const auto* bus = getBus(true, 1);
        const bool connected = bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0;
        sidechainOn.store(connected);
        if (connected) { // copy first: with a mono input the sidechain channel can share memory with the output
            auto sc = getBusBuffer(buffer, true, 1);
            if (voc.getNumSamples() < n) voc.setSize(2, n, false, false, true);
            voc.copyFrom(0, 0, sc, 0, 0, n); voc.copyFrom(1, 0, sc, sc.getNumChannels() > 1 ? 1 : 0, 0, n);
            vl = voc.getReadPointer(0); vr = voc.getReadPointer(1);
        }
        if (outs >= 2) {
            if (ins == 1) buffer.copyFrom(1, 0, buffer, 0, 0, n);
            engine.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n, s, vl, vr);
        } else {
            if (scratch.getNumSamples() < n) scratch.setSize(1, n, false, false, true);
            scratch.copyFrom(0, 0, buffer, 0, 0, n);
            engine.process(buffer.getWritePointer(0), scratch.getWritePointer(0), n, s, vl, vr);
        }
    }
    ok::Settings settings() const {
        ok::Settings s;
        s.pocket = raw[0]->load(); s.depth = raw[1]->load(); s.focus = raw[2]->load(); s.natural = raw[3]->load(); s.center = raw[4]->load();
        s.mix = raw[5]->load(); s.output = raw[6]->load();
        for (int i = 0; i < ok::kBands; ++i) s.cap[i] = raw[size_t(kCap0 + i)]->load();
        s.comp = raw[size_t(kComp)]->load() > 0.5f; s.power = raw[size_t(kPower)]->load() > 0.5f;
        s.delta = delta.load(); s.deltaBand = deltaBand.load();
        return s;
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
   #if DAIV_DEMO
    const juce::String getName() const override { return "Oke Fit Demo"; }
   #else
    const juce::String getName() const override { return "Oke Fit"; }
   #endif
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& dest) override { if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, dest); }
    void setStateInformation(const void* data, int size) override {
        if (auto xml = getXmlFromBinary(data, size)) if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
    }
    APVTS params;
    ok::Engine engine;
    std::atomic<bool> sidechainOn { false }, delta { false };
    std::atomic<int> deltaBand { -1 };
   #if DAIV_DEMO
    demo::Trial trial;
   #endif
private:
    std::vector<std::atomic<float>*> raw;
    juce::AudioBuffer<float> scratch, voc;
};

class OkeEditor : public juce::AudioProcessorEditor, private juce::Timer {
    using Web = juce::WebBrowserComponent;
public:
    explicit OkeEditor(OkeProcessor& p) : AudioProcessorEditor(p), proc(p), web(options()) {
        addAndMakeVisible(web);
        setResizable(true, true);
        setResizeLimits(600, 490, 1500, 1225);
        getConstrainer()->setFixedAspectRatio(1200.0 / 980.0);
        setSize(840, 686);
        web.goToURL(Web::getResourceProviderRoot());
        startTimerHz(40);
    }
    ~OkeEditor() override {
        stopTimer();
        for (auto& id : gestures) if (auto* p = proc.params.getParameter(id)) p->endChangeGesture();
        proc.delta.store(false); proc.deltaBand.store(-1); // never leave the delta listen mode on with the window closed
    }
    void resized() override { web.setBounds(getLocalBounds()); }
private:
    // The web view keeps keyboard focus after a click, so give it back to the DAW (space = play/stop)
    void releaseKeyboard(bool sendSpace) {
       #if JUCE_WINDOWS
        if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) return;
        if (auto* peer = getPeer()) {
            if (HWND host = ::GetParent(static_cast<HWND>(peer->getNativeHandle()))) {
                ::SetFocus(host);
                if (sendSpace) {
                    ::PostMessageW(host, WM_KEYDOWN, VK_SPACE, static_cast<LPARAM>(0x00390001));
                    ::PostMessageW(host, WM_KEYUP, VK_SPACE, static_cast<LPARAM>(0xC0390001));
                }
            }
        }
       #else
        juce::ignoreUnused(sendSpace);
       #endif
    }
    Web::Options options() {
        return Web::Options {}
            .withBackend(Web::Options::Backend::webview2)
            .withWinWebView2Options(Web::Options::WinWebView2 {}.withUserDataFolder(juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(DAIV_DEMO ? "OkeFitDemoWebView" : "OkeFitWebView")))
            .withNativeIntegrationEnabled()
            .withResourceProvider([](const juce::String& url) -> std::optional<Web::Resource> {
                if (url != "/" && url != "/index.html") return std::nullopt;
               #if DAIV_DEMO
                return Web::Resource { demo::page(BinaryData::index_html, BinaryData::index_htmlSize), "text/html" };
               #else
                const auto* d = reinterpret_cast<const std::byte*>(BinaryData::index_html);
                return Web::Resource { std::vector<std::byte>(d, d + BinaryData::index_htmlSize), "text/html" };
               #endif
            })
           #if DAIV_DEMO
            .withEventListener("openUrl", [](juce::var) { juce::URL(demo::kUrl).launchInDefaultBrowser(); })
           #endif
            .withEventListener("param", [this](juce::var m) {
                const auto id = m.getProperty("id", "").toString();
                const auto op = m.getProperty("op", "set").toString();
                auto* p = proc.params.getParameter(id);
                if (p == nullptr) return;
                if (op == "begin") { if (gestures.insert(id).second) p->beginChangeGesture(); return; }
                if (op == "end") { if (gestures.erase(id) > 0) p->endChangeGesture(); return; }
                const float v = p->convertTo0to1((float) (double) m.getProperty("v", 0.0));
                const bool own = gestures.count(id) == 0;
                if (own) p->beginChangeGesture();
                p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v));
                if (own) p->endChangeGesture();
            })
            .withEventListener("meta", [this](juce::var m) { proc.params.state.setProperty("presetName", m.getProperty("presetName", "").toString(), nullptr); })
            .withEventListener("presetsLoad", [this](juce::var) {
                auto* o = new juce::DynamicObject();
                const auto f = userPresetFile();
                o->setProperty("text", f.existsAsFile() ? f.loadFileAsString() : juce::String("[]"));
                web.emitEventIfBrowserIsVisible("userPresets", juce::var(o));
            })
            .withEventListener("presetsSave", [this](juce::var m) {
                const auto f = userPresetFile();
                f.getParentDirectory().createDirectory();
                f.replaceWithText(m.getProperty("text", "[]").toString());
            })
            .withEventListener("monitor", [this](juce::var m) { proc.delta.store((bool) m.getProperty("delta", false)); proc.deltaBand.store(juce::jlimit(-1, ok::kBands - 1, (int) m.getProperty("band", -1))); })
            .withEventListener("releaseFocus", [this](juce::var) { releaseKeyboard(false); })
            .withEventListener("space", [this](juce::var) { releaseKeyboard(true); });
    }
    static juce::File userPresetFile() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("DAIV Soundworks").getChildFile("Oke Fit").getChildFile("user_presets.json");
    }
    void timerCallback() override {
        auto* values = new juce::DynamicObject();
        for (auto* k : kKeys) if (auto* v = proc.params.getRawParameterValue(k)) values->setProperty(k, (double) v->load());
        const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
        auto levels = [sr](const tc::Tap& t) { juce::Array<juce::var> a; for (float x : t.spectrum(sr, 256)) a.add(std::round((double) x * 10.0) / 10.0); return a; };
        auto& e = proc.engine;
        auto* o = new juce::DynamicObject();
        o->setProperty("params", juce::var(values));
        o->setProperty("vocSpectrum", levels(e.vocTap)); o->setProperty("instSpectrum", levels(e.instTap)); o->setProperty("outSpectrum", levels(e.outTap));
        o->setProperty("presetName", proc.params.state.getProperty("presetName", "").toString());
        o->setProperty("sampleRate", sr); o->setProperty("delta", proc.delta.load()); o->setProperty("deltaBand", proc.deltaBand.load()); o->setProperty("makeup", std::round((double) e.meterMakeup.load() * 100.0) / 100.0); o->setProperty("sidechain", proc.sidechainOn.load());
        juce::Array<juce::var> cut, hit;
        for (int i = 0; i < ok::kBands; ++i) { cut.add(std::round((double) e.meterCut[i].load() * 100.0) / 100.0); hit.add(std::round((double) e.meterHit[i].load() * 100.0) / 100.0); }
        o->setProperty("cut", cut); o->setProperty("hit", hit);
        o->setProperty("voc", (double) e.meterVoc.load()); o->setProperty("inst", (double) e.meterInst.load());
       #if DAIV_DEMO
        { auto* dm = new juce::DynamicObject(); dm->setProperty("days", proc.trial.daysLeft.load()); dm->setProperty("expired", proc.trial.expired.load()); o->setProperty("demo", juce::var(dm)); }
       #endif
        web.emitEventIfBrowserIsVisible("state", juce::var(o));
    }
    OkeProcessor& proc;
    std::set<juce::String> gestures;
    Web web;
};

juce::AudioProcessorEditor* OkeProcessor::createEditor() { return new OkeEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OkeProcessor(); }
