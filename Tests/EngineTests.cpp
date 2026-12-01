#include "../Source/Loader.h"
#include <iostream>
#include <set>
#include <string>

using namespace nocturne;

static int failures = 0;

static void check (bool ok, const char* what)
{
    std::cout << (ok ? "  ok    " : "  FALLO ") << what << "\n";
    if (! ok) ++failures;
}

static float run (Engine& engine, double seconds)
{
    juce::AudioBuffer<float> buffer (2, 512);
    float peak = 0.0f;
    for (int done = 0; done < (int) (seconds * 44100.0); done += 512)
    {
        buffer.clear();
        engine.render (buffer, 0, 512);
        peak = juce::jmax (peak, buffer.getMagnitude (0, 512));
    }
    return peak;
}

static void writeWav (const juce::File& file)
{
    juce::AudioBuffer<float> audio (1, 44100);
    for (int i = 0; i < 44100; ++i)
        audio.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f));

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (44100.0)
                                                   .withNumChannels (1)
                                                   .withBitsPerSample (16));
    writer->writeFromAudioSampleBuffer (audio, 0, 44100);
}

// Carga una librería real y toca las 88 teclas a varias intensidades.
static int testLibrary (const juce::File& file)
{
    const auto started = juce::Time::getMillisecondCounterHiRes();
    auto result = loadInstrument (file);
    if (result.instrument == nullptr)
    {
        std::cout << "FALLO: " << result.error << "\n";
        return 1;
    }

    std::set<const Sample*> unique;
    double bytes = 0;
    for (auto& r : result.instrument->regions)
        if (unique.insert (r.sample.get()).second)
            bytes += (double) r.sample->length * r.sample->numChannels * sizeof (juce::int16);

    std::cout << "zonas: " << result.instrument->regions.size() << "  muestras: " << unique.size()
              << "  memoria: " << bytes / 1073741824.0 << " GB  carga: "
              << (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0 << " s\n";
    for (auto& w : result.instrument->warnings) std::cout << "aviso: " << w << "\n";

    Engine engine;
    engine.prepare (44100.0);
    engine.setInstrument (result.instrument);
    for (int velocity : { 20, 70, 127 })
    {
        int silent = 0, doubled = 0;
        float lowest = 10.0f;
        for (int note = 21; note <= 108; ++note)
        {
            engine.handleMidi (juce::MidiMessage::allSoundOff (1));
            engine.handleMidi (juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity));
            if (engine.activeVoices() > 1) ++doubled;
            const float peak = run (engine, 0.3);
            lowest = juce::jmin (lowest, peak);
            if (peak < 0.0005f) ++silent;
        }
        const auto label = "velocidad " + std::to_string (velocity) + ": suenan las 88 teclas, una voz cada una";
        check (silent == 0 && doubled == 0, label.c_str());
        std::cout << "       sin sonido: " << silent << "  dobles: " << doubled
                  << "  pico mas bajo: " << juce::Decibels::gainToDecibels (lowest) << " dB\n";
    }
    return failures;
}

