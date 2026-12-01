#include "Loader.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace nocturne
{
namespace
{
constexpr juce::int64 maxMemoryBytes = (juce::int64) 2 * 1024 * 1024 * 1024;
constexpr int maxTextLength = 8 * 1024 * 1024;

struct SampleCache
{
    juce::AudioFormatManager formats;
    std::map<juce::String, std::shared_ptr<const Sample>> samples;
    juce::int64 bytes = 0;

    SampleCache() { formats.registerBasicFormats(); }

    std::shared_ptr<const Sample> get (const juce::File& file, juce::String& error)
    {
        const auto key = file.getFullPathName();
        if (auto found = samples.find (key); found != samples.end()) return found->second;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0
            || reader->numChannels == 0)
        {
            error = "No se pudo leer el audio: " + file.getFileName();
            return nullptr;
        }

        const int channels = juce::jmin (2, (int) reader->numChannels);
        const auto frames = reader->lengthInSamples;
        if (frames > (maxMemoryBytes - bytes) / (channels * (juce::int64) sizeof (juce::int16)))
        {
            error = "La libreria supera el limite de 2 GB en memoria.";
            return nullptr;
        }

        auto sample = std::make_shared<Sample>();
        sample->length = (int) frames;
        sample->sampleRate = reader->sampleRate;
        sample->numChannels = channels;
        for (int c = 0; c < channels; ++c)
            sample->channels[(size_t) c].resize ((size_t) sample->length);

        juce::AudioBuffer<float> block (channels, 65536);
        for (int done = 0; done < sample->length;)
        {
            const int count = juce::jmin (block.getNumSamples(), sample->length - done);
            if (! reader->read (&block, 0, count, done, true, true))
            {
                error = "Error al leer: " + file.getFileName();
                return nullptr;
            }
            for (int c = 0; c < channels; ++c)
            {
                const auto* in = block.getReadPointer (c);
                auto* to = sample->channels[(size_t) c].data() + done;
                for (int i = 0; i < count; ++i)
                    to[i] = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (in[i] * 32768.0f));
            }
            done += count;
        }

        bytes += frames * channels * (juce::int64) sizeof (juce::int16);
        samples[key] = sample;
        return sample;
    }
};

using Opcodes = std::map<juce::String, juce::String>;

bool isWordChar (juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit (c) || c == '_' || c == '$';
}

juce::String stripComments (const juce::String& text)
{
    juce::String noBlocks;
    int from = 0;
    for (;;)
    {
        const int open = text.indexOf (from, "/*");
        // "/*" solo abre un comentario al inicio o tras un espacio, no dentro de una ruta.
        if (open < 0) break;
        if (open > 0 && ! juce::CharacterFunctions::isWhitespace (text[open - 1]))
        {
            noBlocks << text.substring (from, open + 2);
            from = open + 2;
            continue;
        }
        const int close = text.indexOf (open + 2, "*/");
        noBlocks << text.substring (from, open) << " ";
        if (close < 0) { from = text.length(); break; }
        from = close + 2;
    }
    noBlocks << text.substring (from);

    juce::StringArray lines;
    lines.addLines (noBlocks);
    for (auto& line : lines)
        if (const int c = line.indexOf ("//"); c >= 0)
            line = line.substring (0, c);
    return lines.joinIntoString ("\n");
}

