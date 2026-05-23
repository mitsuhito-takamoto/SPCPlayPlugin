#pragma once
#ifdef _WIN32

#include "SerialPort.h"
#include <cstdint>
#include <functional>
#include <string>

// snesapu.dll (x86) の TransmitSPCEx コールバック方式を使って
// SPC ファイルを SHVC-SOUND に転送するクラス。
// x86 ビルド専用 (snesapu.dll は 32-bit のため)。
class SnesApuLoader
{
public:
    using ProgressFn = std::function<void(float)>;

    // SPC データを SHVC-SOUND に転送する。
    // dllPath: snesapu.dll のパス。省略時は実行ファイルと同じディレクトリを検索。
    // 成功時: 空文字列 / 失敗時: 日本語エラーメッセージ
    // driverSpcData: MIDI ドライバーを含む SPC (custom_driver.spc 等)
    // gameSpcData:   BRR サンプル提供元ゲーム SPC (省略可)。指定時は BRR をドライバー SPC に合成する。
    static std::string upload(SerialPort& serial,
                              const uint8_t* driverSpcData, size_t driverSpcSize,
                              const uint8_t* gameSpcData = nullptr, size_t gameSpcSize = 0,
                              ProgressFn onProgress = nullptr,
                              const std::string& dllPath = "snesapu.dll");
};

#endif // _WIN32
