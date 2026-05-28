#include "SerialPort.h"
#include <sstream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <stdexcept>

#ifndef _WIN32
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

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
    timeouts.ReadIntervalTimeout         = 20;
    timeouts.ReadTotalTimeoutConstant    = 20;
    timeouts.ReadTotalTimeoutMultiplier  = 0;
    timeouts.WriteTotalTimeoutConstant   = 200;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(hSerial, &timeouts);
    PurgeComm(hSerial, PURGE_RXCLEAR | PURGE_TXCLEAR);

    return true;
#else
    fd = ::open(portName.c_str(), O_RDWR | O_NOCTTY | O_SYNC);
    if (fd < 0) return false;

    struct termios tty{};
    if (tcgetattr(fd, &tty) != 0) { ::close(fd); fd = -1; return false; }

    speed_t speed = B115200;
    if      (baudRate == 57600) speed = B57600;
    else if (baudRate == 38400) speed = B38400;
    else if (baudRate == 19200) speed = B19200;
    else if (baudRate == 9600)  speed = B9600;
    cfsetospeed(&tty, speed);
    cfsetispeed(&tty, speed);

    tty.c_cflag = (tty.c_cflag & ~CSIZE) | CS8;
    tty.c_cflag |= CLOCAL | CREAD;
    tty.c_cflag &= ~(PARENB | PARODD | CSTOPB | CRTSCTS);
    tty.c_lflag = 0;
    tty.c_oflag = 0;
    tty.c_iflag &= ~(IGNBRK | IXON | IXOFF | IXANY);
    tty.c_cc[VMIN]  = 0;
    tty.c_cc[VTIME] = 2;  // 200ms read timeout

    if (tcsetattr(fd, TCSANOW, &tty) != 0) { ::close(fd); fd = -1; return false; }
    tcflush(fd, TCIOFLUSH);
    return true;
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
#else
    if (fd >= 0) { ::close(fd); fd = -1; }
#endif
}

bool SerialPort::isOpen() const
{
#ifdef _WIN32
    return hSerial != INVALID_HANDLE_VALUE;
#else
    return fd >= 0;
#endif
}

void SerialPort::writeString(const std::string& s)
{
#ifdef _WIN32
    size_t sent = 0;
    while (sent < s.size())
    {
        DWORD written = 0;
        if (!WriteFile(hSerial, s.data() + sent, static_cast<DWORD>(s.size() - sent), &written, nullptr))
        {
            DWORD errors = 0;
            ClearCommError(hSerial, &errors, nullptr);
            break;
        }
        if (written == 0)
            break;
        sent += static_cast<size_t>(written);
    }
#else
    size_t sent = 0;
    while (sent < s.size())
    {
        ssize_t written = ::write(fd, s.data() + sent, s.size() - sent);
        if (written <= 0) break;
        sent += static_cast<size_t>(written);
    }
#endif
}

std::string SerialPort::readLine()
{
    std::string result;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    while (std::chrono::steady_clock::now() < deadline)
    {
        char c = 0;
#ifdef _WIN32
        DWORD read = 0;
        if (!ReadFile(hSerial, &c, 1, &read, nullptr) || read == 0)
            continue;
#else
        if (::read(fd, &c, 1) <= 0)
            continue;
#endif
        if (c == '\n') return result;
        if (c != '\r') result += c;
    }
    return result;
}

void SerialPort::sendReset()
{
    std::lock_guard<std::mutex> g(ioMutex);
#ifdef _WIN32
    if (hSerial != INVALID_HANDLE_VALUE)
        PurgeComm(hSerial, PURGE_RXCLEAR | PURGE_TXCLEAR);
#else
    if (fd >= 0) tcflush(fd, TCIOFLUSH);
#endif
    writeString("I\n");
}

void SerialPort::flushRx()
{
    std::lock_guard<std::mutex> g(ioMutex);
#ifdef _WIN32
    if (hSerial != INVALID_HANDLE_VALUE)
        PurgeComm(hSerial, PURGE_RXCLEAR);
#else
    if (fd >= 0) tcflush(fd, TCIFLUSH);
#endif
}

void SerialPort::drainTx()
{
    std::lock_guard<std::mutex> g(ioMutex);
#ifdef _WIN32
    if (hSerial != INVALID_HANDLE_VALUE)
        FlushFileBuffers(hSerial);
#else
    if (fd >= 0) tcdrain(fd);
#endif
}

void SerialPort::aputWrite(int portIndex, uint8_t data)
{
    std::lock_guard<std::mutex> g(ioMutex);
    std::ostringstream ss;
    ss << 'W' << portIndex
       << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
       << static_cast<int>(data) << '\n';
    writeString(ss.str());
}

uint8_t SerialPort::parseReadValue(const std::string& line) const
{
    if (line.size() >= 3 && line[0] == 'R')
        return static_cast<uint8_t>(std::stoi(line.substr(1, 2), nullptr, 16));
    return 0;
}

uint8_t SerialPort::aputRead(int portIndex)
{
    std::lock_guard<std::mutex> g(ioMutex);
    std::ostringstream ss;
    ss << 'R' << portIndex << '\n';
    writeString(ss.str());

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    while (std::chrono::steady_clock::now() < deadline)
    {
        const auto line = readLine();
        if (!line.empty())
            return parseReadValue(line);
    }
    return 0;
}

uint8_t SerialPort::arduinoWrite01Test()
{
    std::lock_guard<std::mutex> g(ioMutex);
    writeString("T\n");

    // T コマンドは Arduino 内で 1000ms 待機するため 3s タイムアウト
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
    std::string acc;
    while (std::chrono::steady_clock::now() < deadline)
    {
        char c = 0;
#ifdef _WIN32
        DWORD rd = 0;
        if (!ReadFile(hSerial, &c, 1, &rd, nullptr) || rd == 0)
            continue;
#else
        if (::read(fd, &c, 1) <= 0)
            continue;
#endif
        if (c == '\n')
        {
            if (acc.size() >= 3 && acc[0] == 'T')
                return static_cast<uint8_t>(std::stoi(acc.substr(1, 2), nullptr, 16));
            acc.clear();
        }
        else if (c != '\r')
            acc += c;
    }
    return 0xFF;  // timeout
}

bool SerialPort::waitAck(uint8_t cmd, uint8_t* lastRead,
                         std::function<void(uint8_t)> onValueChange)
{
    uint8_t last = 0xFF; // 不可能な初期値で最初の読み取りも必ず変化として検出
    uint8_t cur  = 0;
    for (int i = 0; i < ACK_TIMEOUT_MS; i++)
    {
        cur = aputRead(0);
        if (cur != last)
        {
            if (onValueChange) onValueChange(cur);
            last = cur;
        }
        if (cur == cmd)
        {
            aputWrite(0, 0x00);
            if (lastRead) *lastRead = cur;
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    aputWrite(0, 0x00);
    if (lastRead) *lastRead = last;
    return false;
}
