#pragma once
#include <string>
#include <cstdint>
#include <functional>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#endif

// Arduino (SHVC-SOUND) とのシリアル通信
// MidiPlayer.cs の AputWrite / AputRead / WaitAck を C++ 移植
class SerialPort
{
public:
    SerialPort();
    ~SerialPort();

    bool open(const std::string& portName, int baudRate = 115200);
    void close();
    bool isOpen() const;

    // Arduino リセット (initAPU コマンド)
    void sendReset();

    // RX バッファをクリア (ゴミデータ除去)
    void flushRx();

    // TX バッファが空になる（全データが物理的に送信される）まで待つ
    void drainTx();

    // PORT0-3 への書き込み / 読み込み
    void aputWrite(int portIndex, uint8_t data);
    uint8_t aputRead(int portIndex);

    // SPC700 がコマンドをエコーするまで待つ。成功=true、タイムアウト=false
    // onValueChange: DOUT0 の値が変わるたびに呼ばれる (診断用)
    bool waitAck(uint8_t cmd, uint8_t* lastRead = nullptr,
                 std::function<void(uint8_t)> onValueChange = nullptr);

    // Arduino 自己テスト: Arduino が PC を介さず直接 DIN0=$01 を書き込み DOUT0 を返す
    // 戻り値: DOUT0 の値 (0xFF = タイムアウト)
    uint8_t arduinoWrite01Test();

    static constexpr int ACK_TIMEOUT_MS = 200;

private:
    void writeString(const std::string& s);
    std::string readLine();
    uint8_t parseReadValue(const std::string& line) const;

#ifdef _WIN32
    HANDLE hSerial = INVALID_HANDLE_VALUE;
#else
    int fd = -1;
#endif
    std::mutex ioMutex;
};