// Expande #define e #include.
bool preprocess (const juce::File& file, const juce::File& root, Opcodes& defines,
                 juce::String& out, int depth, juce::String& error)
{
    if (depth > 8 || ! file.existsAsFile() || file.getSize() > maxTextLength)
    {
        error = "No se pudo abrir el SFZ: " + file.getFileName();
        return false;
    }

    juce::StringArray lines;
    lines.addLines (stripComments (file.loadFileAsString()));

    for (auto line : lines)
    {
        const auto trimmed = line.trim();
        if (trimmed.startsWith ("#define "))
        {
            auto tokens = juce::StringArray::fromTokens (trimmed, " \t", "");
            tokens.removeEmptyStrings();
            if (tokens.size() >= 3 && tokens[1].startsWithChar ('$'))
                defines[tokens[1]] = tokens[2];
            continue;
        }

        // Puede haber varios #include en cualquier parte de la línea. Cada tramo se
        // expande después de procesar el include anterior, que puede redefinir variables.
        auto expand = [&defines] (juce::String part)
        {
            // Nombres largos primero, para que $AB no se confunda con $A.
            std::vector<std::pair<juce::String, juce::String>> sorted (defines.begin(), defines.end());
            std::sort (sorted.begin(), sorted.end(),
                       [] (auto& x, auto& y) { return x.first.length() > y.first.length(); });
            for (auto& d : sorted) part = part.replace (d.first, d.second);
            return part;
        };

        while (line.contains ("#include"))
        {
            const int at = line.indexOf ("#include");
            const int open = line.indexOfChar (at, '"');
            const int close = open < 0 ? -1 : line.indexOfChar (open + 1, '"');
            if (close < 0)
            {
                error = "#include mal escrito en " + file.getFileName();
                return false;
            }

            out << expand (line.substring (0, at)) << "\n";
            const auto path = expand (line.substring (open + 1, close)).replaceCharacter ('\\', '/');
            if (! preprocess (root.getChildFile (path), root, defines, out, depth + 1, error))
                return false;
            line = line.substring (close + 1);
        }

        out << expand (line) << "\n";
        if (out.length() > maxTextLength)
        {
            error = "El SFZ es demasiado grande.";
            return false;
        }
    }
    return true;
}

// Lee "opcode=valor ..." de una línea. Los valores pueden tener espacios.
void parseOpcodes (const juce::String& text, Opcodes& into)
{
    std::vector<std::pair<int, int>> keys; // inicio de la clave, posición del '='
    for (int i = 0; i < text.length(); ++i)
        if (text[i] == '=')
        {
            int s = i;
            while (s > 0 && isWordChar (text[s - 1])) --s;
            if (s < i && (s == 0 || juce::CharacterFunctions::isWhitespace (text[s - 1])))
                keys.push_back ({ s, i });
        }

    for (size_t k = 0; k < keys.size(); ++k)
    {
        const int end = k + 1 < keys.size() ? keys[k + 1].first : text.length();
        into[text.substring (keys[k].first, keys[k].second).toLowerCase()]
            = text.substring (keys[k].second + 1, end).trim();
    }
}

