using System;
using System.IO;
using System.Text;

namespace SPCPlay
{
    // SPC700 MIDI ドライバーバイナリと BRR サンプルデータを合成し、
    // SHVC-SOUND に転送できる完全な SPC ファイルを生成するクラス。
    //
    // 生成する SPC ファイルの RAM レイアウト:
    //   $0000-$01FF : ゼロ (スタック領域)
    //   $0200-$08FF : ドライバーコード + ピッチテーブル (midi_driver.bin)
    //   $3C00-$3FFF : サンプルディレクトリ (ソース SPC より)
    //   $4000-$xxxx : BRR サンプルデータ   (ソース SPC より)
    class SpcBinaryBuilder
    {
        // SPC ファイルフォーマット定数
        // ヘッダー構造:
        //   0x00-0x20 (33 bytes) : マジックストリング
        //   0x21-0x22 ( 2 bytes) : 0x1A 0x1A
        //   0x23      ( 1 byte ) : ID666 タグ有無 (0x1A=あり)
        //   0x24      ( 1 byte ) : マイナーバージョン (0x1E = 30)
        //   0x25-0x26 ( 2 bytes) : CPU レジスター PC
        //   0x27      ( 1 byte ) : CPU レジスター A
        //   0x28      ( 1 byte ) : CPU レジスター X
        //   0x29      ( 1 byte ) : CPU レジスター Y
        //   0x2A      ( 1 byte ) : CPU レジスター PSW (フラグ)
        //   0x2B      ( 1 byte ) : CPU レジスター SP
        //   0x2C-0x2D ( 2 bytes) : 予約 (0)
        //   0x2E-0xFF (210 bytes) : ID666 タグ (曲名・作者など)
        //   0x100     (65536 bytes) : SPC700 RAM (64KB) ← 本体
        //   0x10100   (128 bytes)   : DSP レジスター
        //   0x10180   ( 64 bytes)   : 未使用
        private const int FileOffsetRam = 0x00100;
        private const int FileOffsetDsp = 0x10100;
        private const int SpcFileSize   = 0x10180; // 最小サイズ (66 KB)

        // ドライバーコードの配置先 SPC RAM アドレス
        private const int DriverLoadAddress = 0x0200;

        // DSP レジスターアドレス (初期化用)
        private const byte DspRegMvolL = 0x0C; // マスターボリューム 左
        private const byte DspRegMvolR = 0x1C; // マスターボリューム 右
        private const byte DspRegDir   = 0x5D; // サンプルディレクトリページ
        private const byte DspRegFlg   = 0x6C; // DSP フラグ

        // ドライバーエントリポイント (SPC CPU の PC 初期値)
        private const ushort EntryPoint = 0x0200;

        // SPC ファイルを生成する
        //   driverBinPath : midi_driver.bin のパス
        //   sourceSpcPath : BRR サンプル抽出元の SPC ファイルパス
        //   outputSpcPath : 出力先 SPC ファイルパス
        public static void Build(string driverBinPath, string sourceSpcPath, string outputSpcPath)
        {
            Console.WriteLine("=== SPC バイナリビルド ===");

            // --- Step 1: ドライバーバイナリ読み込み ---
            // midi_driver.bin はアドレス $0200 から始まるバイナリ。
            // オフセット 0 = SPC RAM $0200 に対応する。
            byte[] driverBin = File.ReadAllBytes(driverBinPath);
            Console.WriteLine($"ドライバー: {Path.GetFileName(driverBinPath)}  ({driverBin.Length} bytes, SPC RAM ${DriverLoadAddress:X4}-${DriverLoadAddress + driverBin.Length - 1:X4})");

            // --- Step 2: ソース SPC 読み込み (BRR サンプル取得用) ---
            var sourceSpc = SpcFileParser.Load(sourceSpcPath);
            Console.WriteLine($"ソース SPC: {Path.GetFileName(sourceSpcPath)}");

            // --- Step 3: 64KB の SPC RAM バッファ作成 (全ゼロ) ---
            byte[] ram = new byte[65536];

            // --- Step 4: BRR サンプルデータをコピー ---
            // ソース SPC の RAM からサンプルディレクトリと BRR データを転写する。
            // ドライバーコードは $0200 以降に配置するため、
            // $0000-$01FF と $0900-$3BFF は空のまま (ゼロ)。
            CopySamples(sourceSpc, ram);

            // --- Step 5: ドライバーコードを $0200 に配置 ---
            // midi_driver.bin の先頭バイト = SPC RAM $0200 のバイト
            Array.Copy(driverBin, 0, ram, DriverLoadAddress, driverBin.Length);
            Console.WriteLine($"ドライバーを SPC RAM ${DriverLoadAddress:X4} に配置しました");

            // --- Step 6: DSP レジスター初期値を設定 ---
            // ドライバーの dsp_init() が起動時に設定し直すが、
            // SPC ファイルの仕様として DSP レジスターの初期値も含める。
            byte[] dspRegs = BuildDspRegs(sourceSpc);

            // --- Step 7: SPC ファイルとして書き出し ---
            WriteSpcFile(outputSpcPath, ram, dspRegs);
            Console.WriteLine($"出力: {outputSpcPath}  ({new FileInfo(outputSpcPath).Length} bytes)");
            Console.WriteLine("ビルド完了");
        }

