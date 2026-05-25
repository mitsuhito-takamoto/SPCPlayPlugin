#pragma once
#include "SerialPort.h"
#include <cstdint>
#include <functional>
#include <string>

// SPC700 IPL ROM プロトコルで SPC ファイルを SHVC-SOUND に転送するクラス。
// snesapu.dll に依存しない純 C++ 実装。
// Windows 32/64-bit および macOS (SerialPort が POSIX 対応後) で動作する。
class Spc700Loader
{
public:
    using ProgressFn = std::function<void(float)>;

    // SPC データを SHVC-SOUND に転送する。
    // driverSpcData: MIDI ドライバーを含む SPC
    // gameSpcData:   BRR サンプル提供元ゲーム SPC (省略可)
    // 成功時: 空文字列 / 失敗時: エラーメッセージ
    static std::string upload(SerialPort& serial,
                              const uint8_t* driverSpcData, size_t driverSpcSize,
                              const uint8_t* gameSpcData = nullptr, size_t gameSpcSize = 0,
                              ProgressFn onProgress = nullptr);
};
