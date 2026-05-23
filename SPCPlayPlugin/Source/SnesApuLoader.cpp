#ifdef _WIN32

#include "SnesApuLoader.h"
#include <windows.h>
#include <thread>
#include <chrono>
#include <vector>
#include <cstdio>

// ---------- snesapu.dll API 定義 ----------

// C# では delegate のデフォルトが __stdcall (Winapi) なので、
// コールバック関数ポインターも __stdcall で宣言する。
typedef int  (__stdcall *PCallbackPortRead) (int address);
typedef void (__stdcall *PCallbackPortWrite)(int address, int data);

// C# [StructLayout(LayoutKind.Sequential)] に合わせて 4 バイト境界で揃える。
#pragma pack(push, 4)
struct TRANSMITSPCEXCALLBACK {
    uint32_t           cbSize;          // sizeof(TRANSMITSPCEXCALLBACK)
    uint32_t           transmitType;    // 0x01=echo確認 | 0x02=callback使用
    uint32_t           bScript700;      // 0
    PCallbackPortRead  pCallbackRead;   // int __stdcall(int port)
    PCallbackPortWrite pCallbackWrite;  // void __stdcall(int port, int data)
};
#pragma pack(pop)

// DLL エクスポート関数のシグネチャ (C# 側と同じ __stdcall / Winapi)
typedef void     (__stdcall *FnLoadSPCFile)   (const uint8_t* pFile);
typedef uint32_t (__stdcall *FnTransmitSPCEx) (TRANSMITSPCEXCALLBACK* pTable);

// ---------- コールバック ----------

// TransmitSPCEx から呼ばれるグローバルポインター。
// upload() は単一スレッドで呼ぶ前提なのでスレッドセーフ考慮不要。
static SerialPort*                          g_serial     = nullptr;
static int                                  g_readCnt    = 0;
static int                                  g_writeCnt   = 0;
static SnesApuLoader::ProgressFn            g_onProgress = nullptr;

// TransmitSPCEx の書き込み総数実績 (~14900)。進捗推定に使う。
static constexpr int EXPECTED_WRITES = 15000;

static int __stdcall cbRead(int address)
{
    ++g_readCnt;
    return g_serial ? static_cast<int>(g_serial->aputRead(address)) : 0;
}

static void __stdcall cbWrite(int address, int data)
{
    ++g_writeCnt;
    if (!g_serial) return;
    g_serial->aputWrite(address, static_cast<uint8_t>(data));

    // 100 書き込みごとに進捗を 2%→97% の範囲で更新
    if (g_onProgress && (g_writeCnt % 100) == 0)
    {
        float p = 0.02f + (static_cast<float>(g_writeCnt) / EXPECTED_WRITES) * 0.95f;
        if (p > 0.97f) p = 0.97f;
        g_onProgress(p);
    }
}

// ---------- BRR サンプル合成 ----------
// ゲーム SPC のサンプルディレクトリと BRR データをドライバー SPC に上書きする。
// ドライバーコード ($0200-$08FF) は保持し、BRR 領域 ($3C00+) のみ置き換える。
static void mergeSamples(std::vector<uint8_t>& driverSpc, const std::vector<uint8_t>& gameSpc)
{
    if (driverSpc.size() < 0x10180 || gameSpc.size() < 0x10180) return;

    // DSP DIR レジスター ($5D) からサンプルディレクトリのページアドレスを取得
    uint8_t dirPage = gameSpc[0x10100 + 0x5D];
    int dirBase = dirPage * 0x100;

    // サンプルディレクトリ (1ページ = 256 バイト) をコピー
    for (int i = 0; i < 0x100; i++)
        driverSpc[0x100 + dirBase + i] = gameSpc[0x100 + dirBase + i];

    // BRR サンプルの開始/終了アドレスをディレクトリから算出
    int brrStart = 0x10000, brrEnd = 0;
    for (int entry = 0; entry < 64; entry++)
    {
        int eOff = 0x100 + dirBase + entry * 4;
        if (eOff + 1 >= static_cast<int>(gameSpc.size())) break;
        int startAddr = gameSpc[eOff] | (gameSpc[eOff + 1] << 8);
        if (startAddr == 0xFFFF) break;
        if (startAddr < brrStart) brrStart = startAddr;

        // BRR ブロック (9バイト) を辿って末尾を求める
        int addr = startAddr;
        for (int blk = 0; blk < 0x10000 / 9; blk++)
        {
            int fOff = 0x100 + addr;
            if (fOff >= static_cast<int>(gameSpc.size())) break;
            bool isEnd = (gameSpc[fOff] & 0x01) != 0;
            addr += 9;
            if (isEnd) { if (addr > brrEnd) brrEnd = addr; break; }
        }
    }

    if (brrStart >= brrEnd) return;

    // BRR データをコピー
    if (brrEnd > static_cast<int>(driverSpc.size()) - 0x100)
        driverSpc.resize(0x100 + brrEnd, 0);
    for (int i = brrStart; i < brrEnd; i++)
        driverSpc[0x100 + i] = gameSpc[0x100 + i];

    // ドライバー SPC の DSP DIR レジスターを更新
    driverSpc[0x10100 + 0x5D] = dirPage;
}

