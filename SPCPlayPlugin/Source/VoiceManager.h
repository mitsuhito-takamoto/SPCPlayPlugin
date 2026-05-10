#pragma once
#include "SerialPort.h"
#include <array>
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

private:
    int  allocVoice(int note);
    int  findVoice(int note) const;
    void releaseVoice(int v);

    void log(const std::string& msg) const { if (logger) logger(msg); }

    SerialPort& serial;
    LogFn       logger;
    std::array<int, 8> voiceNote;
    int nextVoice = 0;
};
