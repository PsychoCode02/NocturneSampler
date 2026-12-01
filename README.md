# Nocturne Sampler

Sampler propio en formato AU, VST3 y aplicación independiente (macOS).
Carga archivos SFZ y carpetas de audios. No abre formatos de Kontakt (NKI, NKC, NKR, NICNT).

## Compilar e instalar

Requiere las Command Line Tools de Apple, CMake y JUCE 9.0.6 en la carpeta `JUCE/`:

    git clone --depth 1 --branch 9.0.6 https://github.com/juce-framework/JUCE.git JUCE
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j 8

Los plugins se copian a `~/Library/Audio/Plug-Ins/`.
La app queda en `build/NocturneSampler_artefacts/Release/Standalone/`.

Pruebas del motor: ejecuta el binario `EngineTests` que está dentro de `build/`.

## Piano Yamaha C5

El botón "Yamaha C5" carga Salamander Grand Piano V3 desde
`~/Music/Nocturne Libraries/SalamanderGrandPiano/` (repositorio
`sfzinstruments/SalamanderGrandPiano`), usando el preset
`Yamaha C5 - Salamander (Nocturne).sfz`, una copia del SFZ principal con `amp_veltrack=73`.

Grabado por Alexander Holm. Licencia CC BY 3.0: da crédito al autor al compartir su sonido o la librería.

Solo carga la afinación Natural. No reproduce los ruidos de tecla, resonancias ni pedal de la librería.

## Nombres para cargar una carpeta

`Piano_C4.wav`, `Piano_C4_v60.wav`, `Piano_C4_v127_rr2.wav`

- Nota: `C4` (Do central = 60), `F#3`, `Bb2` o el número MIDI.
- `v60`: capa que llega hasta la velocidad 60.
- `rr2`: segunda toma alternada (round robin).
- Formatos: WAV, AIFF, FLAC y OGG. No incluye subcarpetas.

## Fotos de los pianos

La ventana muestra la foto guardada junto al SFZ (o dentro de la carpeta de audios):

1. `<nombre del preset>.jpg`, si existe.
2. Si no, `photo.jpg`.

También acepta `.jpeg` y `.png`. Para mostrar un crédito, añade un archivo de texto con el
mismo nombre terminado en `.credit.txt` (ej. `photo.credit.txt`).

## Limitaciones de la versión 0.1

- Las muestras se cargan completas en memoria, en 16 bits (máximo 2 GB); no hay lectura desde disco.
- Solo admite una parte de SFZ. No aplica filtros, LFO, efectos ni scripts por zona.
- No soporta zonas disparadas por CC (por ejemplo, ruidos de pedal).
- Un instrumento a la vez, salida estéreo.
- El proyecto guarda la ruta de la librería, no sus audios: no la muevas.

## Licencia

El código de Nocturne Sampler se distribuye bajo la [GNU AGPLv3](LICENSE).
La librería de piano no está incluida y tiene su propia licencia.

## Licencia de JUCE

JUCE se ofrece bajo AGPLv3 o licencia comercial. Revisa `JUCE/LICENSE.md` antes de distribuir la app.