// ---------- DP パッチ ----------
// TransmitSPCEx のローダーが SPC RAM $0000-$01FF を上書きして SRCN 等を破壊するため、
// DP[$50-$5F/$70-$7F] を復元するヘルパーを $0200+ のゼロ領域に挿入する。
static void applyDpPatch(std::vector<uint8_t>& spc)
{
    if (spc.size() < 0x10100) return;

    uint8_t origPcLo = spc[0x25];
    uint8_t origPcHi = spc[0x26];

    // SRCN/ボイスパラメーター範囲 ($50-$5F, $70-$7F) の非ゼロ DP バイトを収集
    std::vector<std::pair<uint8_t,uint8_t>> patches; // {dp addr, value}
    for (int i = 0; i <= 0xFF; i++)
    {
        if (!((i >= 0x50 && i <= 0x5F) || (i >= 0x70 && i <= 0x7F))) continue;
        uint8_t val = spc[0x100 + i];
        if (val != 0)
            patches.push_back({static_cast<uint8_t>(i), val});
    }

    int helperSize = static_cast<int>(patches.size()) * 3 + 3;

    // ローダーが $0000-$01FF を上書きするため $0200+ を検索
    int helperBase = -1;
    for (int addr = 0x0200; addr <= 0x8000 - helperSize; addr++)
    {
        bool allZero = true;
        for (int j = 0; j < helperSize; j++)
            if (spc[0x100 + addr + j] != 0) { allZero = false; break; }
        if (allZero) { helperBase = addr; break; }
    }

    if (helperBase < 0) return; // 空きなし: パッチなしで続行

    int h = 0x100 + helperBase;
    for (auto& p : patches)
    {
        spc[h++] = 0x8F;   // MOV dp, #imm
        spc[h++] = p.second;
        spc[h++] = p.first;
    }
    spc[h++] = 0x5F; spc[h++] = origPcLo; spc[h++] = origPcHi; // JMP !origPC

    spc[0x25] = static_cast<uint8_t>(helperBase & 0xFF);
    spc[0x26] = static_cast<uint8_t>(helperBase >> 8);
}

// ---------- upload 実装 ----------

