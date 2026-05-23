#include "SPCLoader.h"
#ifdef _WIN32
#include "SnesApuLoader.h"
#endif
#include <thread>
#include <chrono>

std::string SPCLoader::upload(SerialPort& serial,
                              const uint8_t* driverSpcData, size_t driverSpcSize,
                              const uint8_t* gameSpcData, size_t gameSpcSize,
                              ProgressFn onProgress)
{
    if (driverSpcData == nullptr || driverSpcSize < 0x10100)
        return "SPC ファイルが小さすぎます";

#ifdef _WIN32
    return SnesApuLoader::upload(serial, driverSpcData, driverSpcSize,
                                 gameSpcData, gameSpcSize, onProgress);
#else
    return "この OS では未対応です (snesapu.dll は Windows x86 専用)";
#endif
}

// waitForPort は SerialPort のヘルパーとして残す (他の用途に使う可能性があるため)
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
