#include "PluginEditor.h"

namespace
{
const juce::Colour kBg(0xff1d2329), kPanel(0xff262d35), kText(0xffe4e8ec),
    kDim(0xff8b96a3), kAccent(0xffd38a52), kBody(0xffeef0f3), kInk(0xff2b333b);

// Pedal geometry in mm (125B enclosure, 66 x 122 mm), scaled by kScale px/mm
constexpr float kScale = 4.4f;
constexpr float kColX[3] = {14.f, 33.f, 52.f};
constexpr float kKnobY[2] = {20.f, 42.f};
constexpr float kToggleY = 64.f, kLedY = 82.f, kFootY = 102.f;
} // namespace

// ------------------------------------------------------------------ look and feel

PedalLookAndFeel::PedalLookAndFeel()
{
    setColour(juce::Slider::textBoxTextColourId, kInk);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void PedalLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                                        float pos, float start_angle, float end_angle,
                                        juce::Slider&)
{
    auto  b      = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(4.f);
    float radius = juce::jmin(b.getWidth(), b.getHeight()) / 2.f;
    auto  c      = b.getCentre();
    float angle  = start_angle + pos * (end_angle - start_angle);

    g.setColour(juce::Colour(0xff15181c));
    g.fillEllipse(c.x - radius, c.y - radius, radius * 2, radius * 2);
    g.setColour(juce::Colour(0xff343a41));
    float inner = radius * 0.78f;
    g.fillEllipse(c.x - inner, c.y - inner, inner * 2, inner * 2);

    juce::Path pointer;
    pointer.addRoundedRectangle(-1.6f, -radius * 0.95f, 3.2f, radius * 0.55f, 1.6f);
    g.setColour(juce::Colours::white);
    g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(c.x, c.y));
}

// ------------------------------------------------------------------ Toggle3

Toggle3::Toggle3(juce::RangedAudioParameter& p)
: attachment_(p, [this](float v) {
      pos_ = juce::roundToInt(v);
      repaint();
  })
{
    attachment_.sendInitialUpdate();
}

void Toggle3::paint(juce::Graphics& g)
{
    auto  b = getLocalBounds().toFloat();
    auto  c = juce::Point<float>(b.getCentreX(), b.getHeight() * 0.42f);
    float r = 6.f;
    g.setColour(juce::Colour(0xff15181c));
    g.fillEllipse(c.x - r - 2, c.y - r - 2, (r + 2) * 2, (r + 2) * 2);
    float dx = (pos_ - 1) * 9.f;
    g.setColour(juce::Colour(0xffaab3bc));
    g.drawLine(c.x, c.y, c.x + dx, c.y - 15.f, 4.f);
    g.fillEllipse(c.x + dx - 3.5f, c.y - 19.f, 7.f, 7.f);

    g.setFont(juce::FontOptions(10.f));
    for(int i = 0; i < 3; i++)
    {
        g.setColour(i == pos_ ? kAccent : juce::Colour(0xff7b8590));
        auto area = juce::Rectangle<float>(b.getX() + i * b.getWidth() / 3.f, b.getBottom() - 13.f,
                                           b.getWidth() / 3.f, 12.f);
        g.drawFittedText(positions[i], area.toNearestInt(), juce::Justification::centred, 1);
    }
}

void Toggle3::setFromX(float x)
{
    int p = juce::jlimit(0, 2, (int)(x / (getWidth() / 3.f)));
    if(p != pos_)
        attachment_.setValueAsCompleteGesture((float)p);
}

void Toggle3::mouseDown(const juce::MouseEvent& e)
{
    setFromX(e.position.x);
}

void Toggle3::mouseDrag(const juce::MouseEvent& e)
{
    setFromX(e.position.x);
}

// ------------------------------------------------------------------ Footswitch

Footswitch::Footswitch(juce::RangedAudioParameter& p)
: attachment_(p, [this](float v) {
      down_ = v > 0.5f;
      repaint();
  })
{
    attachment_.sendInitialUpdate();
    setTooltip("Click = press (momentary). Shift-click = hold down until the next click.");
}