std::string SnesApuLoader::upload(SerialPort& serial,
                                  const uint8_t* driverSpcData, size_t driverSpcSize,
                                  const uint8_t* gameSpcData, size_t gameSpcSize,
                                  ProgressFn onProgress,
                                  const std::string& dllPath)
{
    // 1. SHVC-SOUND リセット
    serial.sendReset();
    std::this_thread::sleep_for(std::chrono::milliseconds(800));
    if (onProgress) onProgress(0.01f);

    // 2. snesapu.dll のロード
    HMODULE hDll = LoadLibraryA(dllPath.c_str());
    if (!hDll)
    {
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "snesapu.dll ロード失敗 (error=%lu, path=%s)",
                 GetLastError(), dllPath.c_str());
        return msg;
    }

    auto fnLoadSPC  = reinterpret_cast<FnLoadSPCFile>  (GetProcAddress(hDll, "LoadSPCFile"));
    auto fnTransmit = reinterpret_cast<FnTransmitSPCEx>(GetProcAddress(hDll, "TransmitSPCEx"));

    if (!fnLoadSPC || !fnTransmit)
    {
        FreeLibrary(hDll);
        return "snesapu.dll に LoadSPCFile / TransmitSPCEx が見つかりません";
    }

    // 3. SPC データの準備 (snesapu は最低 66048 バイト要求)
    static constexpr size_t SNESAPU_MIN_SIZE = 66048;
    std::vector<uint8_t> spcBuf(driverSpcData, driverSpcData + driverSpcSize);
    if (spcBuf.size() < SNESAPU_MIN_SIZE)
        spcBuf.resize(SNESAPU_MIN_SIZE, 0);

    // 3b. ゲーム SPC が指定されていれば BRR サンプルを合成する
    if (gameSpcData != nullptr && gameSpcSize >= 0x10180)
    {
        std::vector<uint8_t> gameBuf(gameSpcData, gameSpcData + gameSpcSize);
        mergeSamples(spcBuf, gameBuf);
    }

    // 4. コールバック経由で SerialPort にアクセスできるようグローバルをセット
    g_serial     = &serial;
    g_readCnt    = 0;
    g_writeCnt   = 0;
    g_onProgress = onProgress;

    // 5. DLL に SPC ファイルを読み込ませる（DP パッチ適用後）
    applyDpPatch(spcBuf);
    fnLoadSPC(spcBuf.data());
    if (onProgress) onProgress(0.02f);

    // 6. TransmitSPCEx でハードウェア転送
    //    transmitType=0x03: 0x01(echo確認付き転送) | 0x02(コールバック使用)
    TRANSMITSPCEXCALLBACK table = {};
    table.cbSize       = sizeof(table);
    table.transmitType = 0x03;
    table.bScript700   = 0;
    table.pCallbackRead  = cbRead;
    table.pCallbackWrite = cbWrite;

    // TransmitSPCEx 前に DOUT0=$AA/$BB を待つ (最大 2 秒、ウォールクロックベース)
    uint8_t preDout0 = 0, preDout1 = 0;
    int aaWaitMs = 0;
    {
        auto aaStart    = std::chrono::steady_clock::now();
        auto aaDeadline = aaStart + std::chrono::milliseconds(2000);
        while (std::chrono::steady_clock::now() < aaDeadline)
        {
            preDout0 = serial.aputRead(0);
            preDout1 = serial.aputRead(1);
            if (preDout0 == 0xAA && preDout1 == 0xBB)
            {
                aaWaitMs = static_cast<int>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - aaStart).count());
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    if (preDout0 != 0xAA || preDout1 != 0xBB)
    {
        FreeLibrary(hDll);
        char msg[192];
        snprintf(msg, sizeof(msg),
                 "SHVC-SOUND boot 失敗: DOUT0=$%02X DOUT1=$%02X ($AA/$BB が来ず 2 秒タイムアウト)",
                 preDout0, preDout1);
        return msg;
    }

    uint32_t result = fnTransmit(&table);

    g_serial     = nullptr;
    g_onProgress = nullptr;
    FreeLibrary(hDll);

    if (result != 0)
    {
        char msg[192];
        snprintf(msg, sizeof(msg),
                 "TransmitSPCEx 失敗: 0x%08X (R=%d W=%d aaWait=%dms)",
                 result, g_readCnt, g_writeCnt, aaWaitMs);
        return msg;
    }

    if (onProgress) onProgress(0.98f);

    // 7. ドライバー起動確認: SPC700 が $CC を DOUT0 に返すまで待つ
    for (int i = 0; i < 500; i++)
    {
        if (serial.aputRead(0) == 0xCC)
        {
            if (onProgress) onProgress(1.0f);
            return "";  // 成功
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    return "ドライバー起動タイムアウト (TransmitSPCEx 完了後に $CC を受信できず)";
}

#endif // _WIN32
