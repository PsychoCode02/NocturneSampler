#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff12141c }, panel { 0xff1b1e2a }, accent { 0xffe0a458 },
                   textColour { 0xffe8e6e1 }, muted { 0xff8b8fa3 };
}

void ZoneMap::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (area, 8.0f);
    area = area.reduced (8.0f);

    g.setColour (muted.withAlpha (0.18f));
    for (int key = 0; key < 128; key += 12)
        g.drawVerticalLine ((int) (area.getX() + area.getWidth() * (float) key / 128.0f),
                            area.getY(), area.getBottom());

    if (instrument == nullptr) return;

    for (auto& r : instrument->regions)
    {
        if (r.releaseTrigger || r.hiKey < r.loKey || r.hiVel < r.loVel) continue;
        const float x = area.getX() + area.getWidth() * (float) juce::jlimit (0, 127, r.loKey) / 128.0f;
        const float w = area.getWidth() * (float) (juce::jlimit (0, 127, r.hiKey) - juce::jlimit (0, 127, r.loKey) + 1) / 128.0f;
        const float top = area.getBottom() - area.getHeight() * (float) juce::jlimit (1, 127, r.hiVel) / 127.0f;
        const float h = area.getHeight() * (float) (r.hiVel - r.loVel + 1) / 127.0f;
        const juce::Rectangle<float> zone (x, top, w, juce::jmin (h, area.getBottom() - top));
        g.setColour (accent.withAlpha (0.2f));
        g.fillRect (zone);
        g.setColour (accent.withAlpha (0.75f));
        g.drawRect (zone, 1.0f);
    }

    g.setColour (muted);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("MAPA DE ZONAS  (teclas / velocidad)", area.reduced (4.0f), juce::Justification::topLeft);
}

namespace
{
// "<preset>.jpg" gana sobre "photo.jpg", para dar fotos distintas a presets de una carpeta.
juce::File findPhoto (const juce::File& source)
{
    if (source == juce::File()) return {};
    const auto folder = source.isDirectory() ? source : source.getParentDirectory();

    juce::StringArray names;
    if (! source.isDirectory()) names.add (source.getFileNameWithoutExtension());
    names.add ("photo");

    for (auto& name : names)
        for (auto* extension : { ".jpg", ".jpeg", ".png" })
            if (const auto file = folder.getChildFile (name + extension); file.existsAsFile())
                return file;
    return {};
}
}

bool PianoPhoto::setSource (const juce::File& source)
{
    const auto file = findPhoto (source);
    if (file != current || ! image.isValid())
    {
        current = file;
        image = {};
        credit = {};
        if (file.existsAsFile() && file.getSize() < 20 * 1024 * 1024)
        {
            image = juce::ImageFileFormat::loadFrom (file);
            const auto text = file.getSiblingFile (file.getFileNameWithoutExtension() + ".credit.txt");
            if (text.existsAsFile() && text.getSize() < 4096)
                credit = text.loadFileAsString().trim();
        }
        repaint();
    }
    setVisible (image.isValid());
    return image.isValid();
}

void PianoPhoto::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (area, 8.0f);
    if (! image.isValid()) return;

    // La foto se muestra completa, sin recortar el instrumento.
    g.drawImage (image, area.reduced (6.0f), juce::RectanglePlacement::centred);

    if (credit.isNotEmpty())
    {
        auto strip = getLocalBounds().reduced (6).removeFromBottom (16);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRect (strip);
        g.setColour (textColour);
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (credit, strip.reduced (4, 0), juce::Justification::centredRight, 1);
    }
}

