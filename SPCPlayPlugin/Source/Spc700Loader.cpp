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

// ========== ポート待機ユーティリティ ==========

// エコー検証用ポーリング: スリープなし (各 aputRead が ~0.7ms かかるためスリープ不要)
static bool waitEcho(SerialPort& serial, uint8_t expected, int timeoutMs)
{
    auto start = std::chrono::steady_clock::now();
    while (true)
    {
        if (serial.aputRead(0) == expected) return true;
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutMs) return false;
    }
}

// ========== LocalTransmitSPC プロトコル ==========
// SNESAPU.dll の LocalTransmitSPC と同じ 2 ステージ方式で SPC データを転送する。
//
// Stage 1: IPL ROM で memloader を SPC RAM $0006 へアップロードし実行
// Stage 2: memloader/bootcode 経由で以下を 3 バイトチャンク + エコー検証で転送
//   a) DSP レジスター $00-$7F
//   b) SPC RAM $0100-$FFFF
//   c) SPC RAM $00-$EF (bootcode が担当)
//
// 最後に bootcode が CPU レジスター・スタックを復元して元の PC へ RETI で復帰。
static std::string transmitLocalSPC(SerialPort& serial,
                                     std::vector<uint8_t>& spc,
                                     Spc700Loader::ProgressFn onProgress)
{
    if (spc.size() < 0x10180) return "SPC データが不足しています";

    // ---- SPC ファイルヘッダーから CPU レジスターを取得 ----
    const uint8_t spc_pcl = spc[0x25];
    const uint8_t spc_pch = spc[0x26];
    const uint8_t spc_a   = spc[0x27];
    const uint8_t spc_x   = spc[0x28];
    const uint8_t spc_y   = spc[0x29];
    const uint8_t spc_psw = spc[0x2A];
    const uint8_t spc_sp  = spc[0x2B];

    uint8_t* const ram = spc.data() + 0x100;   // SPC RAM $0000-$FFFF
    uint8_t* const dsp = spc.data() + 0x10100; // DSP レジスター $00-$7F (128 バイト)

    // ---- memloader バイトコード (SNESAPU.cpp LocalTransmitSPC と同一) ----
    // SPC700 が $0006 から実行:
    //   タイマー設定 → DSP ループ (3バイト/回) → RAM $0100-$FFFF ループ → JMP bootcode
    uint8_t memloader[] = {
        0x8f, 0x00, 0xfa,                          // [1]  Timer0 値 (後でパッチ)
        0x8f, 0x00, 0xfb,                          // [4]  Timer1 値 (後でパッチ)
        0x8f, 0x00, 0xfc,                          // [7]  Timer2 値 (後でパッチ)
        0xe4, 0xfd, 0xe4, 0xfe, 0xe4, 0xff,        // タイマーカウンタークリア
        0xcd, 0x00, 0x8d, 0x00,                    // MOV X,#0; MOV Y,#0
        // LDSP_A: DSP ループ (Y = DSP レジスター番号)
        0xd8, 0xf4, 0x3d, 0x3e, 0xf4, 0xd0, 0xfc, // エコー待ち (X を DOUT0 に書いて DIN0==X を待つ)
        0xcb, 0xf2, 0xfa, 0xf5, 0xf3, 0xfc,        // DSP[Y]   = DIN1; Y++
        0xcb, 0xf2, 0xfa, 0xf6, 0xf3, 0xfc,        // DSP[Y]   = DIN2; Y++
        0x30, 0x08,                                // BMI EXIT (Y >= $80 で終了)
        0xcb, 0xf2, 0xfa, 0xf7, 0xf3, 0xfc,        // DSP[Y]   = DIN3; Y++
        0x2f, 0xe3,                                // BRA LDSP_A
        // RAM ローダー $0100-$FFFF (dp+4:5 = 書き込みポインター)
        0xab, 0x05, 0x8d, 0x00,                    // INC dp+5 ($0000→$0100); MOV Y,#0
        // LRAM_A:
        0xd8, 0xf4, 0x3d, 0x3e, 0xf4, 0xd0, 0xfc, // エコー待ち
        0xe4, 0xf5, 0xd7, 0x04, 0x3a, 0x04,        // *ptr++ = DIN1
        0xe4, 0xf6, 0xd7, 0x04, 0x3a, 0x04,        // *ptr++ = DIN2
        0xe4, 0xf7, 0xd7, 0x04, 0x3a, 0x04,        // *ptr++ = DIN3
        0xd0, 0xe5,                                // BNE LRAM_A (ptr の高バイトが 0 になるまで)
        // EXIT: bootcode へジャンプ
        0x8d, 0x00,                                // MOV Y,#0
        0x5f, 0x00, 0x00                           // JMP [82,83] bootcode アドレス (後でパッチ)
    };
    static_assert(sizeof(memloader) == 84, "memloader size check");

    // ---- bootcode バイトコード (SNESAPU.cpp LocalTransmitSPC と同一) ----
    // SPC RAM の空き領域に埋め込む。
    // $00-$EF の RAM を受信し、CPU レジスターを復元して元の PC へ RETI。
    //
    // オフセット 31 (=BOOT_OFFSET) 以降の各 #imm 位置を後でパッチする:
    //   +0x01=32: SPC_CONTROL  +0x04=35: PORT0  +0x09=40: PORT1
    //   +0x0E=45: PORT2  +0x13=50: PORT3  +0x1B=58: DSP_FLG
    //   +0x21=64: DSP_KON  +0x24=67: DSP_REGADD  +0x27=70: SP
    //   +0x2A=73: A  +0x2C=75: Y  +0x2E=77: X
    uint8_t bootcode[] = {
        // RAM $00-$EF ローダー (Y = 書き込みアドレス)
        0xd8, 0xf4, 0x3d, 0x3e, 0xf4, 0xd0, 0xfc, // 0-6:  LRAM_A エコー待ち
        0xe4, 0xf5, 0xd6, 0x00, 0x00, 0xfc,        // 7-12: [Y]=DIN1; Y++
        0xe4, 0xf6, 0xd6, 0x00, 0x00, 0xfc,        // 13-18:[Y]=DIN2; Y++
        0xe4, 0xf7, 0xd6, 0x00, 0x00, 0xfc,        // 19-24:[Y]=DIN3; Y++
        0xad, 0xf0, 0xd0, 0xe3,                    // 25-28:CMP Y,#$F0; BNE LRAM_A
        0xd8, 0xf4,                                // 29-30:MOV $F4,X (完了エコー) ←BOOT_OFFSET=31
        // レジスター復元 (各 #imm をパッチ)
        0x8f, 0x00, 0xf1,                          // 31-33: MOV $F1,#SPC_CONTROL (+01=32)
        0x78, 0x00, 0xf4, 0xd0, 0xfb,              // 34-38: CMP $F4,#PORT0; BNE (+04=35)
        0x78, 0x00, 0xf5, 0xd0, 0xfb,              // 39-43: CMP $F5,#PORT1; BNE (+09=40)
        0x78, 0x00, 0xf6, 0xd0, 0xfb,              // 44-48: CMP $F6,#PORT2; BNE (+0E=45)
        0x78, 0x00, 0xf7, 0xd0, 0xfb,              // 49-53: CMP $F7,#PORT3; BNE (+13=50)
        0x8f, 0x6c, 0xf2, 0x8f, 0x00, 0xf3,        // 54-59: MOV $F2,#$6C; MOV $F3,#FLG (+1B=58)
        0x8f, 0x4c, 0xf2, 0x8f, 0x00, 0xf3,        // 60-65: MOV $F2,#$4C; MOV $F3,#KON (+21=64)
        0x8f, 0x00, 0xf2,                          // 66-68: MOV $F2,#REGADD (+24=67)
        0xcd, 0x00, 0xbd,                          // 69-71: MOV X,#SP; MOV SP,X (+27=70)
        0xe8, 0x00,                                // 72-73: MOV A,#A (+2A=73)
        0x8d, 0x00,                                // 74-75: MOV Y,#Y (+2C=75)
        0xcd, 0x00,                                // 76-77: MOV X,#X (+2E=77)
        0x7f                                       // 78:    RETI → PSW/PC をスタックから復元
    };
    static_assert(sizeof(bootcode) == 79, "bootcode size check");

    // ---- memloader: タイマー値をパッチ ----
    memloader[0x01] = ram[0xFA]; // Timer0
    memloader[0x04] = ram[0xFB]; // Timer1
    memloader[0x07] = ram[0xFC]; // Timer2

    // ---- bootcode: レジスター値をパッチ ----
    const int BO = 31; // BOOT_OFFSET
    bootcode[BO + 0x01] = ram[0xF1] & 0x0F; // SPC_CONTROL (タイマービットのみ)
    bootcode[BO + 0x04] = ram[0xF4];         // PORT0 元値
    bootcode[BO + 0x09] = ram[0xF5];         // PORT1 元値
    bootcode[BO + 0x0E] = ram[0xF6];         // PORT2 元値
    bootcode[BO + 0x13] = ram[0xF7];         // PORT3 元値
    bootcode[BO + 0x1B] = dsp[0x6C];         // DSP FLG 元値
    bootcode[BO + 0x21] = dsp[0x4C];         // DSP KON 元値
    bootcode[BO + 0x24] = ram[0xF2];         // DSP REGADD 元値
    bootcode[BO + 0x27] = static_cast<uint8_t>((spc_sp - 3) & 0xFF); // RETI 後の SP
    bootcode[BO + 0x2A] = spc_a;
    bootcode[BO + 0x2C] = spc_y;
    bootcode[BO + 0x2E] = spc_x;

    // ---- PC/PSW を SPC スタックに積む (RETI で復元) ----
    // スタック ($0100 + SP): 上位アドレスから PCH, PCL, PSW の順
    ram[0x100 + ((spc_sp - 0) & 0xFF)] = spc_pch;
    ram[0x100 + ((spc_sp - 1) & 0xFF)] = spc_pcl;
    ram[0x100 + ((spc_sp - 2) & 0xFF)] = spc_psw;

    // ---- bootcode 配置領域を探す (SPC RAM の上位から連続ゼロ領域) ----
    const int bootcodeSize = static_cast<int>(sizeof(bootcode));
    int bootptr = -1;

    // Pass 1: 完全ゼロ
    {
        int count = 0;
        for (int addr = 0xFFBF; addr >= 0x0100 && bootptr < 0; addr--)
        {
            count = (ram[addr] == 0x00) ? count + 1 : 0;
            if (count == bootcodeSize) bootptr = addr;
        }
    }
    // Pass 2: ゼロまたは 0xFF (エコーバッファ等)
    if (bootptr < 0)
    {
        int count = 0;
        for (int addr = 0xFFBF; addr >= 0x0100 && bootptr < 0; addr--)
        {
            count = (ram[addr] == 0x00 || ram[addr] == 0xFF) ? count + 1 : 0;
            if (count == bootcodeSize) bootptr = addr;
        }
    }
    if (bootptr < 0) return "bootcode 配置領域が見つかりません";

    // ---- bootcode を SPC RAM に埋め込む ----
    for (int i = 0; i < bootcodeSize; i++)
        ram[bootptr + i] = bootcode[i];

    // ---- memloader に bootcode アドレスをパッチ (JMP の lo/hi) ----
    memloader[sizeof(memloader) - 2] = static_cast<uint8_t>(bootptr & 0xFF);
    memloader[sizeof(memloader) - 1] = static_cast<uint8_t>(bootptr >> 8);

    // ---- 転送中は DSP をミュート (bootcode が元値に復元する) ----
    dsp[0x6C] = 0x40 | 0x20; // FLG: MUTE(bit6) | ECEN(bit5=エコー無効)
    dsp[0x4C] = 0x00;        // KON: 全ボイス OFF

    // ====================================================================
    //   SHVC-SOUND ブート待ち ($AA/$BB)
    // ====================================================================
    {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
        uint8_t d0 = 0, d1 = 0;
        while (std::chrono::steady_clock::now() < deadline)
        {
            d0 = serial.aputRead(0);
            d1 = serial.aputRead(1);
            if (d0 == 0xAA && d1 == 0xBB) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (d0 != 0xAA || d1 != 0xBB)
        {
            char msg[192];
            std::snprintf(msg, sizeof(msg),
                "SHVC-SOUND boot 失敗: DOUT0=$%02X DOUT1=$%02X ($AA/$BB が来ず 2 秒タイムアウト)",
                d0, d1);
            return msg;
        }
    }
    if (onProgress) onProgress(0.02f);

    // ====================================================================
    //   Stage 1: IPL ROM で memloader を $0006 へアップロード
    //   (SNESAPU apu_initTransfer(0x0006) 相当)
    // ====================================================================

    // $CC ハンドシェイク: DIN1=1, DIN2=addr_lo, DIN3=addr_hi, DIN0=$CC → DOUT0=$CC
    serial.aputWrite(1, 0x01);  // non-zero
    serial.aputWrite(2, 0x06);  // addr_lo
    serial.aputWrite(3, 0x00);  // addr_hi
    serial.aputWrite(0, 0xCC);
    if (!waitEcho(serial, 0xCC, 2000))
        return "IPL ROM $CC エコー待ちタイムアウト";

    // memloader を 1 バイトずつエコー検証付きで転送
    // (DIN1 = データ, DIN0 = カウンター, DOUT0 = エコー)
    int port0 = 0;
    for (size_t i = 0; i < sizeof(memloader); i++)
    {
        serial.aputWrite(1, memloader[i]);
        serial.aputWrite(0, static_cast<uint8_t>(port0));
        if (!waitEcho(serial, static_cast<uint8_t>(port0), 500))
            return "memloader 転送タイムアウト";
        port0 = (port0 + 1) & 0xFF;
    }

    // IPL ROM 終了 & memloader 実行開始
    // (SNESAPU apu_endTransfer(0x0006) 相当:
    //  DIN1=0, DIN2=addr_lo, DIN3=addr_hi, DIN0=echo+2 でダミーバイト書き込みと実行トリガー)
    {
        uint8_t echo = serial.aputRead(0);
        int trigger = (static_cast<int>(echo) + 2) & 0xFF;
        if (trigger == 0) trigger = 2;
        serial.aputWrite(1, 0x00);
        serial.aputWrite(3, 0x00);
        serial.aputWrite(2, 0x06);
        serial.aputWrite(0, static_cast<uint8_t>(trigger));
    }

    // memloader 起動確認: memloader が DOUT0=0 を書くまで待つ
    if (!waitEcho(serial, 0x00, 2000))
        return "memloader 起動タイムアウト";
    if (onProgress) onProgress(0.03f);

    // ====================================================================
    //   Stage 2: 3 バイトチャンク + エコー検証で DSP/RAM を転送
    // ====================================================================
    int j = 0x01; // チャンクカウンター (1 から開始)

    // -- DSP レジスター $00-$7F (43 チャンク) --
    for (int i = 0x00; i < 0x81; i += 3, j = (j + 1) & 0xFF)
    {
        serial.aputWrite(1, dsp[i]);
        serial.aputWrite(2, dsp[i + 1]);
        if (i < 0x7E) serial.aputWrite(3, dsp[i + 2]); // 最終チャンクは 2 バイトのみ
        serial.aputWrite(0, static_cast<uint8_t>(j));
        if (!waitEcho(serial, static_cast<uint8_t>(j), 500))
            return "DSP 転送タイムアウト";
    }
    if (onProgress) onProgress(0.05f);

    // -- SPC RAM $0100-$FFFF (21760 チャンク) --
    for (int i = 0x0100; i < 0x10000; i += 3, j = (j + 1) & 0xFF)
    {
        serial.aputWrite(1, ram[i]);
        serial.aputWrite(2, ram[i + 1]);
        serial.aputWrite(3, ram[i + 2]);
        serial.aputWrite(0, static_cast<uint8_t>(j));
        if (!waitEcho(serial, static_cast<uint8_t>(j), 500))
            return "RAM 転送タイムアウト ($0100-$FFFF)";

        if (onProgress && ((i & 0x2FF) == 0x100))
        {
            float p = 0.05f + static_cast<float>(i - 0x100) / static_cast<float>(0xFF00) * 0.85f;
            onProgress(p < 0.90f ? p : 0.90f);
        }
    }

    // -- SPC RAM $00-$EF (80 チャンク, bootcode が書き込み) --
    for (int i = 0x00; i < 0xF0; i += 3, j = (j + 1) & 0xFF)
    {
        serial.aputWrite(1, ram[i]);
        serial.aputWrite(2, ram[i + 1]);
        serial.aputWrite(3, ram[i + 2]);
        serial.aputWrite(0, static_cast<uint8_t>(j));
        if (!waitEcho(serial, static_cast<uint8_t>(j), 500))
            return "RAM 転送タイムアウト ($00-$EF)";
    }
    if (onProgress) onProgress(0.95f);

    // ---- SPC ポートを元値に復元 (bootcode がこれを待って処理を完了する) ----
    serial.aputWrite(0, ram[0xF4]);
    serial.aputWrite(1, ram[0xF5]);
    serial.aputWrite(2, ram[0xF6]);
    serial.aputWrite(3, ram[0xF7]);

    // ---- bootcode が RETI で元 PC に復帰するまで安定化待ち ----
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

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

    // 4. LocalTransmitSPC プロトコルで転送
    if (auto err = transmitLocalSPC(serial, spcBuf, onProgress); !err.empty())
        return err;

    serial.flushRx();
    if (onProgress) onProgress(0.98f);

    // 5. ドライバー起動確認: SPC700 が $CC を DOUT0 に返すまで待つ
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
