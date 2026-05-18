#include "SPCLoader.h"
#include <sstream>
#include <iomanip>
#include <thread>
#include <chrono>

static constexpr size_t SPC_HEADER_SIZE = 0x100;
static constexpr size_t SPC_RAM_SIZE    = 0x10000;
static constexpr size_t SPC_MIN_SIZE    = SPC_HEADER_SIZE + SPC_RAM_SIZE;
static constexpr size_t SPC_PC_OFFSET   = 0x25;

bool SPCLoader::waitForPort(SerialPort& serial, int portIdx,
                            uint8_t expected, int timeoutMs)
{
    auto start = std::chrono::steady_clock::now();
    while (true)
    {
        if (serial.aputRead(portIdx) == expected)
            return true;
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutMs)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

std::string SPCLoader::upload(SerialPort& serial,
                              const uint8_t* spcData, size_t spcSize,
                              ProgressFn onProgress)
{
    if (spcData == nullptr || spcSize < SPC_MIN_SIZE)
        return "SPC file too small";

    uint16_t entryPC = static_cast<uint16_t>(spcData[SPC_PC_OFFSET]
                       | (spcData[SPC_PC_OFFSET + 1] << 8));
    const uint8_t* ram = spcData + SPC_HEADER_SIZE;

    // 1. Arduino / SHVC-SOUND reset
    serial.sendReset();
    std::this_thread::sleep_for(std::chrono::milliseconds(800));

    if (onProgress) onProgress(0.0f);

    // 2. Wait for IPL ROM boot signal: PORT0=$AA, PORT1=$BB
    bool bootDetected = false;
    for (int retry = 0; retry < 30; retry++)
    {
        if (serial.aputRead(0) == 0xAA && serial.aputRead(1) == 0xBB)
        {
            bootDetected = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (!bootDetected)
        return "IPL ROM not detected ($AA/$BB timeout)";

    // 3. Trigger: addr=0x0000, first byte, $CC marker
    serial.aputWrite(3, 0x00);
    serial.aputWrite(2, 0x00);
    serial.aputWrite(1, ram[0]);
    serial.aputWrite(0, 0xCC);

    // 4. Wait for $CC echo (IPL ROM processed the trigger)
    if (!waitForPort(serial, 0, 0xCC, 5000))
        return "trigger timeout: $CC not echoed";

    if (onProgress) onProgress(0.03f);

    // 5. Find working counter using full 4-port writes (DIN3/DIN2/DIN1/DIN0).
    //    All previous attempts used DIN0 alone or DIN1+DIN0, which left DIN3/DIN2
    //    at trigger values (addr $0000).  Writing all four ports matches the
    //    canonical SNES → APU protocol and gives the SPC700 a valid address context.
    //    Target: addr $0001, data = ram[1].
    serial.drainTx();
    serial.flushRx();   // purge any stale RX bytes accumulated during waitForPort polling

    uint8_t foundCounter = 0;
    {
        char sweepLog[384] = {};
        int logPos = 0;

        // Probe a wide range of counter values.  Include low values ($01/$02) that
        // differ from $CC in many bits, sequential values ($CD) and the original set.
        static const uint8_t probes[] = {
            0x01, 0x02, 0xCD, 0xCE, 0xCF, 0xC4, 0xC8, 0x55, 0xAA, 0xFF
        };

        for (uint8_t probe : probes)
        {
            // Full 4-port sequence: addr=$0001, data=ram[1], counter=probe
            serial.aputWrite(3, 0x00);
            serial.aputWrite(2, 0x01);
            serial.aputWrite(1, ram[1]);
            serial.aputWrite(0, probe);
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            uint8_t echo = serial.aputRead(0);
            logPos += snprintf(sweepLog + logPos, sizeof(sweepLog) - logPos,
                               "$%02X->%02X ", probe, echo);
            if (echo != 0xCC)
            {
                foundCounter = echo;
                break;
            }
        }

        if (foundCounter == 0)
        {
            uint8_t tResult = serial.arduinoWrite01Test();
            char msg[448];
            snprintf(msg, sizeof(msg),
                     "all_fail DOUT1=%02X T=%02X [%s]",
                     serial.aputRead(1), tResult, sweepLog);
            return msg;
        }
    }

    if (onProgress) onProgress(0.05f);

    // 6. Bulk transfer: addr 2..0xFFFF
    uint8_t counter = foundCounter;
    const auto nextCounter = [&]() -> uint8_t {
        return (counter == 0xFF) ? (counter = 0x01) : ++counter;
    };

    for (uint32_t addr = 2; addr < SPC_RAM_SIZE; addr++)
    {
        serial.aputWrite(1, ram[addr]);
        serial.aputWrite(0, nextCounter());

        if (onProgress && (addr % 4096 == 0))
            onProgress(0.05f + 0.93f * static_cast<float>(addr) / SPC_RAM_SIZE);
    }

    serial.drainTx();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    if (onProgress) onProgress(0.98f);

    // 7. Execute: entry PC + $00 trigger
    serial.aputWrite(3, static_cast<uint8_t>(entryPC >> 8));
    serial.aputWrite(2, static_cast<uint8_t>(entryPC & 0xFF));
    serial.aputWrite(1, 0x00);
    serial.aputWrite(0, 0x00);

    // 8. Wait for SPC driver READY ($CC)
    if (!waitForPort(serial, 0, 0xCC, 5000))
        return "driver timeout after execute";

    if (onProgress) onProgress(1.0f);
    return "";
}
