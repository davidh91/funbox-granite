#include "PluginProcessor.h"
#include "PluginEditor.h"

#ifndef FB_DEFAULT_BUILD_DIR
#define FB_DEFAULT_BUILD_DIR ""
#endif
#ifndef FB_CMAKE_COMMAND
#define FB_CMAKE_COMMAND "cmake"
#endif

// ------------------------------------------------------------------ parameters

void PedalLabel::set(const juce::String& name, const juce::StringArray& values)
{
    const juce::SpinLock::ScopedLockType sl(lock_);
    name_   = name;
    values_ = values;
}

juce::String PedalLabel::clip(const juce::String& s, int max_len)
{
    return max_len > 0 ? s.substring(0, max_len) : s;
}

juce::String PedalLabel::labelName(const juce::String& fallback, int max_len) const
{
    const juce::SpinLock::ScopedLockType sl(lock_);
    return clip(name_.isNotEmpty() ? name_ : fallback, max_len);
}

// The effect divides the control range into equal zones, like PedalView
juce::String PedalLabel::zoneText(float normalised, int max_len) const
{
    const juce::SpinLock::ScopedLockType sl(lock_);
    const int n = values_.size();
    if(n == 0)
        return {};
    return clip(values_[juce::jlimit(0, n - 1, (int)(normalised * n))], max_len);
}

juce::String KnobParameter::getName(int max_len) const
{
    return labelName(AudioParameterFloat::getName(max_len), max_len);
}

juce::String KnobParameter::getText(float v, int max_len) const
{
    auto zone = zoneText(v, max_len);
    return zone.isNotEmpty() ? zone : clip(juce::String(convertFrom0to1(v), 2), max_len);
}

juce::String SwitchParameter::getName(int max_len) const
{
    return labelName(AudioParameterChoice::getName(max_len), max_len);
}

juce::String SwitchParameter::getText(float v, int max_len) const
{
    auto zone = zoneText(v, max_len);
    return zone.isNotEmpty() ? zone : clip(choices[juce::roundToInt(v * (choices.size() - 1))], max_len);
}

juce::String OnOffParameter::getName(int max_len) const
{
    return labelName(AudioParameterBool::getName(max_len), max_len);
}

juce::String OnOffParameter::getText(float v, int max_len) const
{
    return clip(v >= 0.5f ? "On" : "Off", max_len);
}

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for(int k = 1; k <= 6; k++)
        layout.add(std::make_unique<KnobParameter>(
            juce::ParameterID{"knob" + juce::String(k), 1},
            "Ctrl " + juce::String(k),
            juce::NormalisableRange<float>(0.f, 1.f),
            0.5f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"exp", 1}, "Expression", juce::NormalisableRange<float>(0.f, 1.f), 0.f));
    for(int s = 1; s <= 3; s++)
        layout.add(std::make_unique<SwitchParameter>(
            juce::ParameterID{"sw" + juce::String(s), 1},
            "Switch " + juce::String(s),
            juce::StringArray{"Left", "Center", "Right"},
            1));
    for(int d = 1; d <= 4; d++)
        layout.add(std::make_unique<OnOffParameter>(
            juce::ParameterID{"dip" + juce::String(d), 1}, "DIP " + juce::String(d), false));
    for(int f = 1; f <= 2; f++)
        layout.add(std::make_unique<OnOffParameter>(
            juce::ParameterID{"fs" + juce::String(f), 1}, "Footswitch " + juce::String(f), false));
    return layout;
}

FunBoxProcessor::FunBoxProcessor()
: juce::AudioProcessor(BusesProperties()
                           .withInput("Input", juce::AudioChannelSet::stereo(), true)
                           .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
  params(*this, nullptr, "FunBox", createLayout())
{
    juce::String def = FB_DEFAULT_BUILD_DIR;
    if(def.isNotEmpty())
        build_dir_ = juce::File(def);
    readEffectList();
    startTimer(300);
}

FunBoxProcessor::~FunBoxProcessor()
{
    stopTimer();
    build_thread_.stopThread(30000);
    const juce::ScopedLock sl(fx_lock_);
    fx_.reset();
}

bool FunBoxProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    auto in  = layouts.getMainInputChannelSet();
    auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo()
           && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo()
               || in.isDisabled());
}

