#pragma once
#include "SerialPort.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

static constexpr uint8_t CMD_NOTE_ON   = 0x01;
static constexpr uint8_t CMD_NOTE_OFF  = 0x02;
static constexpr uint8_t CMD_SET_PITCH = 0x03;
static constexpr uint8_t READY_SIGNAL  = 0xCC;

class VoiceManager
{
public:
    using LogFn = std::function<void(const std::string&)>;

    explicit VoiceManager(SerialPort& serial, LogFn logger = nullptr);

    void sendNoteOn(int note, int velocity);
    void sendNoteOff(int note);
    void allNotesOff();

    // ピッチベンド: JUCE getPitchWheelValue() - 8192 を渡す (-8192..+8191)
    void sendPitchBend(int pitchWheelValue);

    // モジュレーション (CC1): 0-127
    void sendModulation(int ccValue);

    // 20ms ごとに MidiWorker から呼ぶ LFO ティック
    void tickLfo();

    // スライダー値をスレッドセーフに更新
    void setParams(int srcn, int adsr1, int adsr2)
    {
        curSrcn .store(srcn,  std::memory_order_relaxed);
        curAdsr1.store(adsr1, std::memory_order_relaxed);
        curAdsr2.store(adsr2, std::memory_order_relaxed);
    }

private:
    int  allocVoice(int note);
    int  findVoice(int note) const;
    void releaseVoice(int v);

    // note (0-127) の基準ピッチ値 (SPC700 PITCH レジスター形式) を返す
    static uint16_t pitchForNote(int note);

    // 現在の bend + LFO mod を適用したピッチ値を計算する
    uint16_t computePitch(int note) const;

    // ボイスの PITCH レジスターを直接更新する (発音は止めない)
    void sendSetPitch(int voice, uint16_t pitch);

    void log(const std::string& msg) const { if (logger) logger(msg); }

    SerialPort& serial;
    LogFn       logger;
    std::array<int, 8> voiceNote;
    int nextVoice = 0;

    std::atomic<int> curSrcn  { 4 };
    std::atomic<int> curAdsr1 { 0xFF };
    std::atomic<int> curAdsr2 { 0xEC };

    int curBend  = 0;   // -8192..+8191
    int curMod   = 0;   // 0..127
    int lfoPhase = 0;   // 0..(LFO_STEPS-1)

    static constexpr int LFO_STEPS = 12; // 12 × 20ms = 240ms ≈ 4.2Hz
};
