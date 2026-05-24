#pragma once
#include <JuceHeader.h>
#include "SerialPort.h"
#include "VoiceManager.h"
#include "SPCLoader.h"

// MIDI メッセージを専用スレッドで処理するキュー
class MidiWorker : private juce::Thread
{
public:
    MidiWorker() : Thread("MidiWorker") {}

    void start(VoiceManager* vm)
    {
        voices = vm;
        startThread();
    }

    void stop()
    {
        signalThreadShouldExit();
        queue.signal();
        stopThread(2000);
    }

    void post(const juce::MidiMessage& msg)
    {
        {
            juce::ScopedLock sl(lock);
            pending.add(msg);
        }
        queue.signal();
    }

private:
    void run() override
    {
        while (!threadShouldExit())
        {
            queue.wait(20);  // 20ms タイムアウト → LFO ティック間隔
            juce::Array<juce::MidiMessage> msgs;
            {
                juce::ScopedLock sl(lock);
                msgs.swapWith(pending);
            }
            for (auto& m : msgs)
            {
                if (!voices) continue;
                if (m.isNoteOn())
                    voices->sendNoteOn(m.getNoteNumber(), m.getVelocity());
                else if (m.isNoteOff())
                    voices->sendNoteOff(m.getNoteNumber());
                else if (m.isAllNotesOff() || m.isAllSoundOff())
                    voices->allNotesOff();
                else if (m.isPitchWheel())
                    voices->sendPitchBend(m.getPitchWheelValue() - 8192);
                else if (m.isController() && m.getControllerNumber() == 1)
                    voices->sendModulation(m.getControllerValue());
            }
            if (voices) voices->tickLfo();
        }
    }

    VoiceManager*                  voices = nullptr;
    juce::WaitableEvent            queue;
    juce::CriticalSection          lock;
    juce::Array<juce::MidiMessage> pending;
};

class SPCPlayProcessor : public juce::AudioProcessor,
                         public juce::MidiInputCallback
{
public:
    SPCPlayProcessor();
    ~SPCPlayProcessor() override;

    void prepareToPlay(double, int) override {}
    void releaseResources() override { voices->allNotesOff(); }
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

    // シリアルポート操作
    bool connectSerial(const juce::String& portName);
    void disconnectSerial();
    bool isSerialConnected() const { return serial.isOpen(); }

    // MIDI デバイスを直接開く (Standalone 用)
    bool openMidiDevice(const juce::String& deviceIdentifier);
    void closeMidiDevice();
    bool isMidiDeviceOpen() const { return midiInput != nullptr; }

    // SPC ドライバー初期化 (バックグラウンドスレッドで実行)
    // gameSpcPath: BRR サンプル提供元ゲーム SPC (省略可)
    void startInit(const juce::String& driverSpcPath,
                   const juce::String& gameSpcPath = {});
    bool isInitializing() const { return initThread != nullptr && initThread->isThreadRunning(); }
    float getInitProgress() const { return initProgress.load(); }
    juce::String getInitStatus() const { juce::ScopedLock sl(statusLock); return initStatus; }

    // ログ (UI から定期ポーリングして表示)
    void addLog(const juce::String& line);
    juce::StringArray popLogs(); // ログを取り出してクリア

    static juce::StringArray getAvailablePorts();

    juce::AudioParameterInt* paramSrcn   = nullptr;
    juce::AudioParameterInt* paramAdsr1  = nullptr;
    juce::AudioParameterInt* paramAdsr2  = nullptr;

private:
    // MidiInputCallback: MIDI デバイスから直接呼ばれる
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& msg) override
    {
        if (!isInitializing())
        {
            voices->setParams(*paramSrcn, *paramAdsr1, *paramAdsr2);
            midiWorker.post(msg);
        }
    }

    SerialPort                        serial;
    std::unique_ptr<VoiceManager>     voices;
    MidiWorker                        midiWorker;
    std::unique_ptr<juce::MidiInput>  midiInput;

    // 初期化スレッド
    std::unique_ptr<juce::Thread>     initThread;
    std::atomic<float>                initProgress { 0.0f };
    mutable juce::CriticalSection     statusLock;
    juce::String                      initStatus;

    // ログバッファ
    mutable juce::CriticalSection     logLock;
    juce::StringArray                 logBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SPCPlayProcessor)
};
