#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout NocturneProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto add = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> range,
                          float initial)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                                range, initial));
    };

    add ("volume",  "Volumen",    { -48.0f, 12.0f, 0.1f }, -6.0f);
    add ("attack",  "Ataque",     { 0.0f, 2.0f, 0.001f, 0.4f }, 0.0f);
    add ("release", "Release",    { 0.25f, 4.0f, 0.01f, 0.5f }, 1.0f);
    add ("tone",    "Brillo",     { 400.0f, 20000.0f, 1.0f, 0.35f }, 20000.0f);
    add ("reverb",  "Reverb",     { 0.0f, 1.0f, 0.01f }, 0.15f);
    return layout;
}

NocturneProcessor::NocturneProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Salida", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "NOCTURNE", createLayout())
{
    loadAsync ({});
}

NocturneProcessor::~NocturneProcessor()
{
    ++generation; // cancela la carga en curso
    pool.removeAllJobs (true, -1);
}

void NocturneProcessor::loadAsync (const juce::File& source)
{
    const int mine = ++generation;
    {
        const juce::ScopedLock sl (infoLock);
        status = "Cargando...";
    }
    sendChangeMessage();

    pool.addJob ([this, source, mine]
    {
        auto cancelled = [this, mine] { return generation.load() != mine; };
        if (cancelled()) return;

        nocturne::LoadResult result;
        try
        {
            if (source == juce::File()) result.instrument = nocturne::makeDemoInstrument();
            else                        result = nocturne::loadInstrument (source, cancelled);
        }
        catch (const std::bad_alloc&)
        {
            result.error = "No hay memoria suficiente para esta libreria.";
        }

        if (cancelled()) return;

        if (result.instrument != nullptr)
        {
            install (result.instrument);
            const juce::ScopedLock sl (infoLock);
            if (cancelled()) return;
            sourcePath = source.getFullPathName();
            status = juce::String ((int) result.instrument->regions.size()) + " zonas";
            if (! result.instrument->warnings.isEmpty())
                status << "  |  " << result.instrument->warnings.joinIntoString ("; ");
        }
        else
        {
            const juce::ScopedLock sl (infoLock);
            status = "Error: " + result.error;
        }
        sendChangeMessage();
    });
}

void NocturneProcessor::install (std::shared_ptr<const nocturne::Instrument> next)
{
    {
        const juce::ScopedLock sl (infoLock);
        current = next;
    }
    std::shared_ptr<const nocturne::Instrument> old;
    {
        const juce::SpinLock::ScopedLockType sl (engineLock);
        old = engine.setInstrument (std::move (next));
    }
    // "old" se libera aquí, fuera del hilo de audio.
}

std::shared_ptr<const nocturne::Instrument> NocturneProcessor::getInstrument() const
{
    const juce::ScopedLock sl (infoLock);
    return current;
}

juce::String NocturneProcessor::getStatus() const
{
    const juce::ScopedLock sl (infoLock);
    return status;
}

juce::File NocturneProcessor::getSource() const
{
    const juce::ScopedLock sl (infoLock);
    return juce::File::isAbsolutePath (sourcePath) ? juce::File (sourcePath) : juce::File();
}

void NocturneProcessor::prepareToPlay (double newRate, int blockSize)
{
    sampleRate = newRate;
    {
        const juce::SpinLock::ScopedLockType sl (engineLock);
        engine.prepare (newRate);
    }
    filter.prepare ({ newRate, (juce::uint32) juce::jmax (1, blockSize),
                      (juce::uint32) juce::jmax (1, getTotalNumOutputChannels()) });
    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    reverb.setSampleRate (newRate);
    reverb.reset();
    volume.reset (newRate, 0.02);
    volume.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (params.getRawParameterValue ("volume")->load()));
    keyboardState.reset();
}

bool NocturneProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void NocturneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int total = buffer.getNumSamples();
    if (total == 0 || buffer.getNumChannels() == 0) return;

    keyboardState.processNextMidiBuffer (midi, 0, total, true);
    auto value = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };

    {
        const juce::SpinLock::ScopedTryLockType sl (engineLock);
        if (sl.isLocked()) // solo falla mientras se cambia de instrumento
        {
            engine.setControls ({ value ("attack"), value ("release") });
            int position = 0;
            for (const auto event : midi)
            {
                const int at = juce::jlimit (position, total, event.samplePosition);
                if (at > position) engine.render (buffer, position, at - position);
                engine.handleMidi (event.getMessage());
                position = at;
            }
            if (position < total) engine.render (buffer, position, total - position);
            voiceCount = engine.activeVoices();
        }
    }

    filter.setCutoffFrequency (juce::jmin (value ("tone"), (float) sampleRate * 0.45f));
    juce::dsp::AudioBlock<float> block (buffer);
    filter.process (juce::dsp::ProcessContextReplacing<float> (block));

    const float amount = value ("reverb");
    juce::Reverb::Parameters rv;
    rv.roomSize = 0.72f;
    rv.damping = 0.45f;
    rv.width = 1.0f;
    rv.wetLevel = amount * 0.35f;
    rv.dryLevel = 0.5f; // juce::Reverb escala la señal seca x2
    reverb.setParameters (rv);
    if (buffer.getNumChannels() > 1)
        reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), total);
    else
        reverb.processMono (buffer.getWritePointer (0), total);

    volume.setTargetValue (juce::Decibels::decibelsToGain (value ("volume")));
    volume.applyGain (buffer, total);
}

void NocturneProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    auto state = params.copyState();
    {
        const juce::ScopedLock sl (infoLock);
        state.setProperty ("source", sourcePath, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destination);
}

void NocturneProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (params.state.getType())) return;

    auto state = juce::ValueTree::fromXml (*xml);
    const auto path = state.getProperty ("source").toString();
    params.replaceState (state);
    {
        // Se conserva la ruta aunque la librería falte, para no perderla al guardar.
        const juce::ScopedLock sl (infoLock);
        sourcePath = path;
    }
    loadAsync (juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File());
}

juce::AudioProcessorEditor* NocturneProcessor::createEditor() { return new NocturneEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NocturneProcessor(); }