void Footswitch::paint(juce::Graphics& g)
{
    auto  b = getLocalBounds().toFloat().reduced(4.f);
    float r = juce::jmin(b.getWidth(), b.getHeight()) / 2.f;
    auto  c = b.getCentre();
    g.setColour(juce::Colour(0xff8b939b));
    g.fillEllipse(c.x - r, c.y - r, r * 2, r * 2);
    float in = r * (down_ ? 0.62f : 0.7f);
    g.setColour(down_ ? juce::Colour(0xffb0b8c0) : juce::Colour(0xffd9dee3));
    g.fillEllipse(c.x - in, c.y - in + (down_ ? 1.5f : 0.f), in * 2, in * 2);
    if(latched_)
    {
        g.setColour(kAccent);
        g.drawEllipse(c.x - r, c.y - r, r * 2, r * 2, 2.f);
    }
}

void Footswitch::mouseDown(const juce::MouseEvent& e)
{
    if(e.mods.isShiftDown())
    {
        latched_ = !latched_;
        attachment_.setValueAsCompleteGesture(latched_ ? 1.f : 0.f);
        return;
    }
    latched_ = false;
    attachment_.setValueAsCompleteGesture(1.f);
}

void Footswitch::mouseUp(const juce::MouseEvent& e)
{
    if(!latched_)
        attachment_.setValueAsCompleteGesture(0.f);
}

// ------------------------------------------------------------------ DIP

DipSwitch::DipSwitch(juce::RangedAudioParameter& p)
: attachment_(p, [this](float v) {
      on_ = v > 0.5f;
      repaint();
  })
{
    attachment_.sendInitialUpdate();
}

void DipSwitch::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    auto slot = b.removeFromLeft(20.f).reduced(2.f, 3.f);
    g.setColour(juce::Colour(0xffc94a44));
    g.fillRoundedRectangle(slot, 2.f);
    auto knob = slot.reduced(3.f, 2.f);
    knob      = on_ ? knob.removeFromRight(knob.getWidth() * 0.5f) : knob.removeFromLeft(knob.getWidth() * 0.5f);
    g.setColour(juce::Colours::white);
    g.fillRect(knob);
}

void DipSwitch::mouseDown(const juce::MouseEvent&)
{
    attachment_.setValueAsCompleteGesture(on_ ? 0.f : 1.f);
}

// ------------------------------------------------------------------ PedalView

PedalView::PedalView(FunBoxProcessor& p) : proc_(p)
{
    for(int k = 0; k < 6; k++)
    {
        auto& s = knobs_[k];
        s.setLookAndFeel(&lnf_);
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters(juce::degreesToRadians(-150.f), juce::degreesToRadians(150.f), true);
        s.setDoubleClickReturnValue(true, 0.5);
        s.setPopupDisplayEnabled(true, true, this);
        addAndMakeVisible(s);
        knob_att_[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            proc_.params, "knob" + juce::String(k + 1), s);
        knob_text_[k]   = s.textFromValueFunction;
        s.onValueChange = [this, k] {
            if(!labels_.knob_values[k].isEmpty())
                repaint();
        };
    }
    for(int t = 0; t < 3; t++)
    {
        toggles_[t] = std::make_unique<Toggle3>(*proc_.params.getParameter("sw" + juce::String(t + 1)));
        addAndMakeVisible(*toggles_[t]);
    }
    for(int d = 0; d < 4; d++)
    {
        dips_[d] = std::make_unique<DipSwitch>(*proc_.params.getParameter("dip" + juce::String(d + 1)));
        addAndMakeVisible(*dips_[d]);
    }
    for(int f = 0; f < 2; f++)
    {
        fs_[f] = std::make_unique<Footswitch>(*proc_.params.getParameter("fs" + juce::String(f + 1)));
        addAndMakeVisible(*fs_[f]);
    }
}

PedalView::~PedalView()
{
    for(auto& s : knobs_)
        s.setLookAndFeel(nullptr);
}