void FunBoxProcessor::prepareToPlay(double sample_rate, int max_block)
{
    sample_rate_ = sample_rate;
    max_block_   = max_block;
    scratch_l_.assign(max_block, 0.f);
    scratch_r_.assign(max_block, 0.f);
    // First start without a saved state: load the first effect.
    // Test hook: FB_EFFECT=<name> loads this effect, also over a saved state.
    const char* forced = std::getenv("FB_EFFECT");
    if(effect_name_.isEmpty() || forced != nullptr)
        juce::MessageManager::callAsync([this, forced] {
            auto names = effectNames();
            if(forced != nullptr && names.contains(forced) && effect_name_ != forced)
                loadEffect(forced);
            else if(effect_name_.isEmpty() && !names.isEmpty())
                loadEffect(names.contains("Granite") ? "Granite" : names[0]);
        });
    const juce::ScopedLock sl(fx_lock_);
    if(fx_)
    {
        fx_->prepare(sample_rate_, max_block_);
        setLatencySamples(fx_->latencySamples(sample_rate_));
    }
    // The file buffer is at the host rate: load again for a new rate
    if(input_file_.existsAsFile())
        juce::MessageManager::callAsync([this, f = input_file_] { loadInputFile(f); });
}

ControlState FunBoxProcessor::readControls() const
{
    ControlState c;
    for(int k = 0; k < 6; k++)
        c.knobs[k] = params.getRawParameterValue("knob" + juce::String(k + 1))->load();
    c.expression = params.getRawParameterValue("exp")->load();
    for(int s = 0; s < 3; s++)
    {
        int pos = (int)params.getRawParameterValue("sw" + juce::String(s + 1))->load();
        c.switches[FB_SWITCH_1_LEFT + 2 * s]  = pos == 0;
        c.switches[FB_SWITCH_1_RIGHT + 2 * s] = pos == 2;
    }
    for(int d = 0; d < 4; d++)
        c.switches[FB_DIP_1 + d] = params.getRawParameterValue("dip" + juce::String(d + 1))->load() > 0.5f;
    for(int f = 0; f < 2; f++)
        c.switches[FB_FOOTSWITCH_1 + f]
            = params.getRawParameterValue("fs" + juce::String(f + 1))->load() > 0.5f;
    return c;
}

void FunBoxProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals no_denormals;
    const int n = buffer.getNumSamples();
    if(buffer.getNumChannels() < 2)
        return;
    float* l = buffer.getWritePointer(0);
    float* r = buffer.getWritePointer(1);

    // Mono input: use the left channel on both sides
    if(getTotalNumInputChannels() == 1)
        std::copy(l, l + n, r);

    // Input file instead of the host input
    {
        const juce::ScopedTryLock fl(file_lock_);
        if(fl.isLocked() && file_playing && file_buffer_.getNumSamples() > 0)
        {
            const int   len  = file_buffer_.getNumSamples();
            const int   fch  = file_buffer_.getNumChannels();
            const float gain = file_gain;
            for(int i = 0; i < n; i++)
            {
                l[i]      = file_buffer_.getSample(0, file_pos_) * gain;
                r[i]      = file_buffer_.getSample(fch > 1 ? 1 : 0, file_pos_) * gain;
                file_pos_ = (file_pos_ + 1) % len;
            }
        }
    }

    // Clock
    bool   running = false, start = false;
    double bpm = 120.0, ppq = -1.0;
    if(clock_mode == 1)
    {
        if(auto* head = getPlayHead())
            if(auto pos = head->getPosition())
            {
                running = pos->getIsPlaying();
                if(auto b = pos->getBpm())
                    bpm = *b;
                if(auto p = pos->getPpqPosition())
                    ppq = *p;
            }
    }
    else if(clock_mode == 2)
    {
        running = true;
        bpm     = internal_bpm;
        ppq     = internal_ppq_;
        internal_ppq_ += n / sample_rate_ * bpm / 60.0;
    }
    else
        internal_ppq_ = 0.0;
    start        = running && !was_playing_;
    was_playing_ = running;
    current_bpm  = running ? bpm : 0.0;
    clock_active = running;

    const juce::ScopedTryLock sl(fx_lock_);
    if(!sl.isLocked() || fx_ == nullptr)
        return; // No effect: pass the input through

    fx_->setControls(readControls());
    for(const auto meta : midi)
    {
        auto msg = meta.getMessage();
        if(!msg.isSysEx())
            fx_->addMidi(msg.getRawData(), msg.getRawDataSize());
    }
    midi.clear();
    fx_->setClock(running, bpm, start, ppq);

    // The effect reads the input block before it writes the output
    if((int)scratch_l_.size() < n)
    {
        scratch_l_.resize(n); // Only when the host sends a larger block than announced
        scratch_r_.resize(n);
    }
    std::copy(l, l + n, scratch_l_.data());
    std::copy(r, r + n, scratch_r_.data());
    fx_->process(scratch_l_.data(), scratch_r_.data(), l, r, n);

    // Protect the speakers: no NaN/Inf, max +6 dBFS
    for(float* ch : {l, r})
        for(int i = 0; i < n; i++)
            ch[i] = std::isfinite(ch[i]) ? juce::jlimit(-2.f, 2.f, ch[i]) : 0.f;

    leds_[0] = fx_->led(0);
    leds_[1] = fx_->led(1);
}

