#pragma once
#include "PluginProcessor.h"

// Mapa de zonas: horizontal = teclas, vertical = velocidad.
class ZoneMap : public juce::Component
{
public:
    void setInstrument (std::shared_ptr<const nocturne::Instrument> next)
    {
        instrument = std::move (next);
        repaint();
    }
    void paint (juce::Graphics&) override;

private:
    std::shared_ptr<const nocturne::Instrument> instrument;
};

// Foto del piano cargado, con su crédito. Ver "Fotos de los pianos" en el README.
class PianoPhoto : public juce::Component
{
public:
    // Devuelve true si hay una foto para esta librería.
    bool setSource (const juce::File& source);
    void paint (juce::Graphics&) override;

private:
    juce::File current;
    juce::Image image;
    juce::String credit;
};

class NocturneEditor : public juce::AudioProcessorEditor,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    explicit NocturneEditor (NocturneProcessor&);
    ~NocturneEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void refresh();
    void choose (bool folder);

    NocturneProcessor& sampler;
    juce::LookAndFeel_V4 look;
    juce::Label title, name, status, voices;
    juce::TextButton openSfz { "Abrir SFZ" }, openFolder { "Abrir carpeta" }, demo { "Piano de prueba" },
                     yamaha { "Yamaha C5" };
    ZoneMap zones;
    PianoPhoto photo;

    static constexpr int knobCount = 5;
    std::array<juce::Slider, knobCount> knobs;
    std::array<juce::Label, knobCount> knobLabels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, knobCount> attachments;

    juce::MidiKeyboardComponent keyboard;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NocturneEditor)
};
