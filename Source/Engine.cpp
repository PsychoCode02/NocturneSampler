#include "Engine.h"
#include <cmath>

namespace nocturne
{
void Engine::reset()
{
    for (auto& v : voices) v = {};
    ccValues.fill (0);
    noteVelocity.fill (0);
    roundRobin.fill (0);
    physicallyDown.fill (false);
    sustained.fill (false);
    bendRatio = 1.0;
}

std::shared_ptr<const Instrument> Engine::setInstrument (std::shared_ptr<const Instrument> next)
{
    for (auto& v : voices) v = {};
    roundRobin.fill (0);
    sustained.fill (false);
    instrument.swap (next);
    return next;
}

int Engine::activeVoices() const
{
    int n = 0;
    for (auto& v : voices)
        if (v.stage != Stage::idle) ++n;
    return n;
}

void Engine::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())         noteOn (m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff())   noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())
        bendRatio = std::pow (2.0, (m.getPitchWheelValue() - 8192) / 8192.0 * 2.0 / 12.0);
    else if (m.isAllSoundOff())
    {
        for (auto& v : voices) v = {};
        sustained.fill (false);
        physicallyDown.fill (false);
    }
    else if (m.isAllNotesOff())
    {
        sustained.fill (false);
        physicallyDown.fill (false);
        for (auto& v : voices)
            if (v.stage != Stage::idle)
                beginRelease (v, v.region->release * controls.releaseScale);
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber(), value = m.getControllerValue();
        const bool wasDown = ccValues[64] >= 64;
        ccValues[(size_t) cc] = value;

        if (cc == 64 && wasDown && value < 64) // se suelta el pedal
            for (int note = 0; note < 128; ++note)
                if (sustained[(size_t) note])
                {
                    sustained[(size_t) note] = false;
                    releaseKey (note);
                }
    }
}

void Engine::noteOn (int note, int velocity)
{
    // Si la nota seguía sostenida por el pedal, la voz anterior se apaga suavemente.
    if (sustained[(size_t) note])
    {
        sustained[(size_t) note] = false;
        for (auto& v : voices)
            if (v.stage != Stage::idle && v.note == note && v.keyDown && ! v.region->oneShot)
            {
                v.keyDown = false;
                beginRelease (v, v.region->release * controls.releaseScale);
            }
    }

    physicallyDown[(size_t) note] = true;
    noteVelocity[(size_t) note] = velocity;
    startRegions (note, velocity, false);
}

void Engine::noteOff (int note)
{
    if (! physicallyDown[(size_t) note]) return;
    physicallyDown[(size_t) note] = false;

    if (ccValues[64] >= 64) sustained[(size_t) note] = true;
    else                    releaseKey (note);
}

void Engine::releaseKey (int note)
{
    if (physicallyDown[(size_t) note]) return;

    for (auto& v : voices)
        if (v.stage != Stage::idle && v.note == note && v.keyDown)
        {
            v.keyDown = false;
            if (! v.region->oneShot && ! v.region->releaseTrigger)
                beginRelease (v, v.region->release * controls.releaseScale);
        }

    startRegions (note, noteVelocity[(size_t) note], true);
}

void Engine::startRegions (int note, int velocity, bool releaseTrigger)
{
    if (instrument == nullptr || velocity <= 0) return;

    const float r = random.nextFloat();
    const int step = roundRobin[(size_t) note];
    bool matched = false;

    for (auto& region : instrument->regions)
    {
        if (region.releaseTrigger != releaseTrigger
            || note < region.loKey || note > region.hiKey
            || velocity < region.loVel || velocity > region.hiVel
            || r < region.loRand || (r >= region.hiRand && region.hiRand < 1.0f))
            continue;

        bool ccOk = true;
        for (auto& c : region.ccRanges)
            ccOk = ccOk && ccValues[(size_t) c.cc] >= c.lo && ccValues[(size_t) c.cc] <= c.hi;
        if (! ccOk) continue;

        matched = true;
        if (step % region.seqLength != region.seqPosition - 1) continue;

        startVoice (region, note, velocity);
    }

    if (matched && ! releaseTrigger)
        ++roundRobin[(size_t) note];
}