// ------------------------------------------------------------------ effects

void FunBoxProcessor::setBuildDir(const juce::File& dir)
{
    build_dir_ = dir;
    readEffectList();
}

void FunBoxProcessor::readEffectList()
{
    effect_sources_.clear();
    auto list = build_dir_.getChildFile("effects").getChildFile("effects.txt");
    juce::StringArray lines;
    lines.addLines(list.loadFileAsString());
    for(auto& line : lines)
        if(line.contains("|"))
            effect_sources_[line.upToFirstOccurrenceOf("|", false, false)]
                = juce::File(line.fromFirstOccurrenceOf("|", false, false).trim());
}

juce::StringArray FunBoxProcessor::effectNames() const
{
    juce::StringArray names;
    for(auto& f : build_dir_.getChildFile("effects").findChildFiles(
            juce::File::findFiles, false, "*.fbfx"))
        names.add(f.getFileNameWithoutExtension());
    names.sort(true);
    return names;
}

void FunBoxProcessor::loadEffect(const juce::String& name)
{
    if(name.isEmpty())
        return;
    auto lib = build_dir_.getChildFile("effects").getChildFile(name + ".fbfx");

    auto next = std::make_unique<EffectInstance>();
    auto err  = next->load(lib, readControls());
    auto log  = next->readLog();
    if(log.isNotEmpty())
        appendConsole(log);
    if(err.isNotEmpty())
    {
        appendConsole("[shell] " + err + "\n");
        status_ = err;
        return;
    }
    next->prepare(sample_rate_, max_block_);

    std::unique_ptr<EffectInstance> old;
    {
        const juce::ScopedLock sl(fx_lock_);
        old = std::move(fx_);
        fx_ = std::move(next);
    }
    old.reset(); // Stops the old firmware thread (outside the audio lock)

    effect_name_     = name;
    loaded_lib_time_ = lib.getLastModificationTime();
    seen_source_time_ = {};
    applyLabels();
    setLatencySamples(fx_->latencySamples(sample_rate_));
    status_ = name + " loaded (" + juce::String(fx_->effectRate() / 1000.f, 0) + " kHz, block "
              + juce::String(fx_->blockSize()) + ")";
    appendConsole("[shell] " + status_ + "\n");
}

// Source folder of an effect. An effect that is not in effects.txt (a library left
// from a build of another branch) is looked for in software/ and software/Experiments/.
juce::File FunBoxProcessor::sourceDir(const juce::String& name) const
{
    if(auto it = effect_sources_.find(name); it != effect_sources_.end())
        return it->second;
    for(auto& [n, dir] : effect_sources_)
        for(auto d = dir; d.getParentDirectory() != d; d = d.getParentDirectory())
            if(d.getFileName() == "software")
            {
                for(auto c : {d.getChildFile(name), d.getChildFile("Experiments").getChildFile(name)})
                    if(c.isDirectory())
                        return c;
                return {};
            }
    return {};
}

EffectLabels FunBoxProcessor::labels() const
{
    const juce::ScopedLock sl(labels_lock_);
    return labels_;
}

