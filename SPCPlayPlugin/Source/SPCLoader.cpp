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

    // 3. Begin transfer
    // Set start address (0x0000) and first byte, then send $CC as trigger.
    // SPC700 IPL ROM sees $CC on DIN0, stores first byte, echoes $CC on DOUT0.
    serial.aputWrite(3, 0x00);       // addr high
    serial.aputWrite(2, 0x00);       // addr low
    serial.aputWrite(1, ram[0]);     // first byte
    serial.aputWrite(0, 0xCC);       // trigger (special start marker)

    // Wait for SPC700 to echo $CC back
    if (!waitForPort(serial, 0, 0xCC, 3000))
        return "Transfer start failed (no $CC echo)";

    // 4. Upload remaining 65535 bytes without per-byte echo verification.
    // Counter cycles 1..255 (never 0, which is the execute command).
    // We stream all writes without reading DOUT0 in the loop — reading
    // forces the Arduino to switch the data bus INPUT/OUTPUT repeatedly,
    // which appeared to prevent DIN0 from latching on the APUIO chip.
    uint8_t counter = 0;
    const auto nextCounter = [&]() -> uint8_t {
        counter = (counter >= 0xFF) ? 1 : counter + 1;
        return counter;
    };

    for (uint32_t addr = 1; addr < SPC_RAM_SIZE; addr++)
    {
        uint8_t cnt = nextCounter();
        serial.aputWrite(1, ram[addr]);
        serial.aputWrite(0, cnt);

        if (onProgress && (addr % 4096 == 0))
            onProgress(static_cast<float>(addr) / SPC_RAM_SIZE);
    }

    // Let serial TX drain and SPC700 process the final byte before execute.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    if (onProgress) onProgress(0.98f);

    // 5. Execute: write entry PC and trigger with 0x00
    serial.aputWrite(3, static_cast<uint8_t>(entryPC >> 8));
    serial.aputWrite(2, static_cast<uint8_t>(entryPC & 0xFF));
    serial.aputWrite(1, 0x00);
    serial.aputWrite(0, 0x00); // 0x00 = execute command

    // 6. Wait for SPC driver READY_SIGNAL ($CC)
    if (!waitForPort(serial, 0, 0xCC, 5000))
        return "Driver timeout (no READY_SIGNAL $CC)";

    // 7. READY直後の診断: DIN0=$01を送りDOUT0の変化を確認
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    serial.aputWrite(0, 0x01);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    uint8_t diag = serial.aputRead(0);
    serial.aputWrite(0, 0x00); // ACK

    char diagMsg[64];
    snprintf(diagMsg, sizeof(diagMsg),
             "DIAG: READY->DIN0=$01->DOUT0=0x%02X (expect 0x01)", diag);

    if (onProgress) onProgress(1.0f);
    return diagMsg; // 常に診断結果を返す（ステータスに表示）
}