void Engine::startVoice (const Region& region, int note, int velocity)
{
    if (region.sample == nullptr || region.offset >= region.sample->length) return;

    const auto thisAge = ++counter;

    if (region.group != 0)
        for (auto& v : voices)
            if (v.stage != Stage::idle && v.region->offBy == region.group && v.note != note)
                beginRelease (v, 0.01f);

    // Voz libre; si no hay, la más silenciosa en release; si no, la más antigua.
    Voice* target = nullptr;
    for (auto& v : voices)
        if (v.stage == Stage::idle) { target = &v; break; }

    if (target == nullptr)
        for (auto& v : voices)
            if (v.stage == Stage::release && (target == nullptr || v.env < target->env))
                target = &v;

    if (target == nullptr)
    {
        target = &voices[0];
        for (auto& v : voices)
            if (v.age < target->age) target = &v;
    }

    Voice v;
    v.region = &region;
    v.note = note;
    v.keyDown = true;
    v.age = thisAge;
    v.position = region.offset;

    const double semitones = (note - region.rootKey) * (region.keytrack / 100.0)
                             + region.tuneCents / 100.0;
    v.ratio = std::pow (2.0, semitones / 12.0) * region.sample->sampleRate / outputRate;

    const float norm = (float) velocity / 127.0f;
    const float track = region.velTrack / 100.0f;
    const float velGain = juce::jlimit (0.0f, 1.0f, 1.0f - track + track * norm * norm);
    const float gain = juce::Decibels::decibelsToGain (region.volumeDb) * velGain;
    const float pan = juce::jlimit (-1.0f, 1.0f, region.pan / 100.0f);
    v.gainL = gain * juce::jmin (1.0f, 1.0f - pan);
    v.gainR = gain * juce::jmin (1.0f, 1.0f + pan);

    // 1 ms de ataque mínimo para evitar clics.
    const float attack = juce::jmax (0.001f, region.attack + controls.attack);
    v.stage = Stage::attack;
    v.attackStep = (float) (1.0 / (attack * outputRate));
    v.decayCoef = timeCoef (region.decay);

    *target = v;
}

// Coeficiente para caer unos 60 dB en el tiempo indicado.
float Engine::timeCoef (float seconds) const
{
    return (float) std::exp (-6.91 / (juce::jmax (0.005f, seconds) * outputRate));
}

void Engine::beginRelease (Voice& v, float seconds)
{
    v.stage = Stage::release;
    v.releaseCoef = timeCoef (seconds);
}

void Engine::render (juce::AudioBuffer<float>& out, int start, int num)
{
    if (out.getNumChannels() == 0) return;
    auto* left = out.getWritePointer (0, start);
    auto* right = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (v.stage == Stage::idle) continue;

        const auto& region = *v.region;
        const auto& sample = *region.sample;
        const juce::int16* inL = sample.channels[0].data();
        const juce::int16* inR = sample.channels[sample.numChannels > 1 ? 1 : 0].data();
        const int loopEnd = region.loopEnd < 0 ? sample.length - 1
                                               : juce::jmin (region.loopEnd, sample.length - 1);
        const bool looping = region.loop && loopEnd > region.loopStart;
        const double loopLength = loopEnd - region.loopStart + 1;

        for (int i = 0; i < num; ++i)
        {
            if (looping)
                while (v.position >= loopEnd + 1) v.position -= loopLength;

            const int index = (int) v.position;
            if (index >= sample.length) { v.stage = Stage::idle; break; }

            const float t = (float) (v.position - index);
            auto read = [&] (const juce::int16* d)
            {
                auto at = [&] (int k)
                {
                    if (looping && k > loopEnd) k -= (int) loopLength;
                    return k < sample.length ? (float) d[juce::jmax (0, k)] / 32768.0f : 0.0f;
                };
                const float a = at (index - 1), b = at (index), c = at (index + 1), e = at (index + 2);
                // Interpolación cúbica de Hermite.
                return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - e
                                                    + t * (3.0f * (b - c) + e - a)));
            };

            if (v.stage == Stage::attack)
            {
                v.env += v.attackStep;
                if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::decay; }
            }
            else if (v.stage == Stage::decay)
            {
                if (region.sustain >= 1.0f) v.stage = Stage::sustain;
                else
                {
                    v.env = region.sustain + (v.env - region.sustain) * v.decayCoef;
                    if (v.env - region.sustain < 0.0001f) { v.env = region.sustain; v.stage = Stage::sustain; }
                }
            }
            else if (v.stage == Stage::release)
            {
                v.env *= v.releaseCoef;
                if (v.env < 0.0001f) { v.stage = Stage::idle; break; }
            }

            const float l = read (inL) * v.env * v.gainL;
            const float r = read (inR) * v.env * v.gainR;
            if (right != nullptr) { left[i] += l; right[i] += r; }
            else                  left[i] += 0.5f * (l + r);

            v.position += v.ratio * bendRatio;
        }
    }
}
}
