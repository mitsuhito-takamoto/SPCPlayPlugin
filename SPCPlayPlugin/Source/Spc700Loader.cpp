#include "Spc700Loader.h"
#include <thread>
#include <chrono>
#include <vector>
#include <cstdio>

// ========== BRR サンプル合成 ==========
// ゲーム SPC のサンプルディレクトリと BRR データをドライバー SPC に上書きする。
static void mergeSamples(std::vector<uint8_t>& driverSpc, const std::vector<uint8_t>& gameSpc)
{
    if (driverSpc.size() < 0x10180 || gameSpc.size() < 0x10180) return;

    uint8_t dirPage = gameSpc[0x10100 + 0x5D];
    int dirBase = dirPage * 0x100;

    for (int i = 0; i < 0x100; i++)
        driverSpc[0x100 + dirBase + i] = gameSpc[0x100 + dirBase + i];

    int brrStart = 0x10000, brrEnd = 0;
    for (int entry = 0; entry < 64; entry++)
    {
        int eOff = 0x100 + dirBase + entry * 4;
        if (eOff + 1 >= static_cast<int>(gameSpc.size())) break;
        int startAddr = gameSpc[eOff] | (gameSpc[eOff + 1] << 8);
        if (startAddr == 0xFFFF) break;
        if (startAddr < brrStart) brrStart = startAddr;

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

    if (brrEnd > static_cast<int>(driverSpc.size()) - 0x100)
        driverSpc.resize(0x100 + brrEnd, 0);
    for (int i = brrStart; i < brrEnd; i++)
        driverSpc[0x100 + i] = gameSpc[0x100 + i];

    driverSpc[0x10100 + 0x5D] = dirPage;
}

// ========== DSP レジスター初期化パッチ ==========
// snesapu.dll TransmitSPCEx は DSP レジスターをハードウェアに書き込むが、
// IPL ROM ローダーはその処理を行わない。
// そのため、DSP を初期化するインライン SPC700 コードを $0200+ の空き領域に注入し、
// 元の PC の前に実行させる。
//
// SPC700 命令 (インライン MOV 方式):
//   MOV $F2, #reg → 8F reg F2  (DSP アドレスレジスター $00F2 へ書き込み)
//   MOV $F3, #val → 8F val F3  (DSP データレジスター   $00F3 へ書き込み)
//   JMP !abs16    → 5F lo  hi
//
// 先に 20 レジスター版 (123B) を試み、空き不足なら 4 レジスター版 (27B) で代替する。
static void applyDspPatch(std::vector<uint8_t>& spc)
{
    if (spc.size() < 0x10180) return;

    const uint8_t* dsp   = spc.data() + 0x10100;
    const uint8_t pcLo   = spc[0x25];
    const uint8_t pcHi   = spc[0x26];

    // 全ボイス書き込み可能レジスター + グローバルレジスター
    // ENVX($X7)/OUTX($X8)/KON($4C)/KOF($5C)/ENDX($7C) は除外
    // snesapu.dll は全 128 レジスターをスナップショットから復元するため、
    // ボイス別 VOLL/VOLR/ADSR も含め可能な限り再現する。
    static const uint8_t kFull[] = {
        // Voice 0-7: VOLL($X0), VOLR($X1), SRCN($X4), ADSR1($X5), ADSR2($X6)
        0x00,0x01,0x04,0x05,0x06,
        0x10,0x11,0x14,0x15,0x16,
        0x20,0x21,0x24,0x25,0x26,
        0x30,0x31,0x34,0x35,0x36,
        0x40,0x41,0x44,0x45,0x46,
        0x50,0x51,0x54,0x55,0x56,
        0x60,0x61,0x64,0x65,0x66,
        0x70,0x71,0x74,0x75,0x76,
        // Global: MVOLL/R, EVOLL/R, FLG
        0x0C,0x1C,0x2C,0x3C,0x6C,
        // Global: EFB, PMON, NON, EON, DIR, ESA, EDL
        0x0D,0x2D,0x3D,0x4D,0x5D,0x6D,0x7D,
    };
    // 最低限フォールバック (空き不足時)
    static const uint8_t kMinimal[] = {
        0x0C,0x1C,   // MVOLL, MVOLR
        0x6C,        // FLG  (soft reset + mute クリア必須)
        0x5D,        // DIR  (サンプルディレクトリ — 最重要)
    };

    auto tryInject = [&](const uint8_t* regs, int n) -> bool
    {
        const int sz = n * 6 + 3; // レジスターごと 6B + JMP 3B
        for (int a = 0x0200; a <= 0xFFFF - sz; a++)
        {
            bool ok = true;
            for (int j = 0; j < sz && ok; j++)
                if (spc[0x100 + a + j]) ok = false;
            if (!ok) continue;

            int h = 0x100 + a;
            for (int i = 0; i < n; i++)
            {
                uint8_t r = regs[i];
                uint8_t v = dsp[r];
                if (r == 0x6C) v &= ~0xC0u; // FLG: soft reset (bit7) + mute (bit6) 強制クリア
                spc[h++] = 0x8F; spc[h++] = r; spc[h++] = 0xF2; // MOV $F2, #r
                spc[h++] = 0x8F; spc[h++] = v; spc[h++] = 0xF3; // MOV $F3, #v
            }
            spc[h++] = 0x5F; spc[h++] = pcLo; spc[h++] = pcHi; // JMP !origPC

            spc[0x25] = static_cast<uint8_t>(a & 0xFF);
            spc[0x26] = static_cast<uint8_t>(a >> 8);
            return true;
        }
        return false;
    };

    if (!tryInject(kFull,    static_cast<int>(sizeof(kFull))))
         tryInject(kMinimal, static_cast<int>(sizeof(kMinimal)));
}

// ========== 内部ユーティリティ ==========

static bool waitForPort(SerialPort& serial, int portIdx, uint8_t expected, int timeoutMs)
{
    auto start = std::chrono::steady_clock::now();
    while (true)
    {
        if (serial.aputRead(portIdx) == expected) return true;
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutMs) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// ========== SPC700 IPL ROM 転送プロトコル ==========
// SNES S-SMP Bootstrap Protocol を直接実装する。
//
// プロトコル概要 (SNES S-SMP Bootstrap):
//   1. DIN1/2=開始アドレス, DIN3=先頭バイト, DIN0=$CC → OUTS0=$CC を待つ
//   2. 以降のバイトを 1..255 のカウンター (0 をスキップ) と共に送信し
//      各バイトで DIN3=データ, DIN0=カウンター → OUTS0=カウンター を待つ
//   3. 全バイト送信後: DIN1/2=PC, DIN3=0, DIN0=0 → SPC700 が PC へジャンプ
static std::string transmitSpc700(SerialPort& serial,
                                   const std::vector<uint8_t>& spc,
                                   Spc700Loader::ProgressFn onProgress)
{
    if (spc.size() < 0x10100) return "SPC データが不足しています";

    const uint8_t* ram = spc.data() + 0x100;
    const uint16_t pc  = static_cast<uint16_t>(spc[0x25]) |
                         static_cast<uint16_t>(static_cast<uint16_t>(spc[0x26]) << 8);

    // 転送範囲: 先頭/末尾のゼロをスキップ (中間のゼロは含む)
    uint32_t xferStart = 0x0000;
    uint32_t xferEnd   = 0xFFFF;
    while (xferEnd   > 0       && ram[xferEnd]   == 0) --xferEnd;
    while (xferStart < xferEnd && ram[xferStart] == 0) ++xferStart;
    if (xferStart >= xferEnd) return "SPC RAM が空です";

    // 転送開始: アドレス + 先頭バイト + $CC トリガー
    serial.aputWrite(1, static_cast<uint8_t>(xferStart & 0xFF));
    serial.aputWrite(2, static_cast<uint8_t>(xferStart >> 8));
    serial.aputWrite(3, ram[xferStart]);
    serial.aputWrite(0, 0xCC);

    if (!waitForPort(serial, 0, 0xCC, 5000))
        return "SPC700 $CC エコー待ちタイムアウト";

    // バイト転送ループ (ストリーミング方式: バイトごとのエコー待ちなし)
    // SPC700 は 1.024 MHz で動作しポート変化を ~10μs で処理する。
    // Arduino serial は ~0.8ms/byte と十分遅いため SPC700 が追い付けない心配はない。
    const uint32_t totalBytes = xferEnd - xferStart;
    uint8_t counter = 0;

    for (uint32_t i = 1; i <= totalBytes; ++i)
    {
        // カウンターは 1..255 を循環 (0 は実行コマンドのため使用不可)
        counter = (counter == 0xFF) ? 0x01 : static_cast<uint8_t>(counter + 1);

        serial.aputWrite(3, ram[xferStart + i]);
        serial.aputWrite(0, counter);

        if (onProgress && (i % 100) == 0)
        {
            float p = 0.02f + static_cast<float>(i) / static_cast<float>(totalBytes) * 0.95f;
            if (p > 0.97f) p = 0.97f;
            onProgress(p);
        }
    }

    // 実行: DIN1/2=PC, DIN0=0 → SPC700 が PC へジャンプ (エコー待ち不要)
    serial.aputWrite(1, static_cast<uint8_t>(pc & 0xFF));
    serial.aputWrite(2, static_cast<uint8_t>(pc >> 8));
    serial.aputWrite(3, 0);
    serial.aputWrite(0, 0);

    return "";
}

// ========== 公開 API ==========

std::string Spc700Loader::upload(SerialPort& serial,
                                  const uint8_t* driverSpcData, size_t driverSpcSize,
                                  const uint8_t* gameSpcData,   size_t gameSpcSize,
                                  ProgressFn onProgress)
{
    if (driverSpcData == nullptr || driverSpcSize < 0x10100)
        return "SPC ファイルが小さすぎます";

    // 1. SHVC-SOUND リセット
    serial.sendReset();
    std::this_thread::sleep_for(std::chrono::milliseconds(800));
    if (onProgress) onProgress(0.01f);

    // 2. SPC データ準備
    static constexpr size_t SPC_MIN_SIZE = 0x10180;
    std::vector<uint8_t> spcBuf(driverSpcData, driverSpcData + driverSpcSize);
    if (spcBuf.size() < SPC_MIN_SIZE)
        spcBuf.resize(SPC_MIN_SIZE, 0);

    // 3. ゲーム SPC から BRR サンプルをマージ (指定時)
    if (gameSpcData != nullptr && gameSpcSize >= 0x10180)
    {
        std::vector<uint8_t> gameBuf(gameSpcData, gameSpcData + gameSpcSize);
        mergeSamples(spcBuf, gameBuf);
    }

    // 3b. DSP レジスター初期化ヘルパーを注入する
    // (IPL ROM 転送後の DSP はリセット状態のため snesapu.dll 相当の DSP 設定を再現する)
    applyDspPatch(spcBuf);

    // 4. SHVC-SOUND ブート待ち ($AA/$BB)
    uint8_t d0 = 0, d1 = 0;
    {
        auto start    = std::chrono::steady_clock::now();
        auto deadline = start + std::chrono::milliseconds(2000);
        while (std::chrono::steady_clock::now() < deadline)
        {
            d0 = serial.aputRead(0);
            d1 = serial.aputRead(1);
            if (d0 == 0xAA && d1 == 0xBB) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    if (d0 != 0xAA || d1 != 0xBB)
    {
        char msg[192];
        snprintf(msg, sizeof(msg),
                 "SHVC-SOUND boot 失敗: DOUT0=$%02X DOUT1=$%02X ($AA/$BB が来ず 2 秒タイムアウト)",
                 d0, d1);
        return msg;
    }

    // 5. SPC700 IPL ROM プロトコルで転送
    if (auto err = transmitSpc700(serial, spcBuf, onProgress); !err.empty())
        return err;

    // ストリーミング転送後の残留 RX データを除去
    serial.flushRx();

    if (onProgress) onProgress(0.98f);

    // 6. ドライバー起動確認: SPC700 が $CC を DOUT0 に返すまで待つ
    for (int i = 0; i < 500; i++)
    {
        if (serial.aputRead(0) == 0xCC)
        {
            if (onProgress) onProgress(1.0f);
            return "";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    return "ドライバー起動タイムアウト (転送完了後に $CC を受信できず)";
}
