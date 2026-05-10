#pragma once
#include "SerialPort.h"
#include <cstdint>
#include <functional>
#include <string>

// SPC700 IPL ROM プロトコルで SPC ファイルを SHVC-SOUND に転送するクラス
// 参考: SNES S-SMP Bootstrap Protocol
class SPCLoader
{
public:
    using ProgressFn = std::function<void(float)>; // 0.0 .. 1.0

    // SPC ファイルを SHVC-SOUND に転送する (ブロッキング、数十秒かかる)
    // 成功時: 空文字列を返す / 失敗時: エラーメッセージを返す
    static std::string upload(SerialPort& serial,
                              const uint8_t* spcData, size_t spcSize,
                              ProgressFn onProgress = nullptr);

private:
    static bool waitForPort(SerialPort& serial, int portIdx,
                            uint8_t expected, int timeoutMs);
};
