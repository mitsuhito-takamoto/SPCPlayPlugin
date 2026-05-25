#pragma once
#include "SerialPort.h"
#include <cstdint>
#include <functional>
#include <string>

// SPC700 IPL ROM プロトコルで SPC ファイルを SHVC-SOUND に転送するクラス
// 参考: SNES S-SMP Bootstrap Protocol (Windows / macOS 共通実装)
class SPCLoader
{
public:
    using ProgressFn = std::function<void(float)>; // 0.0 .. 1.0

    // SPC ファイルを SHVC-SOUND に転送する (ブロッキング、数十秒かかる)
    // gameSpcData: BRR サンプル提供元ゲーム SPC (省略可)
    // 成功時: 空文字列を返す / 失敗時: エラーメッセージを返す
    static std::string upload(SerialPort& serial,
                              const uint8_t* driverSpcData, size_t driverSpcSize,
                              const uint8_t* gameSpcData = nullptr, size_t gameSpcSize = 0,
                              ProgressFn onProgress = nullptr);

    // portIdx の値が expected になるまで待つ。成功=true、タイムアウト=false
    static bool waitForPort(SerialPort& serial, int portIdx,
                            uint8_t expected, int timeoutMs);
};