bool buildRegion (const Opcodes& ops, const juce::File& root, const juce::String& defaultPath,
                  SampleCache& cache, Region& r, std::set<juce::String>& ignored,
                  juce::StringArray& warnings, juce::String& error)
{
    juce::String samplePath;

    for (auto& [key, value] : ops)
    {
        const float f = value.getFloatValue();
        const int i = value.getIntValue();
        auto note = [&text = value, i] { const int n = parseNote (text); return n < 0 ? i : n; };

        if (key == "sample")                 samplePath = value;
        else if (key == "key")               continue; // se aplica después
        else if (key == "lokey")             r.loKey = note();
        else if (key == "hikey")             r.hiKey = note();
        else if (key == "pitch_keycenter")   continue;
        else if (key == "lovel")             r.loVel = i;
        else if (key == "hivel")             r.hiVel = i;
        else if (key == "volume")            r.volumeDb = juce::jlimit (-96.0f, 24.0f, f);
        else if (key == "pan")               r.pan = f;
        else if (key == "tune")              r.tuneCents += f;
        else if (key == "transpose")         r.tuneCents += 100.0f * f;
        else if (key == "pitch_keytrack")    r.keytrack = f;
        else if (key == "amp_veltrack")      r.velTrack = f;
        else if (key == "offset")            r.offset = juce::jmax (0, i);
        else if (key == "loop_mode")
        {
            r.loop = value == "loop_continuous" || value == "loop_sustain";
            r.oneShot = value == "one_shot";
        }
        else if (key == "loop_start")        r.loopStart = juce::jmax (0, i);
        else if (key == "loop_end")          r.loopEnd = i;
        else if (key == "trigger")
        {
            if (value == "release")          r.releaseTrigger = true;
            else if (value != "attack")      return false; // first/legato: no soportado
        }
        else if (key == "seq_length")        r.seqLength = juce::jmax (1, i);
        else if (key == "seq_position")      r.seqPosition = juce::jmax (1, i);
        else if (key == "lorand")            r.loRand = f;
        else if (key == "hirand")            r.hiRand = f;
        else if (key == "ampeg_attack")      r.attack = juce::jlimit (0.0f, 30.0f, f);
        else if (key == "ampeg_decay")       r.decay = juce::jlimit (0.0f, 100.0f, f);
        else if (key == "ampeg_sustain")     r.sustain = juce::jlimit (0.0f, 1.0f, f / 100.0f);
        else if (key == "ampeg_release")     r.release = juce::jlimit (0.0f, 30.0f, f);
        else if (key == "group")             r.group = i;
        else if (key == "off_by")            r.offBy = i;
        else if (key.startsWith ("on_locc") || key.startsWith ("on_hicc"))
            return false; // zonas disparadas por CC (ruidos de pedal): no soportadas
        else if (key.startsWith ("locc") || key.startsWith ("hicc"))
        {
            const int cc = key.substring (4).getIntValue();
            if (cc < 0 || cc > 127) continue;
            auto it = std::find_if (r.ccRanges.begin(), r.ccRanges.end(),
                                    [cc] (auto& c) { return c.cc == cc; });
            if (it == r.ccRanges.end()) it = r.ccRanges.insert (it, { cc, 0, 127 });
            (key.startsWith ("lo") ? it->lo : it->hi) = i;
        }
        else ignored.insert (key);
    }

    auto noteOpcode = [&ops] (const char* name)
    {
        auto it = ops.find (name);
        if (it == ops.end()) return -1;
        const int n = parseNote (it->second);
        return n < 0 ? it->second.getIntValue() : n;
    };

    if (const int k = noteOpcode ("key"); k >= 0)
    {
        if (ops.count ("lokey") == 0) r.loKey = k;
        if (ops.count ("hikey") == 0) r.hiKey = k;
        r.rootKey = k;
    }
    if (const int k = noteOpcode ("pitch_keycenter"); k >= 0) r.rootKey = k;

    if (r.releaseTrigger && ops.count ("rt_decay") != 0)
    {
        ignored.insert ("rt_decay");
        return false;
    }

    if (samplePath.isEmpty() || samplePath.startsWithChar ('*')) return false;

    const auto file = root.getChildFile ((defaultPath + samplePath).replaceCharacter ('\\', '/'));
    juce::String sampleError;
    r.sample = cache.get (file, sampleError);
    if (r.sample == nullptr)
    {
        if (sampleError.contains ("limite")) error = sampleError;
        else warnings.addIfNotAlreadyThere (sampleError);
        return false;
    }
    return true;
}

LoadResult loadSfz (const juce::File& file, const ShouldCancel& cancel)
{
    LoadResult result;
    Opcodes defines;
    juce::String text;
    if (! preprocess (file, file.getParentDirectory(), defines, text, 0, result.error))
        return result;

    auto instrument = std::make_shared<Instrument>();
    instrument->name = file.getFileNameWithoutExtension();

    SampleCache cache;
    std::set<juce::String> ignored;
    Opcodes control, global, master, group, region;
    Opcodes* current = nullptr;
    bool inRegion = false;

    auto finishRegion = [&]
    {
        if (! inRegion) return;
        inRegion = false;

        Opcodes merged = region; // insert() no reemplaza: gana el nivel más específico
        for (auto* level : { &group, &master, &global })
            merged.insert (level->begin(), level->end());

        // Keyswitches: aún no se pueden cambiar al tocar; solo se carga el predeterminado.
        if (merged.count ("sw_last") != 0 && merged.count ("sw_default") != 0
            && parseNote (merged["sw_last"]) != parseNote (merged["sw_default"]))
            return;

        Region r;
        if (buildRegion (merged, file.getParentDirectory(), control["default_path"], cache, r,
                         ignored, instrument->warnings, result.error))
            instrument->regions.push_back (std::move (r));
    };

    juce::StringArray lines;
    lines.addLines (text);

    for (auto line : lines)
    {
        while (line.isNotEmpty())
        {
            const int open = line.indexOfChar ('<');
            const auto before = open < 0 ? line : line.substring (0, open);
            if (current != nullptr) parseOpcodes (before, *current);
            if (open < 0) break;

            const int close = line.indexOfChar (open, '>');
            if (close < 0) break;
            const auto header = line.substring (open + 1, close).toLowerCase();
            line = line.substring (close + 1);

            finishRegion();
            if (cancel && cancel()) { result.error = "Carga cancelada."; return result; }
            if (result.error.isNotEmpty()) return result;

            if (header == "control")     { current = &control; }
            else if (header == "global") { global.clear(); master.clear(); group.clear(); current = &global; }
            else if (header == "master") { master.clear(); group.clear(); current = &master; }
            else if (header == "group")  { group.clear(); current = &group; }
            else if (header == "region") { region.clear(); inRegion = true; current = &region; }
            else current = nullptr;
        }
    }
    finishRegion();
    if (result.error.isNotEmpty()) return result;

    if (instrument->regions.empty())
    {
        result.error = instrument->warnings.isEmpty() ? juce::String ("El SFZ no tiene zonas compatibles.")
                                                      : instrument->warnings[0];
        return result;
    }

    if (! ignored.empty())
        instrument->warnings.add (juce::String ((int) ignored.size()) + " opcodes SFZ sin soporte");

    result.instrument = instrument;
    return result;
}

