#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class SPCPlayEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit SPCPlayEditor(SPCPlayProcessor&);
    ~SPCPlayEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshPortList();
    void refreshMidiList();
    void populateVoiceCombo(const juce::String& spcPath);

    SPCPlayProcessor& processor;

    // --- シリアル接続 ---
    juce::Label      labelPort    { {}, "COM Port:" };
    juce::ComboBox   comboPort;
    juce::TextButton btnRefresh   { "Refresh" };
    juce::TextButton btnConnect   { "Connect" };
    juce::Label      labelStatus  { {}, "Disconnected" };

    // --- MIDI デバイス ---
    juce::Label      labelMidi       { {}, "MIDI In:" };
    juce::ComboBox   comboMidi;
    juce::TextButton btnMidiRefresh  { "Refresh" };
    juce::TextButton btnMidiOpen     { "Open" };
    juce::Label      labelMidiStatus { {}, "Closed" };

    // --- SPC 初期化 ---
    juce::Label      labelSpc       { {}, "Driver SPC:" };
    juce::TextEditor editSpcPath;
    juce::TextButton btnBrowse      { "..." };
    juce::TextButton btnInit        { "Init HW" };

    juce::Label      labelGameSpc   { {}, "Instrument:" };
    juce::TextEditor editGameSpcPath;
    juce::TextButton btnBrowseGame  { "..." };

    juce::Label      labelInit      { {}, "" };
    juce::ProgressBar progressBar;
    double           progressVal = 0.0;

    // --- パラメータ ---
    juce::Label    labelSrcn  { {}, "Sample #" };
    juce::ComboBox comboSrcn;
    struct VoiceEntry { int voice; uint8_t srcn; uint8_t adsr1; uint8_t adsr2; };
    juce::Array<VoiceEntry> voiceEntries;

    juce::Label  labelAdsr1 { {}, "ADSR1 (hex)" };
    juce::Slider sliderAdsr1;
    juce::Label  labelAdsr2 { {}, "ADSR2 (hex)" };
    juce::Slider sliderAdsr2;

    // --- ログ ---
    juce::TextEditor logArea;

    juce::Array<juce::MidiDeviceInfo>  midiDevices;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SPCPlayEditor)
};
