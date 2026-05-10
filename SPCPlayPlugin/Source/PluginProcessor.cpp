#include "PluginProcessor.h"
#include "PluginEditor.h"

SPCPlayProcessor::SPCPlayProcessor()
    : AudioProcessor(BusesProperties())
{
    addParameter(paramSrcn  = new juce::AudioParameterInt("srcn",  "Sample #",   0, 31,  4));
    addParameter(paramAdsr1 = new juce::AudioParameterInt("adsr1", "ADSR1", 0, 255, 0xFF));
    addParameter(paramAdsr2 = new juce::AudioParameterInt("adsr2", "ADSR2", 0, 255, 0xEC));
}

SPCPlayProcessor::~SPCPlayProcessor()
{
    if (voices)
        voices->allNotesOff();
    serial.close();
}

void SPCPlayProcessor::prepareToPlay(double, int)
{
    voices = std::make_unique<VoiceManager>(serial);
}

void SPCPlayProcessor::releaseResources()
{
    if (voices)
        voices->allNotesOff();
}

void SPCPlayProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                    juce::MidiBuffer& midiMessages)
{
    buffer.clear();

    if (!serial.isOpen())
        return;

    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();

        if (msg.isNoteOn())
            voices->sendNoteOn(msg.getNoteNumber(), msg.getVelocity());
        else if (msg.isNoteOff())
            voices->sendNoteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            voices->allNotesOff();
    }

    midiMessages.clear();
}

juce::AudioProcessorEditor* SPCPlayProcessor::createEditor()
{
    return new SPCPlayEditor(*this);
}

void SPCPlayProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream(destData, true);
    stream.writeInt(*paramSrcn);
    stream.writeInt(*paramAdsr1);
    stream.writeInt(*paramAdsr2);
}

void SPCPlayProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream(data, static_cast<size_t>(sizeInBytes), false);
    if (stream.getNumBytesRemaining() >= 12)
    {
        *paramSrcn  = stream.readInt();
        *paramAdsr1 = stream.readInt();
        *paramAdsr2 = stream.readInt();
    }
}

bool SPCPlayProcessor::connectSerial(const juce::String& portName)
{
    serial.close();
    return serial.open(portName.toStdString());
}

void SPCPlayProcessor::disconnectSerial()
{
    if (voices)
        voices->allNotesOff();
    serial.close();
}

juce::StringArray SPCPlayProcessor::getAvailablePorts()
{
    juce::StringArray ports;
#ifdef _WIN32
    for (int i = 1; i <= 32; i++)
    {
        std::string name = "COM" + std::to_string(i);
        HANDLE h = CreateFileA(("\\\\.\\" + name).c_str(),
                               GENERIC_READ | GENERIC_WRITE, 0,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE)
        {
            CloseHandle(h);
            ports.add(juce::String(name));
        }
    }
#endif
    return ports;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SPCPlayProcessor();
}
