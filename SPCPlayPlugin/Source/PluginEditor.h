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

    SPCPlayProcessor& processor;

    // シリアル接続 UI
    juce::Label      labelPort   { {}, "COM Port:" };
    juce::ComboBox   comboPort;
    juce::TextButton btnRefresh  { "Refresh" };
    juce::TextButton btnConnect  { "Connect" };
    juce::Label      labelStatus { {}, "Disconnected" };

    // パラメータ UI
    juce::Label  labelSrcn  { {}, "Sample #" };
    juce::Slider sliderSrcn;
    juce::Label  labelAdsr1 { {}, "ADSR1 (hex)" };
    juce::Slider sliderAdsr1;
    juce::Label  labelAdsr2 { {}, "ADSR2 (hex)" };
    juce::Slider sliderAdsr2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SPCPlayEditor)
};