LoadResult loadFolder (const juce::File& folder, const ShouldCancel& cancel)
{
    LoadResult result;
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    files.sort();

    struct Entry { juce::File file; int note, vel, rr; };
    std::vector<Entry> entries;
    int skipped = 0;

    for (auto& f : files)
    {
        auto tokens = juce::StringArray::fromTokens (f.getFileNameWithoutExtension(), "_- .", "");
        tokens.removeEmptyStrings();

        Entry e { f, -1, 127, 1 };
        int number = -1;
        for (auto& token : tokens)
        {
            const auto t = token.toLowerCase();
            const auto rest = [&t] (int n) { return t.substring (n); };
            auto digits = [] (const juce::String& s) { return s.isNotEmpty() && s.containsOnly ("0123456789"); };

            if (t.startsWith ("rr") && digits (rest (2)))     e.rr = juce::jmax (1, rest (2).getIntValue());
            else if (t.startsWith ("v") && digits (rest (1))) e.vel = juce::jlimit (1, 127, rest (1).getIntValue());
            else if (digits (t))                              number = t.getIntValue();
            else if (const int n = parseNote (token); n >= 0) e.note = n;
        }
        // Un número suelto solo cuenta como nota MIDI si no hay nombre de nota.
        if (e.note < 0 && number >= 12 && number <= 127) e.note = number;

        if (e.note >= 0) entries.push_back (e);
        else ++skipped;
    }

    if (entries.empty())
    {
        result.error = "No encontre audios con la nota en el nombre (ej. Piano_C4.wav).";
        return result;
    }

    std::set<int> roots, velocities;
    std::map<std::pair<int, int>, std::set<int>> robins; // (nota, velocidad)
    for (auto& e : entries)
    {
        roots.insert (e.note);
        robins[{ e.note, e.vel }].insert (e.rr);
    }

    auto instrument = std::make_shared<Instrument>();
    instrument->name = folder.getFileName();
    SampleCache cache;

    for (auto& e : entries)
    {
        if (cancel && cancel()) { result.error = "Carga cancelada."; return result; }

        Region r;
        juce::String error;
        r.sample = cache.get (e.file, error);
        if (r.sample == nullptr)
        {
            if (error.contains ("limite")) { result.error = error; return result; }
            instrument->warnings.add (error);
            continue;
        }

        // Cada nota raíz cubre hasta la mitad de la distancia a sus vecinas.
        const auto it = roots.find (e.note);
        r.rootKey = e.note;
        r.loKey = it == roots.begin() ? 0 : (*std::prev (it) + e.note) / 2 + 1;
        r.hiKey = std::next (it) == roots.end() ? 127 : (e.note + *std::next (it)) / 2;

        // "v90" es el límite superior de la capa; la capa más alta llega a 127.
        r.loVel = 1;
        r.hiVel = e.vel;
        bool higherLayer = false;
        for (auto& [key, unused] : robins)
            if (key.first == e.note)
            {
                if (key.second < e.vel) r.loVel = juce::jmax (r.loVel, key.second + 1);
                if (key.second > e.vel) higherLayer = true;
            }
        if (! higherLayer) r.hiVel = 127;

        const auto& set = robins[{ e.note, e.vel }];
        r.seqLength = (int) set.size();
        r.seqPosition = 1 + (int) std::distance (set.begin(), set.find (e.rr));
        r.release = 0.4f;
        instrument->regions.push_back (std::move (r));
    }

    if (instrument->regions.empty())
    {
        result.error = "No se pudo leer ningun audio.";
        return result;
    }
    if (skipped > 0)
        instrument->warnings.add (juce::String (skipped) + " archivos sin nota omitidos");

    result.instrument = instrument;
    return result;
}
}

