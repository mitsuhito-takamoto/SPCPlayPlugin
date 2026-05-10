#pragma once
#include <JuceHeader.h>
#include "SerialPort.h"
#include "VoiceManager.h"

class SPCPlayProcessor : public juce::AudioProcessor
{
public:
    SPCPlayProcessor();
    ~SPCPlayProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SPCPlay"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // シリアルポート操作 (Editor から呼ぶ)
    bool connectSerial(const juce::String& portName);
    void disconnectSerial();
    bool isSerialConnected() const { return serial.isOpen(); }

    // 利用可能な COM ポート一覧
    static juce::StringArray getAvailablePorts();

    // プラグインパラメータ
    juce::AudioParameterInt* paramSrcn   = nullptr; // サンプル番号 0-31
    juce::AudioParameterInt* paramAdsr1  = nullptr; // ADSR1 0x00-0xFF
    juce::AudioParameterInt* paramAdsr2  = nullptr; // ADSR2 0x00-0xFF

private:
    SerialPort   serial;
    std::unique_ptr<VoiceManager> voices;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SPCPlayProcessor)
};