        // ソース SPC からサンプルディレクトリと BRR データを RAM バッファにコピーする
        private static void CopySamples(SpcFileParser.SpcFile spc, byte[] destRam)
        {
            // サンプルディレクトリのページアドレスを取得 (例: $3C → $3C00)
            int dirPage = spc.DspRegs[DspRegDir];
            int dirBase = dirPage * 0x100;

            // サンプルディレクトリをコピー (1 ページ = 256 バイト = 64 エントリ分)
            // 各エントリ 4 バイト (開始アドレス 2B + ループアドレス 2B)
            Array.Copy(spc.Ram, dirBase, destRam, dirBase, 0x100);
            Console.WriteLine($"サンプルディレクトリ: SPC RAM ${dirBase:X4}-${dirBase + 0xFF:X4} をコピー");

            // BRR サンプルデータの末尾アドレスを検索
            int brrStart = FindBrrStart(spc);
            int brrEnd   = FindBrrEnd(spc);
            int brrLength = brrEnd - brrStart;

            Array.Copy(spc.Ram, brrStart, destRam, brrStart, brrLength);
            Console.WriteLine($"BRR サンプル: SPC RAM ${brrStart:X4}-${brrEnd - 1:X4} ({brrLength} bytes) をコピー");
        }

        // BRR サンプルデータの開始アドレスを求める (最も若いアドレス)
        private static int FindBrrStart(SpcFileParser.SpcFile spc)
        {
            int dirPage = spc.DspRegs[DspRegDir];
            int dirBase = dirPage * 0x100;
            int minStart = 0xFFFF;

            for (int i = 0; i < 64; i++)
            {
                int entryOffset = dirBase + i * 4;
                ushort start = (ushort)(spc.Ram[entryOffset] | (spc.Ram[entryOffset + 1] << 8));
                if (start == 0xFFFF) break; // 空エントリで終了
                if (start < minStart) minStart = start;
            }
            return minStart;
        }

        // BRR サンプルデータの末尾アドレスを求める (最も大きい終端アドレス)
        // BRR ブロックは 9 バイト単位。末尾ブロックのヘッダーの bit0 が End フラグ。
        private static int FindBrrEnd(SpcFileParser.SpcFile spc)
        {
            int dirPage = spc.DspRegs[DspRegDir];
            int dirBase = dirPage * 0x100;
            int maxEnd = 0;

            for (int i = 0; i < 64; i++)
            {
                int entryOffset = dirBase + i * 4;
                ushort start = (ushort)(spc.Ram[entryOffset] | (spc.Ram[entryOffset + 1] << 8));
                if (start == 0xFFFF) break;

                // SpcFileParser.GetSample でブロック数 → バイト数を取得
                var sample = SpcFileParser.GetSample(spc, i);
                int end = sample.StartAddress + sample.SizeBytes;
                if (end > maxEnd) maxEnd = end;
            }
            return maxEnd;
        }

        // SPC ファイルに書き込む DSP レジスターの初期値を作成する
        // ドライバーの dsp_init() より先に Mesen がこの状態でロードするため、
        // voice 0 を初期状態から鳴らせる設定を入れておく
        private static byte[] BuildDspRegs(SpcFileParser.SpcFile sourceSpc)
        {
            byte[] dsp = new byte[128];

            // マスターボリューム: 最大 ($7F)
            dsp[DspRegMvolL] = 0x7F;
            dsp[DspRegMvolR] = 0x7F;

            // エコーボリューム: 0 (エコーなし)
            dsp[0x2C] = 0x00; // EVOLL
            dsp[0x3C] = 0x00; // EVOLR
            dsp[0x4D] = 0x00; // EON

            // サンプルディレクトリページ: ソース SPC の値を引き継ぐ
            dsp[DspRegDir] = sourceSpc.DspRegs[DspRegDir];

            // FLG: エコーバッファ書き込み無効 ($20)
            dsp[DspRegFlg] = 0x20;

            // Voice 0 パラメーターをファイル状態に設定しておく。
            // KON=$00 のまま: ドライバーコードが KON=$01 を書いた時に
            // $00→$01 のエッジが発生してキーオンされる。
            dsp[0x00] = 0x7F; // V0VVOLL
            dsp[0x01] = 0x7F; // V0VVOLR
            dsp[0x02] = 0x00; // V0PITCHL (pitch $1000 = C4)
            dsp[0x03] = 0x10; // V0PITCHH
            dsp[0x04] = 0x00; // V0SRCN = sample 0
            dsp[0x05] = 0xFF; // V0ADSR1 = instant attack
            dsp[0x06] = 0xE0; // V0ADSR2 = max sustain
            dsp[0x4C] = 0x00; // KON=$00 (ドライバーが $01 を書くことでエッジ発生)

            return dsp;
        }

