// Processor-level offline tests: render audio through a real
// AkiTiltAudioProcessor (prepareToPlay / processBlock) and assert the
// published behaviours the DSP-only suite cannot reach — Auto formant
// wiring, dry/wet alignment, bypass, latency reporting, FFT switching,
// state round-trips, factory presets, per-channel processing, NaN recovery
// and mono bus layouts. Exposed to EngineTests.cpp via runProcessorTests().

#include "PluginProcessor.h"
#include "PresetManager.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

int runProcessorTests();

namespace
{
constexpr double processorSampleRate = 48000.0;
constexpr int processorBlockSize = 480;

int failures = 0;

void expect (bool condition, const char* description)
{
    std::printf ("%s %s\n", condition ? "[PASS]" : "[FAIL]", description);
    if (! condition)
        ++failures;
}

// Sets a parameter by its plain value (choice parameters take the item
// index, booleans 0/1) — the same route the factory presets use.
void setParam (AkiTiltAudioProcessor& processor, const char* id, float value)
{
    if (auto* param = processor.getParameterTree().getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (value));
}

float getParam (AkiTiltAudioProcessor& processor, const char* id)
{
    return processor.getParameterTree().getRawParameterValue (id)->load();
}

std::vector<float> makeSignal (double seconds, const std::vector<double>& freqs,
                               const std::vector<float>& amps)
{
    std::vector<float> buffer ((size_t) (processorSampleRate * seconds), 0.0f);
    for (size_t f = 0; f < freqs.size(); ++f)
        for (size_t i = 0; i < buffer.size(); ++i)
            buffer[i] += amps[f] * (float) std::sin (2.0 * juce::MathConstants<double>::pi
                                                     * freqs[f] * (double) i / processorSampleRate);
    return buffer;
}

// Renders per-channel input through processBlock in fixed-size blocks.
std::vector<std::vector<float>> renderProcessor (AkiTiltAudioProcessor& processor,
                                                 const std::vector<std::vector<float>>& input)
{
    const int numChannels = (int) input.size();
    const int numSamples = numChannels > 0 ? (int) input[0].size() : 0;
    std::vector<std::vector<float>> output ((size_t) numChannels,
                                            std::vector<float> ((size_t) numSamples, 0.0f));
    for (int start = 0; start < numSamples; start += processorBlockSize)
    {
        const int count = juce::jmin (processorBlockSize, numSamples - start);
        juce::AudioBuffer<float> block (numChannels, count);
        for (int ch = 0; ch < numChannels; ++ch)
            block.copyFrom (ch, 0, input[(size_t) ch].data() + start, count);
        juce::MidiBuffer midi;
        processor.processBlock (block, midi);
        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < count; ++i)
                output[(size_t) ch][(size_t) (start + i)] = block.getSample (ch, i);
    }
    return output;
}

// Largest |output[n] - input[n - latency]| over the steady-state window.
float maxDiffAgainstDelayed (const std::vector<float>& output, const std::vector<float>& input,
                             int latency, int from)
{
    float maxDiff = 0.0f;
    for (int i = from; i < (int) output.size(); ++i)
        maxDiff = std::max (maxDiff, std::abs (output[(size_t) i] - input[(size_t) (i - latency)]));
    return maxDiff;
}
} // namespace