// Labels of the loaded effect, for the window and for the DAW
void FunBoxProcessor::applyLabels()
{
    auto lb = readLabels(effect_name_);
    {
        const juce::ScopedLock sl(labels_lock_);
        labels_ = lb;
    }
    for(int k = 0; k < 6; k++)
        if(auto* p = dynamic_cast<KnobParameter*>(params.getParameter("knob" + juce::String(k + 1))))
            p->set(lb.knobs[k], lb.knob_values[k]);
    for(int s = 0; s < 3; s++)
        if(auto* p = dynamic_cast<SwitchParameter*>(params.getParameter("sw" + juce::String(s + 1))))
            p->set(lb.switch_names[s], lb.switch_positions[s]);
    for(int d = 0; d < 4; d++)
        if(auto* p = dynamic_cast<OnOffParameter*>(params.getParameter("dip" + juce::String(d + 1))))
            p->set(lb.dips[d], {});
    for(int f = 0; f < 2; f++)
        if(auto* p = dynamic_cast<OnOffParameter*>(params.getParameter("fs" + juce::String(f + 1))))
            p->set(lb.footswitches[f], {});
    labels_version_++;
    // Ask the DAW to read the names again (VST3: kParamTitlesChanged)
    updateHostDisplay(ChangeDetails().withParameterInfoChanged(true));
}

EffectLabels FunBoxProcessor::readLabels(const juce::String& name) const
{
    EffectLabels lb;
    auto dir = sourceDir(name);
    if(dir == juce::File())
        return lb;
    auto json = dir.getChildFile("emulator.json");
    if(!json.existsAsFile())
        return lb;
    auto v = juce::JSON::parse(json);
    auto strings = [](const juce::var& a, juce::StringArray& out) {
        if(auto* arr = a.getArray())
            for(int i = 0; i < arr->size() && i < out.size(); i++)
                out.set(i, (*arr)[i].toString());
    };
    strings(v["knobs"], lb.knobs);
    strings(v["dips"], lb.dips);
    strings(v["footswitches"], lb.footswitches);
    for(int k = 0; k < 6; k++)
        if(auto* arr = v["knob_values"].getProperty(juce::String(k + 1), {}).getArray())
            for(auto& s : *arr)
                lb.knob_values[k].add(s.toString());
    if(auto* sw = v["switches"].getArray())
        for(int s = 0; s < sw->size() && s < 3; s++)
            if(auto* one = (*sw)[s].getArray(); one != nullptr && one->size() >= 4)
            {
                lb.switch_names.set(s, (*one)[0].toString());
                for(int p = 0; p < 3; p++)
                    lb.switch_positions[s].set(p, (*one)[p + 1].toString());
            }
    return lb;
}

// ------------------------------------------------------------------ hot reload

void FunBoxProcessor::timerCallback()
{
    // Console text of the effect
    juce::String log;
    bool         reset = false;
    {
        const juce::ScopedLock sl(fx_lock_);
        if(fx_)
        {
            log   = fx_->readLog();
            reset = fx_->resetRequested();
        }
    }
    if(log.isNotEmpty())
        appendConsole(log);
    if(reset)
    {
        appendConsole("[shell] the effect asked for a reset: reboot\n");
        reloadEffect();
        return;
    }
    if(effect_name_.isEmpty() || isBuilding())
        return;

    // The library changed (own build or an external build): reload
    auto lib = build_dir_.getChildFile("effects").getChildFile(effect_name_ + ".fbfx");
    if(lib.existsAsFile() && lib.getLastModificationTime() > loaded_lib_time_)
    {
        juce::Thread::sleep(200); // let the linker finish writing
        appendConsole("[shell] " + lib.getFileName() + " changed: reload\n");
        reloadEffect();
        return;
    }

    // A source file changed: rebuild
    auto it = effect_sources_.find(effect_name_);
    if(!auto_rebuild || it == effect_sources_.end())
        return;
    juce::Time newest;
    for(auto& f : it->second.findChildFiles(juce::File::findFiles, true, "*.cpp;*.h;*.hpp;*.c"))
        if(!f.getFullPathName().contains("/build/") && !f.getFullPathName().contains("\\build\\"))
            newest = juce::jmax(newest, f.getLastModificationTime());
    if(seen_source_time_ == juce::Time())
        seen_source_time_ = newest;
    else if(newest > seen_source_time_)
    {
        seen_source_time_ = newest;
        startBuild();
    }
}

void FunBoxProcessor::startBuild()
{
    if(isBuilding())
        return;
    build_thread_.target = "fx_" + effect_name_;
    build_thread_.dir    = build_dir_;
    appendConsole("[shell] source changed: build " + effect_name_ + "\n");
    status_ = "Building " + effect_name_ + "...";
    build_thread_.startThread();
}

