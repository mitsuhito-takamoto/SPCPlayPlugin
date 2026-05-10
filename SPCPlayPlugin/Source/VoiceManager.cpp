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

    serial.aputWrite(3, static_cast<uint8_t>(voice));
    serial.aputWrite(2, static_cast<uint8_t>(velocity));
    serial.aputWrite(1, static_cast<uint8_t>(note));
    serial.aputWrite(0, CMD_NOTE_ON);

    bool ack = serial.waitAck(CMD_NOTE_ON);
    log(ack ? "  ACK OK" : "  ACK TIMEOUT");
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

    bool ack = serial.waitAck(CMD_NOTE_OFF);
    log(ack ? "  ACK OK" : "  ACK TIMEOUT");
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
