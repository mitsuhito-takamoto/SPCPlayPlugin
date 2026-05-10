#pragma once
#include "SerialPort.h"
#include <array>
#include <cstdint>

// SPC700 ドライバーとのプロトコル定数 (midi_driver.asm と対応)
static constexpr uint8_t CMD_NOTE_ON  = 0x01;
static constexpr uint8_t CMD_NOTE_OFF = 0x02;
static constexpr uint8_t READY_SIGNAL = 0xCC;

// 8 ボイスのラウンドロビン管理 + NoteON/OFF 送信
// MidiPlayer.cs の AllocVoice / FindVoice / SendNoteOn / SendNoteOff を移植
class VoiceManager
{
public:
    explicit VoiceManager(SerialPort& serial);

    void sendNoteOn(int note, int velocity);
    void sendNoteOff(int note);
    void allNotesOff();

private:
    int  allocVoice(int note);
    int  findVoice(int note) const;
    void releaseVoice(int v);

    SerialPort& serial;
    std::array<int, 8> voiceNote;
    int nextVoice = 0;
};
