// FunBox emulator plugin / standalone: parameters (the pedal controls), the effect,
// a file player as input, MIDI clock, and the build watcher (hot reload).
#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <map>
#include <memory>

#include "EffectInstance.h"

struct EffectLabels
{
    juce::StringArray knobs{"Ctrl 1", "Ctrl 2", "Ctrl 3", "Ctrl 4", "Ctrl 5", "Ctrl 6"};
    juce::StringArray switch_names{"Switch 1", "Switch 2", "Switch 3"};
    juce::StringArray switch_positions[3]{{"L", "C", "R"}, {"L", "C", "R"}, {"L", "C", "R"}};
    juce::StringArray dips{"", "", "", ""};
    juce::StringArray footswitches{"FS 1", "FS 2"};
    juce::StringArray knob_values[6]; // optional: one name per equal zone of the knob
};

class FunBoxProcessor : public juce::AudioProcessor,
                        private juce::Timer,
                        private juce::AsyncUpdater
{
  public:
    FunBoxProcessor();
    ~FunBoxProcessor() override;

    // AudioProcessor
    void prepareToPlay(double sample_rate, int max_block) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool                        hasEditor() const override { return true; }
    const juce::String          getName() const override { return "FunBox Emulator"; }
    bool                        acceptsMidi() const override { return true; }
    bool                        producesMidi() const override { return false; }
    double                      getTailLengthSeconds() const override { return 4.0; }
    int                         getNumPrograms() override { return 1; }
    int                         getCurrentProgram() override { return 0; }
    void                        setCurrentProgram(int) override {}
    const juce::String          getProgramName(int) override { return {}; }
    void                        changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& dest) override;
    void setStateInformation(const void* data, int size) override;

    // Controls
    juce::AudioProcessorValueTreeState params;

    // Effects
    juce::File        buildDir() const { return build_dir_; }
    void              setBuildDir(const juce::File& dir);
    juce::StringArray effectNames() const;
    juce::String      currentEffect() const { return effect_name_; }
    void              loadEffect(const juce::String& name);
    void              reloadEffect() { loadEffect(effect_name_); }
    EffectLabels      labels() const;

    std::atomic<bool> auto_rebuild{true};
    bool              isBuilding() const { return build_thread_.isThreadRunning(); }

    // Input file
    juce::String loadInputFile(const juce::File& f);
    juce::File   inputFile() const { return input_file_; }
    std::atomic<bool> file_playing{false};
    std::atomic<float> file_gain{1.f};

    // Clock: 0 off, 1 host transport, 2 internal BPM
    std::atomic<int>    clock_mode{1};
    std::atomic<double> internal_bpm{120.0};
    std::atomic<double> current_bpm{0.0};
    std::atomic<bool>   clock_active{false};

    float led(int i) const { return leds_[i].load(); }

    // Console (effect output + build output)
    juce::String consoleText() const;
    int          consoleVersion() const { return console_version_.load(); }
    void         appendConsole(const juce::String& text);
    void         clearConsole();

    juce::String status() const;

  private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void readEffectList();
    void startBuild();
    ControlState readControls() const;

    juce::File build_dir_;
    std::map<juce::String, juce::File> effect_sources_; // name -> source folder
    juce::String effect_name_;
    juce::Time   loaded_lib_time_;
    juce::Time   seen_source_time_;
    juce::String status_;

    juce::CriticalSection           fx_lock_;
    std::unique_ptr<EffectInstance> fx_;

    double sample_rate_ = 48000.0;
    int    max_block_   = 512;
    std::vector<float> scratch_l_, scratch_r_;

    // File player (at host rate)
    juce::CriticalSection    file_lock_;
    juce::AudioBuffer<float> file_buffer_;
    juce::File               input_file_;
    int                      file_pos_ = 0;

    // Host transport
    bool   was_playing_ = false;
    double internal_ppq_ = 0.0;

    std::atomic<float> leds_[2]{{0.f}, {0.f}};

    mutable juce::CriticalSection console_lock_;
    juce::String                  console_;
    std::atomic<int>              console_version_{0};

    // Build in a background thread
    class BuildThread : public juce::Thread
    {
      public:
        explicit BuildThread(FunBoxProcessor& p) : juce::Thread("FunBox build"), owner(p) {}
        void run() override;
        FunBoxProcessor& owner;
        juce::String     target;
        juce::File       dir;
        std::atomic<bool> success{false};
    } build_thread_{*this};
    std::atomic<bool> build_done_{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FunBoxProcessor)
};
