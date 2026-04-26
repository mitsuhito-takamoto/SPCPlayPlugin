using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace SPCPlay
{
    // SPC ファイルを解析し、BRR サンプル情報を取得するクラス
    //
    // SPC ファイルのメモリマップ:
    //   0x00000 - 0x000FF : ヘッダー (256 bytes)
    //   0x00100 - 0x100FF : SPC700 RAM (64KB)
    //   0x10100 - 0x1017F : DSP レジスター (128 bytes)
    //   0x10180 - 0x101BF : 未使用 (64 bytes)
    //   0x101C0 -         : 拡張データ (任意)
    class SpcFileParser
    {
        // ファイル内オフセット
        private const int FileOffsetRam = 0x00100;
        private const int FileOffsetDsp = 0x10100;

        // DSP レジスターアドレス (128 byte 配列内のインデックス)
        //
        // DSP レジスターのアドレス体系: 上位ニブル = ボイス番号(0-7)、下位ニブル = レジスター種別
        //   $x0 = VOL(L)  左ボリューム
        //   $x1 = VOL(R)  右ボリューム
        //   $x2 = P(L)    ピッチ 下位バイト
        //   $x3 = P(H)    ピッチ 上位バイト
        //   $x4 = SRCN    サンプル番号
        //   $x5 = ADSR1   エンベロープ設定1
        //   $x6 = ADSR2   エンベロープ設定2
        //   $x7 = GAIN    ゲイン
        //   $x8 = ENVX    エンベロープ現在値 (読み取り専用)
        //   $x9 = OUTX    サンプル出力値 (読み取り専用)
        //
        // グローバルレジスター:
        //   $0C = MVOL(L) マスターボリューム 左
        //   $1C = MVOL(R) マスターボリューム 右
        //   $4C = KON     キーオン (ビットフラグ, ビットN = ボイスN)
        //   $5C = KOF     キーオフ (ビットフラグ)
        //   $5D = DIR     サンプルディレクトリのページアドレス (実アドレス = DIR * 0x100)
        //   $6C = FLG     DSP フラグ (リセット/ミュート/エコー等)
        private const int DspRegDir = 0x5D;
        private const int DspRegKon = 0x4C;

        // ボイスのレジスターオフセット (ボイスベースアドレスからの相対)
        private const int VoiceRegVolL  = 0x00;
        private const int VoiceRegVolR  = 0x01;
        private const int VoiceRegPitchL = 0x02;
        private const int VoiceRegPitchH = 0x03;
        private const int VoiceRegSrcn  = 0x04;
        private const int VoiceRegAdsr1 = 0x05;
        private const int VoiceRegAdsr2 = 0x06;
        private const int VoiceRegGain  = 0x07;

        public struct SpcHeader
        {
            public ushort PC;
            public byte A, X, Y, PSW, SP;
            public string SongTitle;
            public string GameTitle;
            public string Artist;
        }

        public struct VoiceInfo
        {
            public int Index;
            public byte SrcN;    // 使用するサンプル番号
            public ushort Pitch; // ピッチ値 (12 bit 有効)
            public byte VolL;
            public byte VolR;
            public byte Adsr1;
            public byte Adsr2;
            public byte Gain;
        }

        public struct SampleInfo
        {
            public int Number;
            public ushort StartAddress; // RAM内のBRRデータ開始アドレス
            public ushort LoopAddress;  // RAM内のBRRループアドレス
            public int BlockCount;      // BRR ブロック数 (1ブロック = 9バイト = 16サンプル)
            public int SizeBytes;       // BRR データの合計バイト数
        }

        public class SpcFile
        {
            public SpcHeader Header;
            public byte[] Ram;      // 64KB SPC700 RAM
            public byte[] DspRegs; // 128 bytes DSP レジスター
        }

        // SPC ファイルを読み込み、解析結果を返す
        public static SpcFile Load(string filePath)
        {
            byte[] raw = File.ReadAllBytes(filePath);

            var spc = new SpcFile();

            // ヘッダー解析
            spc.Header.PC  = (ushort)(raw[0x25] | (raw[0x26] << 8));
            spc.Header.A   = raw[0x27];
            spc.Header.X   = raw[0x28];
            spc.Header.Y   = raw[0x29];
            spc.Header.PSW = raw[0x2A];
            spc.Header.SP  = raw[0x2B];

            // ID666 タグ (0x23 == 0x1A の場合は存在する)
            if (raw[0x23] == 0x1A)
            {
                spc.Header.SongTitle = ReadNullTermString(raw, 0x2E, 32);
                spc.Header.GameTitle = ReadNullTermString(raw, 0x4E, 32);
                spc.Header.Artist    = ReadNullTermString(raw, 0xB1, 32);
            }

            // RAM: ファイルの 0x100 から 64KB
            spc.Ram = new byte[65536];
            int ramLen = Math.Min(65536, raw.Length - FileOffsetRam);
            Array.Copy(raw, FileOffsetRam, spc.Ram, 0, ramLen);

            // DSP レジスター: ファイルの 0x10100 から 128 bytes
            spc.DspRegs = new byte[128];
            if (raw.Length >= FileOffsetDsp + 128)
                Array.Copy(raw, FileOffsetDsp, spc.DspRegs, 0, 128);

            return spc;
        }

        // 各ボイス (0-7) のDSPレジスター状態を取得
        public static VoiceInfo[] GetVoices(SpcFile spc)
        {
            var voices = new VoiceInfo[8];
            for (int i = 0; i < 8; i++)
            {
                int vBase = i * 16; // ボイスiのレジスターは DSP[i*16 .. i*16+15]
                voices[i].Index  = i;
                voices[i].VolL   = spc.DspRegs[vBase + VoiceRegVolL];
                voices[i].VolR   = spc.DspRegs[vBase + VoiceRegVolR];
                voices[i].Pitch  = (ushort)(spc.DspRegs[vBase + VoiceRegPitchL]
                                          | (spc.DspRegs[vBase + VoiceRegPitchH] << 8));
                voices[i].SrcN   = spc.DspRegs[vBase + VoiceRegSrcn];
                voices[i].Adsr1  = spc.DspRegs[vBase + VoiceRegAdsr1];
                voices[i].Adsr2  = spc.DspRegs[vBase + VoiceRegAdsr2];
                voices[i].Gain   = spc.DspRegs[vBase + VoiceRegGain];
            }
            return voices;
        }

        // サンプルディレクトリから1エントリを取得し、BRR サイズも計算する
        //
        // サンプルディレクトリの構造:
        //   RAM[DIR*0x100 + N*4 + 0..1] = BRR 開始アドレス (little-endian)
        //   RAM[DIR*0x100 + N*4 + 2..3] = BRR ループアドレス (little-endian)
        //
        // BRR ブロックの構造 (各9バイト):
        //   byte[0] = ヘッダー { シフト量[7:4], フィルター[3:2], ループ[1], 終端[0] }
        //   byte[1..8] = 16サンプル分の4ビット圧縮データ
        public static SampleInfo GetSample(SpcFile spc, int sampleNumber)
        {
            int dirPage = spc.DspRegs[DspRegDir];
            int dirBase = dirPage * 0x100;
            int entryOffset = dirBase + sampleNumber * 4;

            ushort startAddr = (ushort)(spc.Ram[entryOffset]     | (spc.Ram[entryOffset + 1] << 8));
            ushort loopAddr  = (ushort)(spc.Ram[entryOffset + 2] | (spc.Ram[entryOffset + 3] << 8));

            // BRR ブロックを終端フラグが立つまで辿り、ブロック数を数える
            int addr = startAddr;
            int blockCount = 0;
            while (addr + 9 <= spc.Ram.Length)
            {
                byte header = spc.Ram[addr];
                blockCount++;
                addr += 9;
                if ((header & 0x01) != 0) break; // 終端ビットが立ったら終了
                if (blockCount > 8192) break;     // 無限ループ防止
            }

            return new SampleInfo
            {
                Number       = sampleNumber,
                StartAddress = startAddr,
                LoopAddress  = loopAddr,
                BlockCount   = blockCount,
                SizeBytes    = blockCount * 9,
            };
        }

        // BRR データを RAM から抽出して byte 配列として返す
        public static byte[] ExtractBrr(SpcFile spc, SampleInfo sample)
        {
            var brr = new byte[sample.SizeBytes];
            Array.Copy(spc.Ram, sample.StartAddress, brr, 0, sample.SizeBytes);
            return brr;
        }

        // SPC ファイルの解析結果をコンソールに表示する
        public static void PrintReport(string filePath)
        {
            var spc = Load(filePath);

            Console.WriteLine("======================================");
            Console.WriteLine("  SPC ファイル解析レポート");
            Console.WriteLine("======================================");
            Console.WriteLine($"ファイル : {Path.GetFileName(filePath)}");
            if (!string.IsNullOrEmpty(spc.Header.SongTitle))
            {
                Console.WriteLine($"曲名     : {spc.Header.SongTitle}");
                Console.WriteLine($"ゲーム   : {spc.Header.GameTitle}");
                Console.WriteLine($"作曲者   : {spc.Header.Artist}");
            }
            Console.WriteLine();

            // CPU レジスター
            Console.WriteLine("[CPU レジスター]");
            Console.WriteLine($"  PC=${spc.Header.PC:X4}  A=${spc.Header.A:X2}  X=${spc.Header.X:X2}  Y=${spc.Header.Y:X2}  PSW=${spc.Header.PSW:X2}  SP=${spc.Header.SP:X2}");
            Console.WriteLine();

            // サンプルディレクトリのアドレス
            int dirPage = spc.DspRegs[DspRegDir];
            Console.WriteLine($"[DSP DIR レジスター]  ${dirPage:X2}  → サンプルディレクトリ先頭アドレス: ${dirPage * 0x100:X4}");
            Console.WriteLine();

            // ボイス情報
            Console.WriteLine("[ボイス状態 (SPC再生開始時点)]");
            Console.WriteLine($"  {"Voice",-6} {"SRCN",-6} {"Pitch",-8} {"VOL L/R",-10} {"ADSR1",-7} {"ADSR2",-7} {"GAIN",-6}");
            Console.WriteLine($"  {new string('-', 55)}");
            var voices = GetVoices(spc);
            var usedSrcN = new HashSet<int>();
            foreach (var v in voices)
            {
                Console.WriteLine($"  {v.Index,-6} {v.SrcN,-6} ${v.Pitch:X4}   {v.VolL}/{v.VolR,-8} ${v.Adsr1:X2}    ${v.Adsr2:X2}    ${v.Gain:X2}");
                usedSrcN.Add(v.SrcN);
            }
            Console.WriteLine();

            // BRR サンプル一覧
            Console.WriteLine("[BRR サンプルディレクトリ]");
            Console.WriteLine($"  {"#",-4} {"開始アドレス",-14} {"ループアドレス",-14} {"ブロック数",-10} {"バイト数",-10} {"用途"}");
            Console.WriteLine($"  {new string('-', 65)}");
            for (int i = 0; i < 64; i++)
            {
                int entryOffset = dirPage * 0x100 + i * 4;
                if (entryOffset + 3 >= spc.Ram.Length) break;

                ushort start = (ushort)(spc.Ram[entryOffset] | (spc.Ram[entryOffset + 1] << 8));
                if (start == 0x0000 && i > 0) break; // 空エントリで終了

                var sample = GetSample(spc, i);
                string usedBy = usedSrcN.Contains(i) ? $"← Voice で使用中" : "";
                Console.WriteLine($"  [{i,2}] ${sample.StartAddress:X4}         ${sample.LoopAddress:X4}         {sample.BlockCount,-10} {sample.SizeBytes,-10} {usedBy}");
            }
        }

        private static string ReadNullTermString(byte[] data, int offset, int maxLen)
        {
            int end = offset;
            while (end < offset + maxLen && end < data.Length && data[end] != 0)
                end++;
            return Encoding.ASCII.GetString(data, offset, end - offset).Trim();
        }
    }
}
