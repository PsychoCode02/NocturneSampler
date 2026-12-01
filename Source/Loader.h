#pragma once
#include "Engine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace nocturne
{
struct LoadResult
{
    std::shared_ptr<const Instrument> instrument; // nulo si falla
    juce::String error;
};

using ShouldCancel = std::function<bool()>;

// Acepta un archivo .sfz o una carpeta de audios con la nota en el nombre.
LoadResult loadInstrument (const juce::File&, const ShouldCancel& = {});

// Piano sintético incluido, para probar sin ninguna librería.
std::shared_ptr<const Instrument> makeDemoInstrument();

// "C4" -> 60, "A#3" -> 58, "60" -> 60. Devuelve -1 si no es una nota.
int parseNote (const juce::String&);
}