void PedalView::setLabels(const EffectLabels& labels)
{
    labels_ = labels;
    for(int t = 0; t < 3; t++)
        toggles_[t]->positions = labels_.switch_positions[t];
    for(int k = 0; k < 6; k++)
    {
        knobs_[k].setTooltip(labels_.knobs[k]);
        if(labels_.knob_values[k].isEmpty())
            knobs_[k].textFromValueFunction = knob_text_[k];
        else
            knobs_[k].textFromValueFunction = [this, k](double) { return knobValueText(k); };
    }
    repaint();
}

// Name of the knob's zone; the effect divides the knob into equal zones.
juce::String PedalView::knobValueText(int k) const
{
    auto& vals = labels_.knob_values[k];
    if(vals.isEmpty())
        return {};
    int n = vals.size();
    int z = juce::jlimit(0, n - 1, (int)(knobs_[k].getValue() * n));
    return vals[z];
}

void PedalView::setEffectName(const juce::String& name)
{
    name_ = name;
    repaint();
}

void PedalView::updateLeds()
{
    for(int i = 0; i < 2; i++)
    {
        float v = proc_.led(i);
        if(std::abs(v - led_[i]) > 0.01f)
        {
            led_[i] = v;
            repaint(juce::Rectangle<float>(led_pos_[i].x - 14, led_pos_[i].y - 14, 28, 28).toNearestInt());
        }
    }
}

void PedalView::resized()
{
    body_ = {25.f, 58.f, 66.f * kScale, 122.f * kScale};
    auto at = [this](float mx, float my) {
        return juce::Point<float>(body_.getX() + mx * kScale, body_.getY() + my * kScale);
    };
    for(int k = 0; k < 6; k++)
    {
        auto c = at(kColX[k % 3], kKnobY[k / 3]);
        knobs_[k].setBounds(juce::Rectangle<int>(70, 70).withCentre(c.toInt()));
    }
    for(int t = 0; t < 3; t++)
        toggles_[t]->setBounds(juce::Rectangle<int>(78, 46).withCentre(at(kColX[t], kToggleY).toInt()));
    for(int f = 0; f < 2; f++)
        fs_[f]->setBounds(juce::Rectangle<int>(64, 64).withCentre(at(kColX[f * 2], kFootY).toInt()));
    led_pos_[0] = at(kColX[0], kLedY);
    led_pos_[1] = at(kColX[2], kLedY);
    for(int d = 0; d < 4; d++)
        dips_[d]->setBounds((int)body_.getRight() + 2, (int)(body_.getY() + 66.f * kScale) + d * 22, 110, 22);
}

