#include "VoiceManager.h"

VoiceManager::VoiceManager(SerialPort& serial)
    : serial(serial)
{
    voiceNote.fill(-1);
}

void VoiceManager::sendNoteOn(int note, int velocity)
{
    int voice = allocVoice(note);

    serial.aputWrite(3, static_cast<uint8_t>(voice));
    serial.aputWrite(2, static_cast<uint8_t>(velocity));
    serial.aputWrite(1, static_cast<uint8_t>(note));
    serial.aputWrite(0, CMD_NOTE_ON);
    serial.waitAck(CMD_NOTE_ON);
}

void VoiceManager::sendNoteOff(int note)
{
    int voice = findVoice(note);
    if (voice < 0)
        return;

    serial.aputWrite(3, static_cast<uint8_t>(voice));
    serial.aputWrite(1, static_cast<uint8_t>(note));
    serial.aputWrite(0, CMD_NOTE_OFF);
    serial.waitAck(CMD_NOTE_OFF);
    releaseVoice(voice);
}

void VoiceManager::allNotesOff()
{
    for (int i = 0; i < 8; i++)
    {
        if (voiceNote[i] >= 0)
            sendNoteOff(voiceNote[i]);
    }
}

int VoiceManager::allocVoice(int note)
{
    // 同じノートが既に鳴っていれば再利用
    for (int i = 0; i < 8; i++)
        if (voiceNote[i] == note) return i;

    // 空きボイスをラウンドロビンで探す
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

    // 全ボイス使用中: ボイス・スティール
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
