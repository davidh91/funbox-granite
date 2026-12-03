// FunBox emulator GUI: the pedal (knobs, 3-way switches, DIPs, footswitches, LEDs),
// the effect picker, the input file player, the MIDI clock, and the console.
#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

class PedalLookAndFeel : public juce::LookAndFeel_V4
{
  public:
    PedalLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos,
                          float start_angle, float end_angle, juce::Slider&) override;
};

// On-off-on toggle switch: click left / center / right part, or drag
class Toggle3 : public juce::Component
{
  public:
    Toggle3(juce::RangedAudioParameter& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    juce::StringArray positions{"L", "C", "R"};

  private:
    void setFromX(float x);
    int  pos_ = 1;
    juce::ParameterAttachment attachment_;
};

// Momentary footswitch: pressed while the mouse button is down.
// Shift-click latches it (press and hold without the mouse).
class Footswitch : public juce::Component, public juce::SettableTooltipClient
{
  public:
    Footswitch(juce::RangedAudioParameter& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

  private:
    bool down_    = false;
    bool latched_ = false;
    juce::ParameterAttachment attachment_;
};

class DipSwitch : public juce::Component
{
  public:
    DipSwitch(juce::RangedAudioParameter& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

  private:
    bool on_ = false;
    juce::ParameterAttachment attachment_;
};

class PedalView : public juce::Component
{
  public:
    PedalView(FunBoxProcessor& p);
    ~PedalView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void setLabels(const EffectLabels& labels);
    void setEffectName(const juce::String& name);
    void updateLeds();

  private:
    FunBoxProcessor& proc_;
    PedalLookAndFeel lnf_;
    juce::Slider     knobs_[6];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> knob_att_[6];
    std::function<juce::String(double)> knob_text_[6];
    juce::String knobValueText(int k) const;
    std::unique_ptr<Toggle3>    toggles_[3];
    std::unique_ptr<DipSwitch>  dips_[4];
    std::unique_ptr<Footswitch> fs_[2];
    EffectLabels labels_;
    juce::String name_;
    float        led_[2] = {0.f, 0.f};
    juce::Rectangle<float> body_;
    juce::Point<float>     led_pos_[2];
};

class FunBoxEditor : public juce::AudioProcessorEditor,
                     public juce::FileDragAndDropTarget,
                     private juce::Timer
{
  public:
    explicit FunBoxEditor(FunBoxProcessor&);
    ~FunBoxEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

  private:
    void timerCallback() override;
    void refreshEffects();
    void openInputFile(const juce::File& f);

    FunBoxProcessor&   proc_;
    juce::TooltipWindow tooltips_{this, 600};
    PedalView          pedal_;

    juce::ComboBox     effect_box_;
    juce::TextButton   reload_btn_{"Reload"}, build_dir_btn_{"Build folder..."},
                       clear_btn_{"Clear console"};
    juce::ToggleButton auto_rebuild_{"Rebuild on save"};

    juce::Label        input_title_, file_label_, clock_title_, clock_info_, exp_title_,
                       status_label_, drop_hint_;
    juce::TextButton   open_btn_{"Open audio file..."}, play_btn_{"Play file"};
    juce::Slider       gain_, bpm_, expression_;
    juce::ComboBox     clock_box_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> exp_att_;

    juce::TextEditor console_;
    int              console_version_ = -1;
    juce::String     shown_effect_;
    int              snapshot_ticks_ = 0;
    std::unique_ptr<juce::FileChooser> chooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FunBoxEditor)
};
