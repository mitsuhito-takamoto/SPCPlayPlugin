#include "VoiceManager.h"
#include <sstream>
#include <iomanip>

VoiceManager::VoiceManager(SerialPort& serial, LogFn logger)
    : serial(serial), logger(std::move(logger))
{
    voiceNote.fill(-1);
}

void VoiceManager::sendNoteOn(int note, int velocity)
{
    int voice = allocVoice(note);

    {
        std::ostringstream ss;
        ss << "NoteON  note=" << std::setw(3) << note
           << " vel=" << std::setw(3) << velocity
           << " voice=" << voice;
        log(ss.str());
    }

    // 診断: DIN0=$01 を書いた後、RDパルスを一切出さずに500ms待ち、最後に1回だけ読む。
    // 仮説: 毎回のaputRead(RDパルス)がDINラッチをリセットしていた。
    serial.aputWrite(0, CMD_NOTE_ON);
    std::this_thread::sleep_for(std::chrono::milliseconds(500)); // RDなし
    uint8_t dout = serial.aputRead(0); // 1回だけ読む
    {
        std::ostringstream ss;
        ss << "  DOUT0 after 500ms no-poll = 0x" << std::uppercase << std::hex
           << std::setw(2) << std::setfill('0') << static_cast<int>(dout);
        log(ss.str());
    }
    serial.aputWrite(0, 0x00);
}

void VoiceManager::sendNoteOff(int note)
{
    int voice = findVoice(note);
    if (voice < 0)
    {
        std::ostringstream ss;
        ss << "NoteOFF note=" << std::setw(3) << note << " (no voice found, ignored)";
        log(ss.str());
        return;
    }

    {
        std::ostringstream ss;
        ss << "NoteOFF note=" << std::setw(3) << note << " voice=" << voice;
        log(ss.str());
    }

    serial.aputWrite(3, static_cast<uint8_t>(voice));
    serial.aputWrite(1, static_cast<uint8_t>(note));
    serial.aputWrite(0, CMD_NOTE_OFF);

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    serial.aputWrite(0, 0x00);
    releaseVoice(voice);
}

void VoiceManager::allNotesOff()
{
    log("AllNotesOff");
    for (int i = 0; i < 8; i++)
        if (voiceNote[i] >= 0)
            sendNoteOff(voiceNote[i]);
}

int VoiceManager::allocVoice(int note)
{
    for (int i = 0; i < 8; i++)
        if (voiceNote[i] == note) return i;

    for (int i = 0; i < 8; i++)
    {
        int v = (nextVoice + i) % 8;
        if (voiceNote[v] < 0)
        {
            voiceNote[v] = note;
            nextVoice    = (v + 1) % 8;
            return v;
        }
    }

    int stolen = nextVoice;
    nextVoice  = (nextVoice + 1) % 8;
    voiceNote[stolen] = note;
    return stolen;
}

int VoiceManager::findVoice(int note) const
{
    for (int i = 0; i < 8; i++)
        if (voiceNote[i] == note) return i;
    return -1;
}

void VoiceManager::releaseVoice(int v)
{
    voiceNote[v] = -1;
}