NocturneEditor::NocturneEditor (NocturneProcessor& p)
    : AudioProcessorEditor (p), sampler (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    look.setColour (juce::Slider::rotarySliderFillColourId, accent);
    look.setColour (juce::Slider::rotarySliderOutlineColourId, panel.brighter (0.2f));
    look.setColour (juce::Slider::thumbColourId, textColour);
    look.setColour (juce::Slider::textBoxTextColourId, textColour);
    look.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    look.setColour (juce::TextButton::buttonColourId, panel);
    look.setColour (juce::TextButton::textColourOffId, textColour);
    look.setColour (juce::Label::textColourId, textColour);
    setLookAndFeel (&look);

    auto label = [this] (juce::Label& l, float size, juce::Colour colour, juce::Justification just)
    {
        l.setFont (juce::FontOptions (size));
        l.setColour (juce::Label::textColourId, colour);
        l.setJustificationType (just);
        addAndMakeVisible (l);
    };
    label (title, 22.0f, accent, juce::Justification::centredLeft);
    label (name, 18.0f, textColour, juce::Justification::centredLeft);
    label (status, 13.0f, muted, juce::Justification::centredLeft);
    label (voices, 13.0f, muted, juce::Justification::centredRight);
    title.setText ("NOCTURNE", juce::dontSendNotification);

    for (auto* button : { &openSfz, &openFolder, &demo, &yamaha })
        addAndMakeVisible (*button);
    openSfz.onClick = [this] { choose (false); };
    openFolder.onClick = [this] { choose (true); };
    demo.onClick = [this] { sampler.loadAsync ({}); };

    const auto piano = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                           .getChildFile ("Music/Nocturne Libraries/SalamanderGrandPiano/"
                                          "Yamaha C5 - Salamander (Nocturne).sfz");
    yamaha.setEnabled (piano.existsAsFile());
    yamaha.setColour (juce::TextButton::buttonColourId, accent);
    yamaha.setColour (juce::TextButton::textColourOffId, background);
    yamaha.onClick = [this, piano] { sampler.loadAsync (piano); };

    addAndMakeVisible (zones);
    addChildComponent (photo);

    const char* ids[knobCount] = { "volume", "attack", "release", "tone", "reverb" };
    const char* names[knobCount] = { "VOLUMEN (dB)", "ATAQUE (s)", "RELEASE (x)", "BRILLO (Hz)", "REVERB" };
    for (size_t i = 0; i < knobCount; ++i)
    {
        knobs[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knobs[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
        addAndMakeVisible (knobs[i]);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            sampler.params, ids[i], knobs[i]);
        label (knobLabels[i], 11.0f, muted, juce::Justification::centred);
        knobLabels[i].setText (names[i], juce::dontSendNotification);
    }

    keyboard.setAvailableRange (21, 108); // las 88 teclas de un piano
    keyboard.setOctaveForMiddleC (4);
    addAndMakeVisible (keyboard);

    sampler.addChangeListener (this);
    setSize (900, 560);
    refresh();
    startTimerHz (10);
}

NocturneEditor::~NocturneEditor()
{
    sampler.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void NocturneEditor::refresh()
{
    auto instrument = sampler.getInstrument();
    name.setText (instrument != nullptr ? instrument->name : juce::String(), juce::dontSendNotification);
    status.setText (sampler.getStatus(), juce::dontSendNotification);
    status.setTooltip (sampler.getStatus());
    zones.setInstrument (std::move (instrument));
    photo.setSource (sampler.getSource());
    resized();
}

void NocturneEditor::timerCallback()
{
    voices.setText ("Voces: " + juce::String (sampler.voiceCount.load()), juce::dontSendNotification);
}

void NocturneEditor::choose (bool folder)
{
    chooser = std::make_unique<juce::FileChooser> (
        folder ? "Carpeta con audios (ej. Piano_C4.wav)" : "Elige un archivo SFZ",
        juce::File::getSpecialLocation (juce::File::userHomeDirectory),
        folder ? "" : "*.sfz");

    const int flags = juce::FileBrowserComponent::openMode
                      | (folder ? juce::FileBrowserComponent::canSelectDirectories
                                : juce::FileBrowserComponent::canSelectFiles);

    chooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        if (const auto file = fc.getResult(); file != juce::File())
            sampler.loadAsync (file);
    });
}

void NocturneEditor::paint (juce::Graphics& g) { g.fillAll (background); }

void NocturneEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    auto header = area.removeFromTop (34);
    title.setBounds (header.removeFromLeft (180));
    yamaha.setBounds (header.removeFromRight (110));
    header.removeFromRight (8);
    demo.setBounds (header.removeFromRight (130));
    header.removeFromRight (8);
    openFolder.setBounds (header.removeFromRight (120));
    header.removeFromRight (8);
    openSfz.setBounds (header.removeFromRight (110));

    area.removeFromTop (10);
    name.setBounds (area.removeFromTop (24));
    auto info = area.removeFromTop (20);
    voices.setBounds (info.removeFromRight (90));
    status.setBounds (info);
    area.removeFromTop (10);

    keyboard.setBounds (area.removeFromBottom (100));
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 52.0f); // 52 teclas blancas
    area.removeFromBottom (12);

    auto controls = area.removeFromBottom (122);
    const int width = controls.getWidth() / knobCount;
    for (size_t i = 0; i < knobCount; ++i)
    {
        auto cell = controls.removeFromLeft (width);
        knobLabels[i].setBounds (cell.removeFromTop (18));
        knobs[i].setBounds (cell);
    }
    area.removeFromBottom (10);
    if (photo.isVisible())
    {
        photo.setBounds (area.removeFromLeft (area.getWidth() * 45 / 100));
        area.removeFromLeft (10);
    }
    zones.setBounds (area);
}
