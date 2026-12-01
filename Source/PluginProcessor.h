#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Loader.h"

class NocturneProcessor : public juce::AudioProcessor,
                          public juce::ChangeBroadcaster
{
public:
    NocturneProcessor();
    ~NocturneProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Nocturne Sampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void loadAsync (const juce::File&); // un File vacío carga el piano de prueba
    std::shared_ptr<const nocturne::Instrument> getInstrument() const;
    juce::String getStatus() const;
    juce::File getSource() const; // vacío con el piano de prueba

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboardState;
    std::atomic<int> voiceCount { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void install (std::shared_ptr<const nocturne::Instrument>);

    nocturne::Engine engine;
    juce::SpinLock engineLock;

    mutable juce::CriticalSection infoLock;
    std::shared_ptr<const nocturne::Instrument> current;
    juce::String status, sourcePath;
    std::atomic<int> generation { 0 };

    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::Reverb reverb;
    juce::SmoothedValue<float> volume;
    double sampleRate = 44100.0;

    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NocturneProcessor)
};
