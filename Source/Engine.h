#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace nocturne
{
struct Sample
{
    // 16 bits para gastar la mitad de memoria. En mono solo se usa channels[0].
    std::array<std::vector<juce::int16>, 2> channels;
    int numChannels = 1;
    int length = 0;
    double sampleRate = 44100.0;
};

struct Region
{
    std::shared_ptr<const Sample> sample;
    int loKey = 0, hiKey = 127, rootKey = 60;
    int loVel = 1, hiVel = 127;
    float volumeDb = 0.0f, pan = 0.0f;       // pan: -100..100
    float tuneCents = 0.0f, keytrack = 100.0f, velTrack = 100.0f;
    int offset = 0;
    bool loop = false, oneShot = false, releaseTrigger = false;
    int loopStart = 0, loopEnd = -1;         // loopEnd incluido
    int seqLength = 1, seqPosition = 1;
    float loRand = 0.0f, hiRand = 1.0f;
    float attack = 0.0f, decay = 0.0f, sustain = 1.0f, release = 0.4f;
    int group = 0, offBy = 0;
    struct CcRange { int cc, lo, hi; };
    std::vector<CcRange> ccRanges;
};

struct Instrument
{
    juce::String name;
    std::vector<Region> regions;
    juce::StringArray warnings;
};

struct Controls
{
    float attack = 0.0f;       // segundos que se suman al ataque de la zona
    float releaseScale = 1.0f; // multiplicador del release de la zona
};

class Engine
{
public:
    static constexpr int maxVoices = 128;

    Engine() { reset(); }

    void prepare (double newSampleRate) { outputRate = newSampleRate; reset(); }
    void reset();

    // El llamador debe impedir que render() se ejecute al mismo tiempo.
    // Devuelve el instrumento anterior para liberarlo fuera del hilo de audio.
    std::shared_ptr<const Instrument> setInstrument (std::shared_ptr<const Instrument>);

    void setControls (Controls c) { controls = c; }
    void handleMidi (const juce::MidiMessage&);
    void render (juce::AudioBuffer<float>&, int start, int num); // suma a la salida
    int activeVoices() const;

private:
    enum class Stage { idle, attack, decay, sustain, release };

    struct Voice
    {
        const Region* region = nullptr;
        Stage stage = Stage::idle;
        int note = 0;
        bool keyDown = false;
        double position = 0.0, ratio = 1.0;
        float gainL = 0.0f, gainR = 0.0f;
        float env = 0.0f, attackStep = 1.0f, decayCoef = 0.0f, releaseCoef = 0.0f;
        juce::uint64 age = 0;
    };

    void noteOn (int note, int velocity);
    void noteOff (int note);
    void releaseKey (int note);
    void startRegions (int note, int velocity, bool releaseTrigger);
    void startVoice (const Region&, int note, int velocity);
    void beginRelease (Voice&, float seconds);
    float timeCoef (float seconds) const;

    std::shared_ptr<const Instrument> instrument;
    std::array<Voice, maxVoices> voices;
    std::array<int, 128> ccValues {}, noteVelocity {}, roundRobin {};
    std::array<bool, 128> physicallyDown {}, sustained {};
    Controls controls;
    double outputRate = 44100.0;
    double bendRatio = 1.0;
    juce::uint64 counter = 0;
    juce::Random random;
};
}
