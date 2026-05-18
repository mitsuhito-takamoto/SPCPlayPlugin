#pragma once
#include "SerialPort.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

static constexpr uint8_t CMD_NOTE_ON  = 0x01;
static constexpr uint8_t CMD_NOTE_OFF = 0x02;
static constexpr uint8_t READY_SIGNAL = 0xCC;

class VoiceManager
{
public:
    using LogFn = std::function<void(const std::string&)>;

    explicit VoiceManager(SerialPort& serial, LogFn logger = nullptr);

    void sendNoteOn(int note, int velocity);
    void sendNoteOff(int note);
    void allNotesOff();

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

    void log(const std::string& msg) const { if (logger) logger(msg); }

    SerialPort& serial;
    LogFn       logger;
    std::array<int, 8> voiceNote;
    int nextVoice = 0;

    std::atomic<int> curSrcn  { 4 };
    std::atomic<int> curAdsr1 { 0xFF };
    std::atomic<int> curAdsr2 { 0xEC };
};
