// FunBox emulator: test of the plugin shell without an audio device.
// Creates the processor, loads effects, runs audio through processBlock (with the
// internal MIDI clock), checks the output and the LEDs, and saves an editor snapshot.
//   fbshelltest <build dir> <snapshot.png>
#include <JuceHeader.h>
#include "PluginProcessor.h"

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if(!ok)
        failures++;
}

static void setParam(FunBoxProcessor& p, const juce::String& id, float value01)
{
    p.params.getParameter(id)->setValueNotifyingHost(value01);
}

// Process `seconds` of a plucked test signal; returns rms of the output and counts LED 2 flashes
static double run(FunBoxProcessor& p, double rate, int block, double seconds, int& led2_flashes,
                  bool& finite)
{
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer         midi;
    double                   sum = 0;
    long                     n   = 0;
    float                    prev_led = 0.f;
    finite                            = true;
    led2_flashes                      = 0;
    static double t                   = 0;
    for(int b = 0; b < (int)(seconds * rate / block); b++)
    {
        for(int i = 0; i < block; i++, t += 1.0 / rate)
        {
            double tn = std::fmod(t, 0.5);
            float  v  = (float)(0.5 * std::exp(-tn * 6.0) * std::sin(2 * juce::MathConstants<double>::pi * 110.0 * tn));
            buf.setSample(0, i, v);
            buf.setSample(1, i, v);
        }
        p.processBlock(buf, midi);
        for(int c = 0; c < 2; c++)
            for(int i = 0; i < block; i++)
            {
                float v = buf.getSample(c, i);
                finite  = finite && std::isfinite(v);
                sum += v * v;
                n++;
            }
        float led = p.led(1);
        if(led > 0.9f && prev_led <= 0.9f)
            led2_flashes++;
        prev_led = led;
    }
    return std::sqrt(sum / juce::jmax(1L, n));
}

int main(int argc, char** argv)
{
    if(argc < 3)
    {
        std::printf("usage: fbshelltest <build dir> <snapshot.png>\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI init;
    auto proc = std::make_unique<FunBoxProcessor>();
    proc->setBuildDir(juce::File(argv[1]));
    check(proc->effectNames().contains("Granite"), "effect list contains Granite");

    const double rate  = 48000.0;
    const int    block = 64; // Small blocks: the test reads LED 2 once per block
    proc->setPlayConfigDetails(2, 2, rate, block);
    proc->prepareToPlay(rate, block);

    // Granite: Time 1/4, Density 1/16, Spray off, effect on, internal clock 120 BPM
    proc->loadEffect("Granite");
    check(proc->currentEffect() == "Granite", "Granite loaded: " + proc->status());
    setParam(*proc, "knob1", 0.5f);
    setParam(*proc, "knob2", 0.611f);
    setParam(*proc, "knob3", 0.2f);
    setParam(*proc, "knob4", 0.611f);
    setParam(*proc, "sw2", 0.f); // Left
    setParam(*proc, "sw3", 0.f); // Left = Spray off
    proc->clock_mode   = 2;
    proc->internal_bpm = 120.0;
    int  flashes = 0;
    bool finite  = true;
    run(*proc, rate, block, 0.2, flashes, finite);
    setParam(*proc, "fs1", 1.f); // Tap FS 1: effect on
    run(*proc, rate, block, 0.1, flashes, finite);
    setParam(*proc, "fs1", 0.f);
    run(*proc, rate, block, 1.0, flashes, finite); // Lock to the clock
    double rms = run(*proc, rate, block, 4.0, flashes, finite);
    check(finite && rms > 0.01, "Granite output finite and not silent (rms " + juce::String(rms, 4) + ")");
    // With MIDI clock support in Granite: 1/16 at 120 BPM = 8 grains per second
    auto granite_src = juce::File(argv[1]).getChildFile("../../software/Granite/granite.cpp");
    if(granite_src.loadFileAsString().contains("TimingClock"))
        check(flashes >= 28 && flashes <= 34, "Granite LED 2: " + juce::String(flashes) + " grain flashes in 4 s (expected about 32)");
    else
        std::printf("skip Granite clock check (this Granite version has no MIDI clock)\n");

    // A 32 kHz effect at a 44.1 kHz host: resampling
    proc->prepareToPlay(44100.0, block);
    proc->loadEffect("Saturn");
    check(proc->currentEffect() == "Saturn", "Saturn loaded: " + proc->status());
    setParam(*proc, "fs1", 1.f);
    run(*proc, 44100.0, block, 0.1, flashes, finite);
    setParam(*proc, "fs1", 0.f);
    rms = run(*proc, 44100.0, block, 2.0, flashes, finite);
    check(finite && rms > 0.01, "Saturn at 44.1 kHz host: finite, rms " + juce::String(rms, 4));

    // Reload (hot reload path) while the audio runs
    proc->prepareToPlay(rate, block);
    proc->loadEffect("Granite");
    run(*proc, rate, block, 0.5, flashes, finite);
    proc->reloadEffect();
    rms = run(*proc, rate, block, 1.0, flashes, finite);
    check(finite && proc->currentEffect() == "Granite", "reload while running");

    // Hot reload: a changed library is reloaded; a changed source starts a build
    {
        auto wait_for = [&](const juce::String& text, int ms) {
            for(int t = 0; t < ms / 50; t++)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
                if(proc->consoleText().contains(text))
                    return true;
            }
            return false;
        };
        proc->clearConsole();
        juce::File(argv[1]).getChildFile("effects/Granite.fbfx").setLastModificationTime(juce::Time::getCurrentTime());
        check(wait_for("Granite.fbfx changed: reload", 3000), "library changed -> reload");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(500); // the watcher takes its source snapshot
        proc->clearConsole();
        juce::File src = juce::File(argv[1]).getChildFile("../../software/Granite/granite.cpp");
        if(src.existsAsFile())
        {
            src.setLastModificationTime(juce::Time::getCurrentTime());
            check(wait_for("source changed: build Granite", 3000), "source changed -> build started");
            check(wait_for("[shell] build OK", 120000), "build finished OK");
        }
    }

    // Editor snapshot
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
        ed->setSize(1060, 820);
        // Let the editor timer pick up the effect name, labels and console
        for(int i = 0; i < 10; i++)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        }
        juce::File out(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), stream);
        check(out.getSize() > 1000, "editor snapshot " + out.getFullPathName());
    }

    std::printf("console:\n%s\n", proc->consoleText().toRawUTF8());
    proc.reset();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