void PedalView::paint(juce::Graphics& g)
{
    auto at = [this](float mx, float my) {
        return juce::Point<float>(body_.getX() + mx * kScale, body_.getY() + my * kScale);
    };

    // Jacks on the top edge
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.setColour(juce::Colour(0xff9aa3ad));
    g.fillRoundedRectangle(at(6, -4).x, at(6, -4).y, 8 * kScale, 4.5f * kScale, 3.f);
    g.setColour(kAccent);
    g.fillRoundedRectangle(at(52, -4).x, at(52, -4).y, 8 * kScale, 4.5f * kScale, 3.f);
    g.setColour(kDim);
    g.drawText("EXP", juce::Rectangle<float>(at(0, -11).x, at(0, -11).y, 20 * kScale, 12), juce::Justification::centred);
    g.drawText("MIDI IN", juce::Rectangle<float>(at(46, -11).x, at(46, -11).y, 20 * kScale, 12), juce::Justification::centred);

    // Enclosure
    g.setColour(kBody);
    g.fillRoundedRectangle(body_, 16.f);
    g.setColour(juce::Colour(0xff9aa3ad));
    g.drawRoundedRectangle(body_, 16.f, 2.f);

    g.setColour(juce::Colour(0xff3a4a5c));
    g.setFont(juce::FontOptions(18.f, juce::Font::bold));
    g.drawText(name_.toUpperCase(), juce::Rectangle<float>(body_.getX(), body_.getY() + 6, body_.getWidth(), 24),
               juce::Justification::centred);

    // Labels
    g.setColour(kInk);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    for(int k = 0; k < 6; k++)
    {
        auto c = at(kColX[k % 3], kKnobY[k / 3]);
        g.drawFittedText(labels_.knobs[k], juce::Rectangle<int>(90, 16).withCentre(c.translated(0, 42).toInt()),
                         juce::Justification::centred, 1);
        if(auto v = knobValueText(k); v.isNotEmpty())
        {
            g.setColour(kAccent);
            g.drawFittedText(v, juce::Rectangle<int>(90, 14).withCentre(c.translated(0, 54).toInt()),
                             juce::Justification::centred, 1);
            g.setColour(kInk);
        }
    }
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    for(int t = 0; t < 3; t++)
    {
        auto c = at(kColX[t], kToggleY);
        g.drawFittedText(labels_.switch_names[t], juce::Rectangle<int>(90, 14).withCentre(c.translated(0, 32).toInt()),
                         juce::Justification::centred, 1);
    }
    for(int f = 0; f < 2; f++)
    {
        auto c = at(kColX[f * 2], kFootY);
        g.drawFittedText(labels_.footswitches[f], juce::Rectangle<int>(90, 14).withCentre(c.translated(0, 41).toInt()),
                         juce::Justification::centred, 1);
    }

    // LEDs
    for(int i = 0; i < 2; i++)
    {
        auto c = led_pos_[i];
        g.setColour(juce::Colour(0xff15181c));
        g.fillEllipse(c.x - 11, c.y - 11, 22, 22);
        auto on = juce::Colour(0xffff3b2f), off = juce::Colour(0xff4a1d1a);
        g.setColour(off.interpolatedWith(on, juce::jlimit(0.f, 1.f, led_[i])));
        g.fillEllipse(c.x - 7, c.y - 7, 14, 14);
        if(led_[i] > 0.05f)
        {
            g.setColour(on.withAlpha(0.25f * led_[i]));
            g.fillEllipse(c.x - 13, c.y - 13, 26, 26);
        }
        g.setColour(kInk);
        g.setFont(juce::FontOptions(10.f));
        g.drawText("LED " + juce::String(i + 1), juce::Rectangle<float>(c.x - 30, c.y + 12, 60, 12),
                   juce::Justification::centred);
    }

    // DIP labels
    g.setColour(kText);
    g.setFont(juce::FontOptions(11.f));
    for(int d = 0; d < 4; d++)
        g.drawText(juce::String(d + 1) + (labels_.dips[d].isEmpty() ? "" : "  " + labels_.dips[d]),
                   juce::Rectangle<float>(body_.getRight() + 26, body_.getY() + 66.f * kScale + d * 22, 90, 22),
                   juce::Justification::centredLeft);
    g.setColour(kDim);
    g.drawText("DIP (side)", juce::Rectangle<float>(body_.getRight() + 4, body_.getY() + 66.f * kScale - 18, 100, 16),
               juce::Justification::centredLeft);
}

// ------------------------------------------------------------------ editor

