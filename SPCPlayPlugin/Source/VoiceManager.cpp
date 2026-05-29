#include "VoiceManager.h"
#include <sstream>
#include <iomanip>
#include <cmath>
#include <chrono>
#include <thread>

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

    // PORT3 = (srcn << 3) | voice  (SPC700 側で上位3ビットを SRCN として抽出)
    int srcn = curSrcn.load(std::memory_order_relaxed);
    uint8_t port3 = static_cast<uint8_t>(((srcn & 0x1F) << 3) | (voice & 0x07));

    serial.aputWrite(3, port3);
    serial.aputWrite(2, static_cast<uint8_t>(velocity));
    serial.aputWrite(1, static_cast<uint8_t>(note));
    serial.aputWrite(0, CMD_NOTE_ON);

    // SPC700 が DOUT0 = CMD_NOTE_ON でACKするまで待ち、$00 でクリア
    serial.waitAck(CMD_NOTE_ON);

    // ピッチベンドまたはモジュレーション LFO が有効なら即時適用
    if (curBend != 0 || curMod > 0)
        sendSetPitch(voice, computePitch(note));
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

uint16_t VoiceManager::pitchForNote(int note)
{
    note = (std::max)(0, (std::min)(127, note));
    float p = 0x1000 * std::pow(2.0f, (note - 60) / 12.0f);
    return static_cast<uint16_t>(std::round(p));
}

uint16_t VoiceManager::computePitch(int note) const
{
    float base = static_cast<float>(pitchForNote(note));

    // ピッチベンド: ±2 半音
    float bendSemitones = (curBend / 8192.0f) * 2.0f;

    // モジュレーション LFO: CC1=127 で ±1 半音
    float lfoVal = std::sin(lfoPhase * 2.0f * 3.14159265f / LFO_STEPS);
    float modSemitones = lfoVal * (curMod / 127.0f) * 1.0f;

    float result = base * std::pow(2.0f, (bendSemitones + modSemitones) / 12.0f);
    uint16_t pitch = static_cast<uint16_t>(std::round(result));
    if (pitch > 0x3FFF) pitch = 0x3FFF;  // 14-bit 上限
    return pitch;
}

void VoiceManager::sendSetPitch(int voice, uint16_t pitch)
{
    serial.aputWrite(3, static_cast<uint8_t>(voice & 0x07));
    serial.aputWrite(2, static_cast<uint8_t>(pitch >> 8));
    serial.aputWrite(1, static_cast<uint8_t>(pitch & 0xFF));
    serial.aputWrite(0, CMD_SET_PITCH);
    serial.waitAck(CMD_SET_PITCH);
}

void VoiceManager::sendPitchBend(int pitchWheelValue)
{
    curBend = pitchWheelValue;
    for (int v = 0; v < 8; v++)
        if (voiceNote[v] >= 0)
            sendSetPitch(v, computePitch(voiceNote[v]));
}

void VoiceManager::sendModulation(int ccValue)
{
    curMod = ccValue;
    if (ccValue == 0)
    {
        for (int v = 0; v < 8; v++)
            if (voiceNote[v] >= 0)
                sendSetPitch(v, computePitch(voiceNote[v]));
    }
}

void VoiceManager::tickLfo()
{
    lfoPhase = (lfoPhase + 1) % LFO_STEPS;

    // ピッチベンドは sendPitchBend が即時適用するため tickLfo は関与しない。
    // LFO (ビブラート) が必要なのは curMod > 0 のときのみ。
    if (curMod == 0) return;

    for (int v = 0; v < 8; v++)
        if (voiceNote[v] >= 0)
            sendSetPitch(v, computePitch(voiceNote[v]));
}