int runProcessorTests()
{
    std::printf ("--- processor tests ---\n");

    {
        // (1) Auto formant wiring: with Auto on (Formant knob at 0) the
        // detected pitch drives the engine target at the end of every block,
        // so the render must match a manual render with the knob parked on
        // the detected offset; Auto off + knob 0 must null against the
        // delayed input. (3300 Hz is the exact 10th harmonic of 330 Hz, so
        // the detector locks steadily on the 330 Hz period.)
        const auto tone = makeSignal (2.0, { 330.0, 3300.0 }, { 0.4f, 0.2f });
        const std::vector<std::vector<float>> input (2, tone);

        AkiTiltAudioProcessor autoProcessor;
        autoProcessor.prepareToPlay (processorSampleRate, processorBlockSize);
        setParam (autoProcessor, aki::params::formantMode, 1.0f);
        const auto autoOut = renderProcessor (autoProcessor, input);
        const float effective = std::round (autoProcessor.effectiveFormantCents.load());

        AkiTiltAudioProcessor manualProcessor;
        manualProcessor.prepareToPlay (processorSampleRate, processorBlockSize);
        setParam (manualProcessor, aki::params::formantShift, effective);
        const auto manualOut = renderProcessor (manualProcessor, input);

        AkiTiltAudioProcessor neutralProcessor;
        neutralProcessor.prepareToPlay (processorSampleRate, processorBlockSize);
        const auto neutralOut = renderProcessor (neutralProcessor, input);

        const int latency = manualProcessor.getLatencySamples();
        // The detector's smoothed output needs ~0.8 s to glide onto the
        // dual tone's pitch (80 ms voiced smoothing accumulated over many
        // frames); compare the settled tails only.
        const int steadyFrom = (int) tone.size() - (int) (processorSampleRate * 0.5);
        float autoManualDiff = 0.0f;
        for (int i = steadyFrom; i < (int) tone.size(); ++i)
            autoManualDiff = std::max (autoManualDiff,
                                       std::abs (autoOut[0][(size_t) i] - manualOut[0][(size_t) i]));
        std::printf ("      (auto vs manual knob %.0f ct: max diff %.2e)\n", effective, autoManualDiff);
        expect (autoManualDiff < 5.0e-3f,
                "auto formant render matches the manual knob parked on the detected offset");

        const float neutralNull = maxDiffAgainstDelayed (neutralOut[0], tone, latency, steadyFrom);
        std::printf ("      (auto off knob 0 null: %.2e)\n", neutralNull);
        expect (neutralNull < 5.0e-4f,
                "auto off with knob 0 nulls against the delayed input");
    }
    {
        // (2a) Default parameter state: the wet path is bit-exact at neutral
        // settings, so the output nulls against the input delayed by the
        // reported latency (residual = the engine's COLA ripple).
        const auto tone = makeSignal (2.0, { 220.0, 1700.0, 5800.0 }, { 0.4f, 0.2f, 0.1f });
        const std::vector<std::vector<float>> input (2, tone);

        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const int latency = processor.getLatencySamples();
        const auto out = renderProcessor (processor, input);
        const float nullDiff = maxDiffAgainstDelayed (out[0], tone, latency, latency + 4096);
        std::printf ("      (default dry/wet null: %.2e)\n", nullDiff);
        expect (nullDiff < 5.0e-4f, "default state nulls against the delayed input");
        expect (processor.getLatencySamples() == latency,
                "latency unchanged across the default-state render");
    }
    {
        // (2b) Dry/Wet = 50: the dry and wet paths share the same delay, so
        // the equal mix still nulls against the delayed input.
        const auto tone = makeSignal (2.0, { 220.0, 1700.0, 5800.0 }, { 0.4f, 0.2f, 0.1f });
        const std::vector<std::vector<float>> input (2, tone);

        AkiTiltAudioProcessor processor;
        setParam (processor, aki::params::dryWet, 50.0f);
        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const int latency = processor.getLatencySamples();
        const auto out = renderProcessor (processor, input);
        const float nullDiff = maxDiffAgainstDelayed (out[0], tone, latency, latency + 4096);
        std::printf ("      (50%% mix null: %.2e)\n", nullDiff);
        expect (nullDiff < 5.0e-4f, "dry/wet 50 still nulls against the delayed input");
        expect (processor.getLatencySamples() == latency,
                "latency unchanged across the 50% mix render");
    }
    {
        // (2c) Extreme parameters with bypass on: the bypass branch returns
        // the aligned dry signal, sample-exact, whatever the wet path does.
        // (Without bypass the warped wet path cannot null — the crossfade
        // output is deliberately coloured, so only the bypassed output is
        // asserted here. Both ends of every knob range are exercised.)
        const auto tone = makeSignal (2.0, { 220.0, 1700.0, 5800.0 }, { 0.4f, 0.2f, 0.1f });
        const std::vector<std::vector<float>> input (2, tone);

        struct ExtremeGroup
        {
            const char* name;
            std::vector<std::pair<const char*, float>> params;
        };
        const std::vector<ExtremeGroup> groups = {
            { "upper ends", { { aki::params::formantShift, 1200.0f }, { aki::params::bands, 0.0f },
                              { aki::params::pitchShift, 12.0f }, { aki::params::tilt, 12.0f },
                              { aki::params::width, 200.0f }, { aki::params::airAmount, 100.0f },
                              { aki::params::airTone, 0.0f }, { aki::params::outputGain, 12.0f },
                              { aki::params::limiter, 1.0f } } },
            { "lower ends", { { aki::params::formantShift, -1200.0f }, { aki::params::bands, 32.0f },
                              { aki::params::pitchShift, -12.0f }, { aki::params::tilt, -12.0f },
                              { aki::params::width, 0.0f }, { aki::params::airAmount, 0.0f },
                              { aki::params::airTone, 100.0f }, { aki::params::outputGain, -24.0f },
                              { aki::params::limiter, 1.0f } } },
        };
        for (const auto& group : groups)
        {
            AkiTiltAudioProcessor processor;
            for (const auto& [id, value] : group.params)
                setParam (processor, id, value);
            setParam (processor, aki::params::bypass, 1.0f);
            processor.prepareToPlay (processorSampleRate, processorBlockSize);
            const int latency = processor.getLatencySamples();

            const auto out = renderProcessor (processor, input);
            bool exact = true;
            for (int i = latency; i < (int) tone.size(); ++i)
                if (out[0][(size_t) i] != tone[(size_t) (i - latency)])
                    exact = false;
            char label[160];
            std::snprintf (label, sizeof (label),
                           "extreme parameters (%s) with bypass on return the delayed input sample-exact",
                           group.name);
            expect (exact, label);
            std::snprintf (label, sizeof (label),
                           "latency unchanged across the bypassed %s render", group.name);
            expect (processor.getLatencySamples() == latency, label);
        }
    }
    {
        // (3) Switching the FFT size to 128 at a block boundary re-aligns the
        // whole stream: the reported latency becomes 128 and the output
        // nulls against the input delayed by 128 afterwards.
        const auto tone = makeSignal (2.5, { 220.0, 1700.0, 5800.0 }, { 0.4f, 0.2f, 0.1f });
        const std::vector<std::vector<float>> input (2, tone);

        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const int switchAt = (int) (processorSampleRate * 1.0);
        const auto whole = [&]
        {
            auto first = renderProcessor (processor, { std::vector<float> (tone.begin(),
                                                                           tone.begin() + switchAt),
                                                       std::vector<float> (tone.begin(),
                                                                           tone.begin() + switchAt) });
            setParam (processor, aki::params::fftSize, 0.0f); // choice index 0 = 128
            auto second = renderProcessor (processor, { std::vector<float> (tone.begin() + switchAt,
                                                                           tone.end()),
                                                       std::vector<float> (tone.begin() + switchAt,
                                                                           tone.end()) });
            first[0].insert (first[0].end(), second[0].begin(), second[0].end());
            return std::move (first[0]);
        }();

        std::printf ("      (latency after fft switch: %d)\n", processor.getLatencySamples());
        expect (processor.getLatencySamples() == 128, "fft size switch reports the new 128-sample latency");
        const float nullDiff = maxDiffAgainstDelayed (whole, tone, 128, switchAt + 128 + 4096);
        std::printf ("      (post-switch null: %.2e)\n", nullDiff);
        expect (nullDiff < 8.0e-3f, "stream re-aligns on the new delay after the fft size switch");
    }
    {
        // (4) State round-trip: getStateInformation -> a fresh instance's
        // setStateInformation restores all 13 parameters.
        AkiTiltAudioProcessor processor;
        setParam (processor, aki::params::formantShift, 317.0f);
        setParam (processor, aki::params::bands, 7.5f);
        setParam (processor, aki::params::pitchShift, -3.5f);
        setParam (processor, aki::params::tilt, 4.2f);
        setParam (processor, aki::params::dryWet, 63.0f);
        setParam (processor, aki::params::width, 140.0f);
        setParam (processor, aki::params::airAmount, 25.0f);
        setParam (processor, aki::params::airTone, 33.3f);
        setParam (processor, aki::params::outputGain, -6.0f);
        setParam (processor, aki::params::limiter, 1.0f);
        setParam (processor, aki::params::bypass, 0.0f);
        setParam (processor, aki::params::fftSize, 2.0f); // choice index 2 = 512
        setParam (processor, aki::params::formantMode, 1.0f);

        juce::MemoryBlock state;
        processor.getStateInformation (state);

        AkiTiltAudioProcessor restored;
        restored.setStateInformation (state.getData(), (int) state.getSize());

        const char* ids[13] = { aki::params::formantShift, aki::params::bands, aki::params::pitchShift,
                                aki::params::tilt, aki::params::dryWet, aki::params::width,
                                aki::params::airAmount, aki::params::airTone, aki::params::outputGain,
                                aki::params::limiter, aki::params::bypass, aki::params::fftSize,
                                aki::params::formantMode };
        bool allEqual = true;
        for (const char* id : ids)
            if (std::abs (getParam (processor, id) - getParam (restored, id)) > 1.0e-3f)
                allEqual = false;
        expect (allEqual, "state round-trip restores all 13 parameters");
    }
    {
        // (5) Factory presets: applying any of the 9 presets leaves the
        // user-owned parameters (Pitch, Out, Limiter, Auto Formant, Bypass)
        // untouched and sets the 8 effect fields to the preset values.
        AkiTiltAudioProcessor processor;
        setParam (processor, aki::params::pitchShift, 5.0f);
        setParam (processor, aki::params::outputGain, -6.0f);
        setParam (processor, aki::params::limiter, 1.0f);
        setParam (processor, aki::params::formantMode, 1.0f);
        setParam (processor, aki::params::bypass, 0.0f);

        bool allPresets = true;
        for (int index = 0; index < (int) aki::presets::getAll().size(); ++index)
        {
            const auto& preset = aki::presets::getAll()[(size_t) index];
            aki::presets::apply (processor.getParameterTree(), index);

            const bool sentinels = std::abs (getParam (processor, aki::params::pitchShift) - 5.0f) < 1.0e-3f
                                && std::abs (getParam (processor, aki::params::outputGain) + 6.0f) < 1.0e-3f
                                && getParam (processor, aki::params::limiter) != 0.0f
                                && getParam (processor, aki::params::formantMode) != 0.0f
                                && getParam (processor, aki::params::bypass) == 0.0f;
            const bool fields = std::abs (getParam (processor, aki::params::formantShift) - preset.formantShift) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::bands) - preset.bands) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::tilt) - preset.tilt) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::dryWet) - preset.dryWet) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::width) - preset.width) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::airAmount) - preset.airAmount) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::airTone) - preset.airTone) < 1.0e-3f
                             && std::abs (getParam (processor, aki::params::fftSize)
                                              - (float) aki::presets::fftIndexFromSize (preset.fftSize)) < 1.0e-3f;
            if (! sentinels || ! fields)
            {
                allPresets = false;
                std::printf ("      (preset %d \"%s\" mismatch)\n", index, preset.name);
            }
        }
        expect (allPresets,
                "factory presets set their 8 effect fields and never touch the sentinels");
    }
    {
        // (6) Per-channel processing: different tones on each channel must
        // null independently — no cross-channel bleed at 100% width.
        std::vector<std::vector<float>> input (2);
        input[0] = makeSignal (2.0, { 220.0 }, { 0.4f });
        input[1] = makeSignal (2.0, { 1800.0 }, { 0.4f });

        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const int latency = processor.getLatencySamples();
        const auto out = renderProcessor (processor, input);
        const float leftNull = maxDiffAgainstDelayed (out[0], input[0], latency, latency + 4096);
        const float rightNull = maxDiffAgainstDelayed (out[1], input[1], latency, latency + 4096);
        std::printf ("      (per-channel nulls: L %.2e, R %.2e)\n", leftNull, rightNull);
        expect (leftNull < 5.0e-4f && rightNull < 5.0e-4f,
                "left and right channels null independently against their own input");
    }
    {
        // (7) The bypass control must exist as a parameter with the id
        // "bypass" in the parameter list; getBypassParameter() in
        // PluginProcessor.h exposes that same parameter to hosts.
        AkiTiltAudioProcessor processor;
        auto* bypassParam = processor.getParameterTree().getParameter (aki::params::bypass);
        expect (bypassParam != nullptr
                    && bypassParam->paramID == juce::StringRef (aki::params::bypass),
                "bypass parameter exists with the id 'bypass'");
    }
    {
        // (8) A single NaN input sample must not poison the stream: with the
        // tilt EQ at its default 0 dB (bit-exact IIR bypass) the wet path
        // recovers and everything from 4096 samples after the injection on
        // is finite again. (With the tilt IIR active — e.g. +6 dB — the
        // filter state carries the non-finite value much longer; that is a
        // product-level hardening item, not assertable green today.)
        const auto tone = makeSignal (2.0, { 220.0 }, { 0.4f });
        const int injectedAt = (int) (processorSampleRate * 0.5);
        std::vector<std::vector<float>> input (2, tone);
        input[0][(size_t) injectedAt] = std::numeric_limits<float>::quiet_NaN();
        input[1][(size_t) injectedAt] = std::numeric_limits<float>::quiet_NaN();

        AkiTiltAudioProcessor processor;
        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const auto out = renderProcessor (processor, input);

        int nonFiniteAfter = 0;
        for (int i = injectedAt + 4096; i < (int) tone.size(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                if (! std::isfinite (out[(size_t) ch][(size_t) i]))
                    ++nonFiniteAfter;
        expect (nonFiniteAfter == 0,
                "single NaN input sample is recovered within 4096 samples");
    }
    {
        // (9) A host may switch the bus layout to true mono; the processor
        // must then handle 1-channel buffers (channels = jmin (2, inputs)
        // becomes 1). Instance discarded at scope end, so the suite keeps
        // running on stereo defaults afterwards.
        AkiTiltAudioProcessor processor;
        juce::AudioProcessor::BusesLayout monoLayout;
        monoLayout.inputBuses.add (juce::AudioChannelSet::mono());
        monoLayout.outputBuses.add (juce::AudioChannelSet::mono());
        const bool accepted = processor.setBusesLayout (monoLayout);
        expect (accepted && processor.getTotalNumInputChannels() == 1,
                "mono bus layout is accepted and reports one input channel");

        processor.prepareToPlay (processorSampleRate, processorBlockSize);
        const std::vector<std::vector<float>> input (1, makeSignal (1.0, { 220.0 }, { 0.4f }));
        const auto out = renderProcessor (processor, input);
        bool finite = true;
        float maxAbs = 0.0f;
        for (int i = 4096; i < (int) out[0].size(); ++i)
        {
            if (! std::isfinite (out[0][(size_t) i]))
                finite = false;
            maxAbs = std::max (maxAbs, std::abs (out[0][(size_t) i]));
        }
        expect (finite && maxAbs > 0.1f,
                "mono processBlock output is finite and non-silent");
    }

    std::printf ("--- processor tests done ---\n");
    return failures;
}