FunBoxEditor::FunBoxEditor(FunBoxProcessor& p) : juce::AudioProcessorEditor(&p), proc_(p), pedal_(p)
{
    addAndMakeVisible(pedal_);

    addAndMakeVisible(effect_box_);
    effect_box_.onChange = [this] {
        auto name = effect_box_.getText();
        if(name.isNotEmpty() && name != proc_.currentEffect())
            proc_.loadEffect(name);
    };
    addAndMakeVisible(reload_btn_);
    reload_btn_.onClick = [this] { proc_.reloadEffect(); };
    addAndMakeVisible(auto_rebuild_);
    auto_rebuild_.setToggleState(proc_.auto_rebuild, juce::dontSendNotification);
    auto_rebuild_.onClick = [this] { proc_.auto_rebuild = auto_rebuild_.getToggleState(); };
    auto_rebuild_.setTooltip("When you save a source file of the effect, build it and reload it");
    addAndMakeVisible(build_dir_btn_);
    build_dir_btn_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>("Emulator build folder (contains effects/)",
                                                       proc_.buildDir());
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this](const juce::FileChooser& fc) {
                                  if(fc.getResult().isDirectory())
                                  {
                                      proc_.setBuildDir(fc.getResult());
                                      refreshEffects();
                                  }
                              });
    };
    addAndMakeVisible(clear_btn_);
    clear_btn_.onClick = [this] { proc_.clearConsole(); };

    auto title = [this](juce::Label& l, const juce::String& t) {
        l.setText(t, juce::dontSendNotification);
        l.setFont(juce::FontOptions(14.f, juce::Font::bold));
        l.setColour(juce::Label::textColourId, kAccent);
        addAndMakeVisible(l);
    };
    title(input_title_, "Input");
    title(clock_title_, "MIDI clock");
    title(exp_title_, "Expression pedal");

    drop_hint_.setText("Drop an audio file (WAV, AIFF, FLAC, MP3) on the window. "
                       "It plays in a loop instead of the input.",
                       juce::dontSendNotification);
    drop_hint_.setColour(juce::Label::textColourId, kDim);
    addAndMakeVisible(drop_hint_);
    file_label_.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(file_label_);
    addAndMakeVisible(open_btn_);
    open_btn_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>("Audio file", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc) {
                                  if(fc.getResult().existsAsFile())
                                      openInputFile(fc.getResult());
                              });
    };
    addAndMakeVisible(play_btn_);
    play_btn_.setClickingTogglesState(true);
    play_btn_.onClick = [this] { proc_.file_playing = play_btn_.getToggleState(); };
    addAndMakeVisible(gain_);
    gain_.setSliderStyle(juce::Slider::LinearHorizontal);
    gain_.setRange(-24.0, 12.0, 0.1);
    gain_.setTextValueSuffix(" dB");
    gain_.setValue(juce::Decibels::gainToDecibels(proc_.file_gain.load()), juce::dontSendNotification);
    gain_.onValueChange = [this] { proc_.file_gain = juce::Decibels::decibelsToGain((float)gain_.getValue()); };

    addAndMakeVisible(clock_box_);
    clock_box_.addItem("Off", 1);
    clock_box_.addItem("Host transport (DAW tempo)", 2);
    clock_box_.addItem("Internal BPM", 3);
    clock_box_.setSelectedId(proc_.clock_mode + 1, juce::dontSendNotification);
    clock_box_.onChange = [this] { proc_.clock_mode = clock_box_.getSelectedId() - 1; };
    addAndMakeVisible(bpm_);
    bpm_.setSliderStyle(juce::Slider::LinearHorizontal);
    bpm_.setRange(30.0, 300.0, 0.1);
    bpm_.setTextValueSuffix(" BPM");
    bpm_.setValue(proc_.internal_bpm, juce::dontSendNotification);
    bpm_.onValueChange = [this] { proc_.internal_bpm = bpm_.getValue(); };
    clock_info_.setColour(juce::Label::textColourId, kDim);
    addAndMakeVisible(clock_info_);

    addAndMakeVisible(expression_);
    expression_.setSliderStyle(juce::Slider::LinearHorizontal);
    exp_att_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc_.params, "exp", expression_);
    expression_.setNumDecimalPlacesToDisplay(2);

    status_label_.setColour(juce::Label::textColourId, kText);
    addAndMakeVisible(status_label_);

    console_.setMultiLine(true);
    console_.setReadOnly(true);
    console_.setScrollbarsShown(true);
    console_.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.f, juce::Font::plain));
    console_.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff111417));
    console_.setColour(juce::TextEditor::textColourId, juce::Colour(0xffb9c3cc));
    addAndMakeVisible(console_);

    refreshEffects();
    setResizable(true, true);
    setResizeLimits(980, 720, 2400, 1600);
    setSize(1060, 820);
    startTimerHz(30);
}

FunBoxEditor::~FunBoxEditor()
{
    stopTimer();
}

void FunBoxEditor::refreshEffects()
{
    effect_box_.clear(juce::dontSendNotification);
    auto names = proc_.effectNames();
    for(int i = 0; i < names.size(); i++)
        effect_box_.addItem(names[i], i + 1);
    effect_box_.setText(proc_.currentEffect(), juce::dontSendNotification);
    if(names.isEmpty())
        effect_box_.setTextWhenNothingSelected("No effects in " + proc_.buildDir().getFullPathName());
}

void FunBoxEditor::openInputFile(const juce::File& f)
{
    auto err = proc_.loadInputFile(f);
    if(err.isNotEmpty())
        proc_.appendConsole("[shell] " + err + "\n");
}