void FunBoxProcessor::BuildThread::run()
{
    juce::StringArray cmd{FB_CMAKE_COMMAND, "--build", dir.getFullPathName(), "--config", "Release",
                          "--target", target};
    juce::ChildProcess proc;
    success = false;
    if(!proc.start(cmd))
    {
        owner.appendConsole("[shell] cannot start cmake\n");
    }
    else
    {
        char buf[1024];
        while(!threadShouldExit())
        {
            int n = proc.readProcessOutput(buf, sizeof(buf));
            if(n <= 0 && !proc.isRunning())
                break;
            if(n > 0)
                owner.appendConsole(juce::String::fromUTF8(buf, n));
        }
        success = proc.getExitCode() == 0;
    }
    owner.build_done_ = true;
    owner.triggerAsyncUpdate();
}

void FunBoxProcessor::handleAsyncUpdate()
{
    if(!build_done_.exchange(false))
        return;
    if(build_thread_.success)
    {
        appendConsole("[shell] build OK\n");
        auto lib = build_dir_.getChildFile("effects").getChildFile(effect_name_ + ".fbfx");
        if(lib.getLastModificationTime() > loaded_lib_time_) // Not reloaded by the timer yet
            reloadEffect();
        else
            status_ = effect_name_ + " is up to date";
    }
    else
    {
        status_ = "Build failed: the old version keeps running";
        appendConsole("[shell] " + status_ + "\n");
    }
}

juce::String FunBoxProcessor::status() const
{
    return status_;
}

// ------------------------------------------------------------------ input file

juce::String FunBoxProcessor::loadInputFile(const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(f));
    if(!reader)
        return "Cannot read " + f.getFileName();
    const int len = (int)juce::jmin<juce::int64>(reader->lengthInSamples, 48000 * 600);
    const int ch  = (int)juce::jmin(2u, reader->numChannels);
    juce::AudioBuffer<float> raw(ch, len);
    reader->read(&raw, 0, len, 0, true, ch > 1);

    // Resample to the host rate
    double ratio = reader->sampleRate / sample_rate_;
    int    out_len = (int)(len / ratio);
    juce::AudioBuffer<float> res(ch, out_len);
    for(int c = 0; c < ch; c++)
    {
        juce::LagrangeInterpolator interp;
        interp.process(ratio, raw.getReadPointer(c), res.getWritePointer(c), out_len);
    }
    {
        const juce::ScopedLock fl(file_lock_);
        file_buffer_ = std::move(res);
        file_pos_    = 0;
    }
    input_file_  = f;
    file_playing = true;
    return {};
}

// ------------------------------------------------------------------ console

void FunBoxProcessor::appendConsole(const juce::String& text)
{
    const juce::ScopedLock sl(console_lock_);
    console_ += text;
    if(console_.length() > 200000)
        console_ = console_.substring(console_.length() - 150000);
    console_version_++;
}

void FunBoxProcessor::clearConsole()
{
    const juce::ScopedLock sl(console_lock_);
    console_.clear();
    console_version_++;
}

juce::String FunBoxProcessor::consoleText() const
{
    const juce::ScopedLock sl(console_lock_);
    return console_;
}

// ------------------------------------------------------------------ state

void FunBoxProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state = params.copyState();
    state.setProperty("effect", effect_name_, nullptr);
    state.setProperty("buildDir", build_dir_.getFullPathName(), nullptr);
    state.setProperty("inputFile", input_file_.getFullPathName(), nullptr);
    state.setProperty("clockMode", clock_mode.load(), nullptr);
    state.setProperty("bpm", internal_bpm.load(), nullptr);
    state.setProperty("autoRebuild", auto_rebuild.load(), nullptr);
    if(auto xml = state.createXml())
        copyXmlToBinary(*xml, dest);
}

void FunBoxProcessor::setStateInformation(const void* data, int size)
{
    auto xml = getXmlFromBinary(data, size);
    if(!xml)
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    params.replaceState(state);
    clock_mode   = (int)state.getProperty("clockMode", 1);
    internal_bpm = (double)state.getProperty("bpm", 120.0);
    auto_rebuild = (bool)state.getProperty("autoRebuild", true);
    juce::File dir(state.getProperty("buildDir").toString());
    if(dir.isDirectory())
        setBuildDir(dir);
    juce::File in(state.getProperty("inputFile").toString());
    if(in.existsAsFile())
        loadInputFile(in);
    file_playing = false;
    loadEffect(state.getProperty("effect").toString());
}

juce::AudioProcessorEditor* FunBoxProcessor::createEditor()
{
    return new FunBoxEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new FunBoxProcessor();
}