        // SPC ファイルフォーマットで書き出す
        private static void WriteSpcFile(string path, byte[] ram, byte[] dspRegs)
        {
            using (var fs = new FileStream(path, FileMode.Create))
            using (var w  = new BinaryWriter(fs))
            {
                // --- ヘッダー (256 バイト) ---

                // マジックストリング (33 バイト)
                // すべての SPC ファイルはこの文字列で始まる
                w.Write(Encoding.ASCII.GetBytes("SNES-SPC700 Sound File Data v0.30"));

                // ヘッダー識別バイト
                w.Write((byte)0x1A); // 固定値
                w.Write((byte)0x1A); // 固定値
                w.Write((byte)0x1A); // ID666 タグあり
                w.Write((byte)0x1E); // マイナーバージョン 30

                // CPU レジスター初期値
                // PC = $0200: SPC700 はリセット後ここから実行を開始する
                w.Write((ushort)EntryPoint); // PC
                w.Write((byte)0x00);         // A
                w.Write((byte)0x00);         // X
                w.Write((byte)0x00);         // Y
                w.Write((byte)0x00);         // PSW (フラグ, 初期状態はすべて 0)
                w.Write((byte)0xEF);         // SP  (ドライバーが $CF に設定し直す)
                w.Write((ushort)0x0000);     // 予約

                // ID666 タグ (210 バイト, offset 0x2E-0xFF)
                // テキスト形式の ID666 タグ。
                // バイナリ形式との判定は「日付フィールド (offset 0x70) に '/' があるか」で行う
                // プレイヤーが多いため、有効な MM/DD/YYYY 形式の日付を必ず入れる。
                byte[] id666 = new byte[210];
                WriteNullTermString(id666,  0, "MIDI Driver",    32); // 曲名
                WriteNullTermString(id666, 32, "Yoshi's Island", 32); // ゲーム名
                // 日付フィールド (offset 0x70, 11 bytes): テキスト形式と認識させるための日付
                WriteNullTermString(id666, 0x70, "01/01/2024", 11);
                // 再生時間 (offset 0x7B, 3 bytes ASCII): 600 秒 = 10 分
                id666[0x7B] = (byte)'6';
                id666[0x7C] = (byte)'0';
                id666[0x7D] = (byte)'0';
                // フェード時間 (offset 0x7E, 5 bytes ASCII): 5000 ms
                WriteNullTermString(id666, 0x7E, "05000", 6);
                w.Write(id666);

                // 合計 256 バイト = 0x100 ✓

                // --- SPC700 RAM (65536 バイト = 64 KB) ---
                w.Write(ram);

                // --- DSP レジスター (128 バイト) ---
                w.Write(dspRegs);

                // --- 未使用領域 (64 バイト) ---
                // SpcFileSize = 0x10180 まで埋める
                w.Write(new byte[64]);
            }
        }

        // バイト配列に null 終端 ASCII 文字列を書き込むヘルパー
        private static void WriteNullTermString(byte[] buf, int offset, string s, int maxLen)
        {
            byte[] src = Encoding.ASCII.GetBytes(s);
            int len = Math.Min(src.Length, maxLen - 1);
            Array.Copy(src, 0, buf, offset, len);
            // 残りはゼロ (null 終端) なので何もしなくてよい
        }

        // コマンドライン用のラッパー (引数チェック込み)
        public static void RunFromArgs(string[] args)
        {
            // 使い方: --build-driver <driver.bin> <source.spc> <output.spc>
            if (args.Length != 4)
            {
                Console.WriteLine("Usage: SPCPlay.exe --build-driver <driver.bin> <source.spc> <output.spc>");
                Console.WriteLine("Example:");
                Console.WriteLine("  SPCPlay.exe --build-driver spc700/midi_driver.bin");
                Console.WriteLine("              \"Flower Garden.spc\" custom_driver.spc");
                return;
            }

            string driverBin  = args[1];
            string sourceSpc  = args[2];
            string outputSpc  = args[3];

            if (!File.Exists(driverBin))
            {
                Console.WriteLine($"エラー: ドライバーバイナリが見つかりません: {driverBin}");
                return;
            }
            if (!File.Exists(sourceSpc))
            {
                Console.WriteLine($"エラー: ソース SPC が見つかりません: {sourceSpc}");
                return;
            }

            Build(driverBin, sourceSpc, outputSpc);
        }
    }
}