bool FunBoxEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for(auto& f : files)
        if(f.endsWithIgnoreCase(".wav") || f.endsWithIgnoreCase(".aif") || f.endsWithIgnoreCase(".aiff")
           || f.endsWithIgnoreCase(".flac") || f.endsWithIgnoreCase(".mp3"))
            return true;
    return false;
}

void FunBoxEditor::filesDropped(const juce::StringArray& files, int, int)
{
    if(!files.isEmpty())
        openInputFile(juce::File(files[0]));
}

void FunBoxEditor::timerCallback()
{
    pedal_.updateLeds();

    // Test hook: FB_SNAPSHOT=<file.png> saves an image of this window after 3 s
    if(auto* snap = std::getenv("FB_SNAPSHOT"); snap != nullptr && ++snapshot_ticks_ == 90)
    {
        juce::File out(snap);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), stream);
    }

    if(shown_effect_ != proc_.currentEffect())
    {
        shown_effect_ = proc_.currentEffect();
        pedal_.setEffectName(shown_effect_);
        pedal_.setLabels(proc_.labels());
        refreshEffects();
    }
    if(console_version_ != proc_.consoleVersion())
    {
        console_version_ = proc_.consoleVersion();
        console_.setText(proc_.consoleText(), false);
        console_.moveCaretToEnd();
    }

    auto file = proc_.inputFile();
    file_label_.setText(file.existsAsFile() ? file.getFileName() : "No file: the input is the host input",
                        juce::dontSendNotification);
    play_btn_.setToggleState(proc_.file_playing, juce::dontSendNotification);
    play_btn_.setEnabled(file.existsAsFile());

    juce::String clock;
    if(proc_.clock_mode == 0)
        clock = "No clock is sent.";
    else if(proc_.clock_active)
        clock = "Sending clock: " + juce::String(proc_.current_bpm.load(), 1) + " BPM";
    else
        clock = proc_.clock_mode == 1 ? "Waiting for the host transport (press Play in the DAW)."
                                      : "Stopped.";
    clock_info_.setText(clock, juce::dontSendNotification);
    bpm_.setEnabled(proc_.clock_mode == 2);

    status_label_.setText(proc_.isBuilding() ? "Building..." : proc_.status(), juce::dontSendNotification);
}

void FunBoxEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBg);
    g.setColour(kPanel);
    g.fillRect(getLocalBounds().removeFromTop(44));
}

void FunBoxEditor::resized()
{
    auto area = getLocalBounds();
    auto top  = area.removeFromTop(44).reduced(8, 8);
    effect_box_.setBounds(top.removeFromLeft(200));
    top.removeFromLeft(8);
    reload_btn_.setBounds(top.removeFromLeft(80));
    top.removeFromLeft(8);
    auto_rebuild_.setBounds(top.removeFromLeft(140));
    clear_btn_.setBounds(top.removeFromRight(110));
    top.removeFromRight(8);
    build_dir_btn_.setBounds(top.removeFromRight(120));

    console_.setBounds(area.removeFromBottom(150).reduced(8, 4));
    status_label_.setBounds(area.removeFromBottom(22).reduced(8, 0));

    pedal_.setBounds(area.removeFromLeft(500));
    auto side = area.reduced(16, 16);
    auto row  = [&side](int h) {
        auto r = side.removeFromTop(h);
        side.removeFromTop(6);
        return r;
    };
    input_title_.setBounds(row(22));
    drop_hint_.setBounds(row(36));
    file_label_.setBounds(row(22));
    {
        auto r = row(28);
        open_btn_.setBounds(r.removeFromLeft(150));
        r.removeFromLeft(8);
        play_btn_.setBounds(r.removeFromLeft(100));
    }
    gain_.setBounds(row(28));
    side.removeFromTop(14);
    clock_title_.setBounds(row(22));
    clock_box_.setBounds(row(26));
    bpm_.setBounds(row(28));
    clock_info_.setBounds(row(22));
    side.removeFromTop(14);
    exp_title_.setBounds(row(22));
    expression_.setBounds(row(28));
}