int parseNote (const juce::String& text)
{
    const auto s = text.trim().toLowerCase();
    if (s.isEmpty()) return -1;

    if (s.containsOnly ("0123456789"))
    {
        const int n = s.getIntValue();
        return n <= 127 ? n : -1;
    }

    static const int base[] = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const auto letter = s[0];
    if (letter < 'a' || letter > 'g') return -1;

    int note = base[letter - 'a'], pos = 1;
    if (s[pos] == '#')      { ++note; ++pos; }
    else if (s[pos] == 'b') { --note; ++pos; }

    const auto octave = s.substring (pos);
    const auto digits = octave.startsWithChar ('-') ? octave.substring (1) : octave;
    if (digits.length() != 1 || ! digits.containsOnly ("0123456789")) return -1;

    const int midi = (octave.getIntValue() + 1) * 12 + note; // C4 = 60
    return midi >= 0 && midi <= 127 ? midi : -1;
}

LoadResult loadInstrument (const juce::File& source, const ShouldCancel& cancel)
{
    if (source.isDirectory())              return loadFolder (source, cancel);
    if (source.hasFileExtension ("sfz"))   return loadSfz (source, cancel);
    return { nullptr, "Formato no compatible. Usa un .sfz o una carpeta de audios." };
}

std::shared_ptr<const Instrument> makeDemoInstrument()
{
    auto instrument = std::make_shared<Instrument>();
    instrument->name = "Piano de prueba (sintetico)";

    constexpr double rate = 44100.0;
    constexpr int length = (int) (rate * 6.0);

    for (int root = 24; root <= 108; root += 6)
    {
        auto sample = std::make_shared<Sample>();
        sample->sampleRate = rate;
        sample->length = length;
        std::vector<float> out ((size_t) length, 0.0f);
        const double f0 = 440.0 * std::pow (2.0, (root - 69) / 12.0);

        // Suma de armónicos: los agudos decaen antes que los graves.
        for (int h = 1; h <= 10; ++h)
        {
            const double freq = f0 * h * std::sqrt (1.0 + 0.0004 * h * h);
            if (freq > rate * 0.45) break;
            const double amp = 0.22 / std::pow ((double) h, 1.4);
            const double decay = (0.55 + 0.35 * h) * std::sqrt (f0 / 261.6);
            const double step = juce::MathConstants<double>::twoPi * freq / rate;

            for (int i = 0; i < length; ++i)
                out[(size_t) i] += (float) (amp * std::exp (-decay * i / rate) * std::sin (step * i));
        }

        for (int i = 0; i < 2205; ++i) // fundido final de 50 ms
            out[(size_t) (length - 1 - i)] *= (float) i / 2205.0f;

        sample->channels[0].resize ((size_t) length);
        for (size_t i = 0; i < out.size(); ++i)
            sample->channels[0][i] = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (out[i] * 32767.0f));

        Region r;
        r.sample = sample;
        r.rootKey = root;
        r.loKey = root == 24 ? 0 : root - 2;
        r.hiKey = root == 108 ? 127 : root + 3;
        r.velTrack = 90.0f;
        r.release = 0.35f;
        instrument->regions.push_back (std::move (r));
    }
    return instrument;
}
}
