#include "PluginProcessor.h"
#include "PluginEditor.h"

SPCPlayProcessor::SPCPlayProcessor()
    : AudioProcessor(BusesProperties()
        .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter(paramSrcn  = new juce::AudioParameterInt("srcn",  "Sample #",   0, 31,  4));
    addParameter(paramAdsr1 = new juce::AudioParameterInt("adsr1", "ADSR1", 0, 255, 0xFF));
    addParameter(paramAdsr2 = new juce::AudioParameterInt("adsr2", "ADSR2", 0, 255, 0xEC));

    voices = std::make_unique<VoiceManager>(serial,
        [this](const std::string& msg) { addLog(juce::String(msg)); });
    midiWorker.start(voices.get());
}

SPCPlayProcessor::~SPCPlayProcessor()
{
    closeMidiDevice();
    midiWorker.stop();
    voices->allNotesOff();
    serial.close();
}

// VST3 ホスト経由の MIDI (processBlock) もワーカーにキュー
void SPCPlayProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                    juce::MidiBuffer& midiMessages)
{
    buffer.clear();
    if (!serial.isOpen() || isInitializing()) return;

    // スライダー値を MidiWorker スレッドへスレッドセーフに伝達
    voices->setParams(*paramSrcn, *paramAdsr1, *paramAdsr2);

    for (const auto meta : midiMessages)
        midiWorker.post(meta.getMessage());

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
    voices->allNotesOff();
    serial.close();
}

bool SPCPlayProcessor::openMidiDevice(const juce::String& deviceIdentifier)
{
    closeMidiDevice();
    midiInput = juce::MidiInput::openDevice(deviceIdentifier, this);
    if (midiInput)
    {
        midiInput->start();
        return true;
    }
    return false;
}

void SPCPlayProcessor::closeMidiDevice()
{
    if (midiInput)
    {
        midiInput->stop();
        midiInput.reset();
    }
}

void SPCPlayProcessor::startInit(const juce::String& driverSpcPath,
                                 const juce::String& gameSpcPath)
{
    if (isInitializing()) return;

    initProgress.store(0.0f);
    {
        juce::ScopedLock sl(statusLock);
        initStatus = "Initializing...";
    }

    struct InitThread : public juce::Thread
    {
        SPCPlayProcessor& proc;
        juce::String driverPath;
        juce::String gamePath;
        InitThread(SPCPlayProcessor& p, const juce::String& dp, const juce::String& gp)
            : Thread("SPCInit"), proc(p), driverPath(dp), gamePath(gp) {}

        void run() override
        {
            juce::File driverFile(driverPath);
            if (!driverFile.existsAsFile())
            {
                juce::ScopedLock sl(proc.statusLock);
                proc.initStatus = "Driver SPC not found: " + driverPath;
                proc.midiWorker.start(proc.voices.get());
                return;
            }

            juce::MemoryBlock driverData;
            driverFile.loadFileAsData(driverData);

            juce::MemoryBlock gameData;
            bool hasGame = gamePath.isNotEmpty() && juce::File(gamePath).existsAsFile();
            if (hasGame)
                juce::File(gamePath).loadFileAsData(gameData);

            auto result = SPCLoader::upload(
                proc.serial,
                reinterpret_cast<const uint8_t*>(driverData.getData()),
                driverData.getSize(),
                hasGame ? reinterpret_cast<const uint8_t*>(gameData.getData()) : nullptr,
                hasGame ? gameData.getSize() : 0,
                [&](float p) { proc.initProgress.store(p); });

            {
                juce::ScopedLock sl(proc.statusLock);
                proc.initStatus = result.empty() ? "Ready" : juce::String(result);
            }
            proc.midiWorker.start(proc.voices.get());
        }
    };

    midiWorker.stop();
    initThread = std::make_unique<InitThread>(*this, driverSpcPath, gameSpcPath);
    initThread->startThread();
}

void SPCPlayProcessor::addLog(const juce::String& line)
{
    juce::ScopedLock sl(logLock);
    logBuffer.add(line);
    if (logBuffer.size() > 200)
        logBuffer.remove(0);
}

juce::StringArray SPCPlayProcessor::popLogs()
{
    juce::ScopedLock sl(logLock);
    juce::StringArray out;
    out.swapWith(logBuffer);
    return out;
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
#elif defined(__APPLE__)
    // macOS: Arduino は /dev/cu.usbmodem* or /dev/cu.usbserial* として現れる
    auto devFiles = juce::File("/dev").findChildFiles(juce::File::findFiles, false, "cu.*");
    for (const auto& f : devFiles)
        ports.add(f.getFullPathName());
#endif
    return ports;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SPCPlayProcessor();
}
