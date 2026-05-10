#include "SerialPort.h"
#include <sstream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <stdexcept>

SerialPort::SerialPort() = default;

SerialPort::~SerialPort()
{
    close();
}

bool SerialPort::open(const std::string& portName, int baudRate)
{
#ifdef _WIN32
    // Windows では "COM3" → "\\.\COM3" 形式が必要 (COM10+ 対応)
    std::string fullName = "\\\\.\\" + portName;
    hSerial = CreateFileA(fullName.c_str(),
                          GENERIC_READ | GENERIC_WRITE,
                          0, nullptr, OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hSerial == INVALID_HANDLE_VALUE)
        return false;

    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    GetCommState(hSerial, &dcb);
    dcb.BaudRate = baudRate;
    dcb.ByteSize = 8;
    dcb.Parity   = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    SetCommState(hSerial, &dcb);

    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout         = 50;
    timeouts.ReadTotalTimeoutConstant    = 200;
    timeouts.ReadTotalTimeoutMultiplier  = 10;
    timeouts.WriteTotalTimeoutConstant   = 200;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(hSerial, &timeouts);

    return true;
#else
    return false;
#endif
}

void SerialPort::close()
{
#ifdef _WIN32
    if (hSerial != INVALID_HANDLE_VALUE)
    {
        CloseHandle(hSerial);
        hSerial = INVALID_HANDLE_VALUE;
    }
#endif
}

bool SerialPort::isOpen() const
{
#ifdef _WIN32
    return hSerial != INVALID_HANDLE_VALUE;
#else
    return false;
#endif
}

void SerialPort::writeString(const std::string& s)
{
#ifdef _WIN32
    DWORD written;
    WriteFile(hSerial, s.c_str(), static_cast<DWORD>(s.size()), &written, nullptr);
#endif
}

std::string SerialPort::readLine()
{
#ifdef _WIN32
    std::string result;
    char c;
    DWORD read;
    while (true)
    {
        if (!ReadFile(hSerial, &c, 1, &read, nullptr) || read == 0)
            break;
        if (c == '\n')
            break;
        if (c != '\r')
            result += c;
    }
    return result;
#else
    return {};
#endif
}

void SerialPort::sendReset()
{
    writeString("I\n");
}

void SerialPort::aputWrite(int portIndex, uint8_t data)
{
    std::ostringstream ss;
    ss << 'W' << portIndex
       << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
       << static_cast<int>(data) << '\n';
    writeString(ss.str());
}

uint8_t SerialPort::aputRead(int portIndex)
{
    std::ostringstream ss;
    ss << 'R' << portIndex << '\n';
    writeString(ss.str());

    std::string line = readLine();
    if (line.size() >= 3)
        return static_cast<uint8_t>(std::stoi(line.substr(1, 2), nullptr, 16));
    return 0;
}

void SerialPort::waitAck(uint8_t cmd)
{
    for (int i = 0; i < ACK_TIMEOUT_MS; i++)
    {
        if (aputRead(0) == cmd)
        {
            aputWrite(0, 0x00);
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // タイムアウト: DIN0 をクリアして続行
    aputWrite(0, 0x00);
}