int main (int argc, char** argv)
{
    if (argc > 1) return testLibrary (juce::File (juce::String::fromUTF8 (argv[1])));

    check (parseNote ("C4") == 60 && parseNote ("a#3") == 58 && parseNote ("Bb3") == 58
               && parseNote ("c-1") == 0 && parseNote ("piano") == -1,
           "nombres de notas");

    Engine engine;
    engine.prepare (44100.0);
    engine.setInstrument (makeDemoInstrument());

    engine.handleMidi (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100));
    const float loud = run (engine, 0.2);
    check (loud > 0.01f && loud < 1.0f, "el piano de prueba suena sin saturar");
    engine.handleMidi (juce::MidiMessage::noteOff (1, 60));
    run (engine, 1.0);
    check (engine.activeVoices() == 0, "la nota termina al soltar la tecla");

    engine.handleMidi (juce::MidiMessage::controllerEvent (1, 64, 127));
    engine.handleMidi (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90));
    engine.handleMidi (juce::MidiMessage::noteOff (1, 64));
    run (engine, 1.0);
    check (engine.activeVoices() == 1, "el pedal sostiene la nota");
    engine.handleMidi (juce::MidiMessage::controllerEvent (1, 64, 0));
    run (engine, 1.0);
    check (engine.activeVoices() == 0, "al soltar el pedal la nota termina");

    for (int note = 0; note < 128; ++note)
        engine.handleMidi (juce::MidiMessage::noteOn (1, note, (juce::uint8) 80));
    for (int note = 0; note < 128; ++note)
        engine.handleMidi (juce::MidiMessage::noteOn (1, note, (juce::uint8) 80));
    run (engine, 0.1);
    check (engine.activeVoices() <= Engine::maxVoices, "respeta el limite de voces");
    engine.handleMidi (juce::MidiMessage::allSoundOff (1));
    check (engine.activeVoices() == 0, "all sound off");

    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getNonexistentChildFile ("nocturne-test", "");
    dir.createDirectory();
    const auto samples = dir.getChildFile ("my samples");
    samples.createDirectory();
    writeWav (samples.getChildFile ("Piano_C3_v60.wav"));
    writeWav (samples.getChildFile ("Piano_C3_v127.wav"));
    writeWav (samples.getChildFile ("Piano_C5.wav"));

    auto folder = loadInstrument (samples);
    check (folder.instrument != nullptr && folder.instrument->regions.size() == 3, "carga una carpeta");
    if (folder.instrument != nullptr && folder.instrument->regions.size() == 3)
    {
        int low = 0, top = 0;
        for (auto& r : folder.instrument->regions)
        {
            if (r.rootKey == 48 && r.loVel == 1 && r.hiVel == 60 && r.hiKey == 60) ++low;
            if (r.rootKey == 48 && r.loVel == 61 && r.hiVel == 127) ++top;
        }
        check (low == 1 && top == 1, "reparte teclas y capas de velocidad");
    }

    const auto sfz = dir.getChildFile ("test.sfz");
    sfz.replaceWithText ("// comentario\n"
                         "#define $VOL -3\n"
                         "<control> default_path=my samples\\\n"
                         "<global> ampeg_release=0.8\n"
                         "<group> volume=$VOL lovel=1 hivel=127\n"
                         "<region> sample=Piano_C5.wav lokey=c4 hikey=c6 pitch_keycenter=c5\n"
                         "<region> sample=Piano_C3_v60.wav key=40 volume=-9 loop_mode=loop_continuous loop_start=10 loop_end=2000\n");
    auto loaded = loadInstrument (sfz);
    check (loaded.instrument != nullptr && loaded.instrument->regions.size() == 2, "carga un SFZ");
    if (loaded.instrument != nullptr && loaded.instrument->regions.size() == 2)
    {
        auto& a = loaded.instrument->regions[0];
        auto& b = loaded.instrument->regions[1];
        check (a.loKey == 60 && a.hiKey == 84 && a.rootKey == 72 && a.volumeDb == -3.0f
                   && a.release == 0.8f, "hereda opcodes y aplica #define");
        check (b.loKey == 40 && b.hiKey == 40 && b.rootKey == 40 && b.volumeDb == -9.0f && b.loop,
               "la zona tiene prioridad sobre el grupo");

        engine.setInstrument (loaded.instrument);
        engine.handleMidi (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100));
        run (engine, 2.0);
        check (engine.activeVoices() == 1, "el loop sigue sonando");
        engine.setInstrument (nullptr);
    }

    const auto switches = dir.getChildFile ("switch.sfz");
    switches.replaceWithText ("<global> sw_default=C0 key=60\n"
                              "<group> sw_last=C0\n<region> sample=my samples/Piano_C5.wav\n"
                              "<group> sw_last=C#0\n<region> sample=my samples/Piano_C5.wav\n");
    auto switched = loadInstrument (switches);
    check (switched.instrument != nullptr && switched.instrument->regions.size() == 1,
           "carga solo el keyswitch predeterminado");

    dir.getChildFile ("vel.txt").replaceWithText ("#define $VEL 127\n");
    dir.getChildFile ("zone.txt").replaceWithText ("<region> sample=my samples/Piano_C5.wav key=60 hivel=$VEL\n");
    const auto inlined = dir.getChildFile ("inline.sfz");
    inlined.replaceWithText ("<group> #include \"vel.txt\" lovel=5 #include \"zone.txt\"\n");
    auto included = loadInstrument (inlined);
    check (included.instrument != nullptr && included.instrument->regions.size() == 1
               && included.instrument->regions[0].loVel == 5, "varios #include en una linea");

    check (loadInstrument (dir.getChildFile ("no-existe.sfz")).instrument == nullptr, "informa errores");

    dir.deleteRecursively();
    std::cout << (failures == 0 ? "TODO OK\n" : "HAY FALLOS\n");
    return failures;
}
