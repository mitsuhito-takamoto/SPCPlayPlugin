using System;
using System.IO;
using System.IO.Ports;
using System.Runtime.InteropServices;
using System.Threading;

namespace SPCPlay
{
    class Program
    {
        public delegate int CallbackPortReadP(int address);
        public delegate void CallbackPortWriteP(int address, int data);

        [StructLayout(LayoutKind.Sequential)]
        public struct TRANSMITSPCEXCALLBACK
        {
            public uint cbSize;
            public uint transmitType;
            public uint bScript700;
            public CallbackPortReadP pCallbackRead;
            public CallbackPortWriteP pCallbackWrite;
        }

        [DllImport("snesapu.dll")]
        public static extern void LoadSPCFile(byte[] pFile);

        [DllImport("snesapu.dll")]
        public static extern uint TransmitSPCEx(ref TRANSMITSPCEXCALLBACK table);

        // DSPVoice 構造体の定義
        [StructLayout(LayoutKind.Sequential)]
        public struct DSPVoice
        {
            public sbyte volL;          // Volume Left (s8)
            public sbyte volR;          // Volume Right (s8)
            public ushort pitch;        // Pitch (u16)
            public byte srcn;           // Sound source being played back (u8)

            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 2)]
            public byte[] adsr;         // Envelope rates for attack, decay, and sustain (u8[2])

            public byte gain;           // Envelope gain (u8)
            public sbyte envx;          // Current envelope height (s8)
            public sbyte outx;          // Current sample being output (s8)

            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 6)]
            public sbyte[] __r;         // Reserved bytes (s8[6])
        }

        // DSPFIR 構造体の定義
        [StructLayout(LayoutKind.Sequential)]
        public struct DSPFIR
        {
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 15)]
            public sbyte[] __r;         // Reserved bytes (s8[15])

            public sbyte c;             // Filter coefficient (s8)
        }

        [StructLayout(LayoutKind.Explicit)]
        public struct DSPReg
        {
            // Voice registers (8 DSPVoice structures)
            [FieldOffset(0)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
            public DSPVoice[] voice;

            // Global registers (struct with specific offsets)
            [FieldOffset(0)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r00;

            [FieldOffset(12)]
            public sbyte mvolL;

            [FieldOffset(13)]
            public sbyte efb;

            [FieldOffset(14)]
            public sbyte __r0E;

            [FieldOffset(15)]
            public sbyte c0;

            [FieldOffset(16)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r10;

            [FieldOffset(28)]
            public sbyte mvolR;

            [FieldOffset(29)]
            public sbyte __r1D;

            [FieldOffset(30)]
            public sbyte __r1E;

            [FieldOffset(31)]
            public sbyte c1;

            [FieldOffset(32)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r20;

            [FieldOffset(44)]
            public sbyte evolL;

            [FieldOffset(45)]
            public byte pmon;

            [FieldOffset(46)]
            public sbyte __r2E;

            [FieldOffset(47)]
            public sbyte c2;

            [FieldOffset(48)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r30;

            [FieldOffset(60)]
            public sbyte evolR;

            [FieldOffset(61)]
            public byte non;

            [FieldOffset(62)]
            public sbyte __r3E;

            [FieldOffset(63)]
            public sbyte c3;

            [FieldOffset(64)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r40;

            [FieldOffset(76)]
            public byte kon;

            [FieldOffset(77)]
            public byte eon;

            [FieldOffset(78)]
            public sbyte __r4E;

            [FieldOffset(79)]
            public sbyte c4;

            [FieldOffset(80)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r50;

            [FieldOffset(92)]
            public byte kof;

            [FieldOffset(93)]
            public byte dir;

            [FieldOffset(94)]
            public sbyte __r5E;

            [FieldOffset(95)]
            public sbyte c5;

            [FieldOffset(96)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r60;

            [FieldOffset(108)]
            public byte flg;

            [FieldOffset(109)]
            public byte esa;

            [FieldOffset(110)]
            public sbyte __r6E;

            [FieldOffset(111)]
            public sbyte c6;

            [FieldOffset(112)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 12)]
            public sbyte[] __r70;

            [FieldOffset(124)]
            public byte endx;

            [FieldOffset(125)]
            public byte edl;

            [FieldOffset(126)]
            public sbyte __r7E;

            [FieldOffset(127)]
            public sbyte c7;

            // FIR filter (8 DSPFIR structures)
            [FieldOffset(0)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
            public DSPFIR[] fir;

            // reg array (128 u8 bytes)
            [FieldOffset(0)]
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 128)]
            public byte[] reg;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct Voice
        {
            // Voice
            public ushort vAdsr;      // ADSR parameters when KON was written
            public byte vGain;        // Gain parameters when KON was written
            public byte vRsv;         // Changed ADSR/Gain parameters flag
            public IntPtr sIdx;       // Pointer to current sample in sBuf (s16*)

            // Waveform
            public IntPtr bCur;       // Pointer to current block (void*)
            public byte bHdr;         // Block Header for current block
            public byte mFlg;         // Mixing flags (see MixF)

            // Envelope
            public byte eMode;        // [3-0] Current mode (see EnvM), [6-4] ADSR mode to switch into from Gain, [7] Envelope is idle
            public byte eRIdx;        // Index in RateTab (0-31)
            public uint eRate;        // Rate of envelope adjustment (16.16)
            public uint eCnt;         // Sample counter (16.16)
            public uint eVal;         // Current envelope value
            public int eAdj;          // Amount to adjust envelope height
            public uint eDest;        // Envelope Destination

            // Visualization
            public int vMaxL;         // Maximum absolute sample output (Left)
            public int vMaxR;         // Maximum absolute sample output (Right)

            // Samples
            public short sP1;         // Last sample decompressed (prev1)
            public short sP2;         // Second to last sample (prev2)

            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 8)]
            public short[] sBufP;     // Last 8 samples from previous block (needed for inter.)

            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 16)]
            public short[] sBuf;      // 32 bytes for decompressed sample blocks

            // Mixing
            public float mTgtL;       // Target volume (floating-point routine only) (Left)
            public float mTgtR;       // Target volume (floating-point routine only) (Right)
            public int mChnL;         // Channel Volume (-24.7) (Left)
            public int mChnR;         // Channel Volume (-24.7) (Right)
            public uint mRate;        // Pitch Rate after modulation (16.16)
            public ushort mDec;       // Pitch Decimal (.16) (used as delta for interpolation)
            public byte mSrc;         // Current source number
            public byte mKOn;         // Delay time from writing KON to output
            public uint mOrgP;        // Original pitch rate converted from the DSP (16.16)
            public int mOut;          // Last sample output before channel volume (used for pitch mod)
        }

        [DllImport("snesapu.dll", CallingConvention = CallingConvention.Cdecl)]
        public static extern uint GetAPUData(out IntPtr ppRAM, out IntPtr ppXRAM, out IntPtr ppOutPort,out IntPtr ppT64Cnt, out IntPtr ppDSP, out IntPtr ppVoice,out IntPtr ppVMMaxL, out IntPtr ppVMMaxR);

        private static SerialPort serialPort;

        private static int APURead(int address)
        {
            Program.serialPort.Write(String.Format("R{0}\n", address));
            while (Program.serialPort.BytesToRead < 4) ;
            string readLine = Program.serialPort.ReadLine();
            return Convert.ToInt32(readLine.Substring(1, 2), 16);
        }

        private static void APUWrite(int address, int data)
        {
            Program.serialPort.Write(String.Format("W{0}{1:X2}\n", address, data));
        }

        private static CallbackPortReadP dRead = new CallbackPortReadP(Program.APURead);
        private static CallbackPortWriteP dWrite = new CallbackPortWriteP(Program.APUWrite);

        // TransmitSPCEx のローダーが SPC RAM $0000-$01FF を上書きして SRCN 等を破壊するため、
        // DP[$50-$5F/$70-$7F] を復元するヘルパーを $0200+ のゼロ領域に挿入する。
        static byte[] CreateDpPatchedSpc(byte[] spcData)
        {
            byte[] mod = (byte[])spcData.Clone();

            byte origPcLo = mod[0x25];
            byte origPcHi = mod[0x26];
            int  origPc   = (origPcHi << 8) | origPcLo;

            var patches = new System.Collections.Generic.List<int[]>();
            for (int i = 0; i <= 0xFF; i++)
            {
                if (!((i >= 0x50 && i <= 0x5F) || (i >= 0x70 && i <= 0x7F))) continue;
                if (spcData[0x100 + i] != 0)
                    patches.Add(new int[] { i, spcData[0x100 + i] });
            }

            int helperSize = 3 * patches.Count + 3;

            // ローダーが $0000-$01FF を上書きするため $0200+ を検索
            int helperBase = -1;
            for (int startAddr = 0x0200; startAddr <= 0x8000 - helperSize; startAddr++)
            {
                bool allZero = true;
                for (int j = 0; j < helperSize; j++)
                {
                    if (spcData[0x100 + startAddr + j] != 0) { allZero = false; break; }
                }
                if (allZero) { helperBase = startAddr; break; }
            }

            if (helperBase < 0)
            {
                int sp = mod[0x2B] & 0xFF;
                int stackHelper = 0x0100 + sp - helperSize + 1;
                if (stackHelper >= 0x0100 && stackHelper <= 0x0100 + sp)
                    helperBase = stackHelper;
            }

            if (helperBase < 0)
            {
                Console.WriteLine("[DP修正] スペース不足でパッチをスキップします (helperSize=" + helperSize + ")");
                return mod;
            }

            int h = 0x100 + helperBase;
            foreach (var p in patches)
            {
                mod[h++] = 0x8F;           // MOV dp, #imm
                mod[h++] = (byte)p[1];
                mod[h++] = (byte)p[0];
            }
            mod[h++] = 0x5F; mod[h++] = origPcLo; mod[h++] = origPcHi; // JMP !origPC

            mod[0x25] = (byte)(helperBase & 0xFF);
            mod[0x26] = (byte)(helperBase >> 8);

            Console.WriteLine(string.Format(
                "[DP修正] helper=${0:X4}-${1:X4}  {2}個のSRCN/ボイスパラメーターをパッチ  JMP ${3:X4}",
                helperBase, helperBase + helperSize - 1, patches.Count, origPc));

            return mod;
        }

        static void Main(string[] args)
        {
            // SPC 解析モード: 引数が "--analyze <spcファイル>" の場合
            if (args.Length == 2 && args[0] == "--analyze")
            {
                SpcFileParser.PrintReport(args[1]);
                return;
            }

            // ドライバービルドモード: "--build-driver <driver.bin> <source.spc> <output.spc>"
            if (args.Length >= 1 && args[0] == "--build-driver")
            {
                SpcBinaryBuilder.RunFromArgs(args);
                return;
            }

            // MIDI デバイス一覧表示: "--list-midi"
            if (args.Length == 1 && args[0] == "--list-midi")
            {
                MidiPlayer.ListDevices();
                return;
            }

            // MIDI 演奏モード: "--play-midi <COM port> <spc file> [MIDI device index]"
            if (args.Length >= 1 && args[0] == "--play-midi")
            {
                RunMidiMode(args);
                return;
            }

            if (args.Length != 2)
            {
                Console.WriteLine("Usage: {0} <serial port> <path to .spc file>", Environment.GetCommandLineArgs()[0]);
                Console.WriteLine("       {0} --analyze <path to .spc file>", Environment.GetCommandLineArgs()[0]);
                Console.WriteLine("       {0} --build-driver <driver.bin> <source.spc> <output.spc>", Environment.GetCommandLineArgs()[0]);
                Console.WriteLine("       {0} --list-midi", Environment.GetCommandLineArgs()[0]);
                Console.WriteLine("       {0} --play-midi <serial port> <spc file> [MIDI device index]", Environment.GetCommandLineArgs()[0]);
                return;
            }

            byte[] spcData = File.ReadAllBytes(args[1]);

            // SPCファイルのヘッダー情報を表示（デバッグ用）
            //Console.WriteLine("SPC Header Information:");
            //for (int i = 0; i < 256; i++)
            //{
            //    Console.Write($"{spcData[i]:X2} ");
            //    if ((i + 1) % 16 == 0) Console.WriteLine(); // 16バイトごとに改行
            //}
            // SPCファイルのサイズ確認
            //Console.WriteLine("Original SPC file size: {0} bytes", spcData.Length);

            // LoadSPCFile() requires 66048 bytes array at least
            if (spcData.Length < 66048)
            {
                //Console.WriteLine("Resizing SPC data array to 66048 bytes.");
                Array.Resize(ref spcData, 66048);
            }
            Console.WriteLine("Final SPC file size: {0} bytes", spcData.Length);

            Program.serialPort = new SerialPort(args[0], 115200, Parity.None, 8, StopBits.One);
            Program.serialPort.Open();
            Console.WriteLine("Serial port opened.");

            // SHVC-SOUND リセット送信
            Program.serialPort.Write("I\n");
            Thread.Sleep(800);
            Console.WriteLine("Reset command sent to SPC700.");

            // $AA/$BB 待ち (最大 3 秒)
            for (int retry = 0; retry <= 5; retry++)
            {
                int r0 = APURead(0);
                int r1 = APURead(1);
                if (r0 == 0xAA && r1 == 0xBB)
                {
                    Console.WriteLine("SPC700 ready ($AA/$BB confirmed).");
                    break;
                }
                if (retry == 5)
                {
                    Console.WriteLine(string.Format("SPC700 boot failed: DOUT0=${0:X2} DOUT1=${1:X2}", r0, r1));
                    return;
                }
                Console.WriteLine("Waiting for SPC700...");
                Thread.Sleep(500);
            }

            var table = new TRANSMITSPCEXCALLBACK();
            table.cbSize = (uint)Marshal.SizeOf(table);
            table.transmitType = 0x03;
            table.bScript700 = 0;
            table.pCallbackRead = Program.dRead;
            table.pCallbackWrite = Program.dWrite;

            // DP 修正パッチを適用してから snesapu にロード
            // (snesapu.dll のブートストラップが DP $0000-$00FF を上書きする問題を回避)
            byte[] patchedSpc = CreateDpPatchedSpc(spcData);
            Console.WriteLine("Loading SPC file...");
            Program.LoadSPCFile(patchedSpc);

            // 転送前の DSP/SRCN 状態を確認 (ベリファイ用)
            {
                IntPtr pRAM, pXRAM, pOutPort, pT64Cnt, pDSP, pVoice, pVMMaxL, pVMMaxR;
                GetAPUData(out pRAM, out pXRAM, out pOutPort, out pT64Cnt, out pDSP, out pVoice, out pVMMaxL, out pVMMaxR);

                DSPReg dspReg = Marshal.PtrToStructure<DSPReg>(pDSP);
                Console.WriteLine(string.Format("[確認] DIR=${0:X2}", dspReg.dir));
                Console.Write("[確認] SRCN:");
                for (int i = 0; i < 8; i++)
                {
                    IntPtr vp = new IntPtr(pDSP.ToInt64() + Marshal.SizeOf(typeof(DSPVoice)) * i);
                    DSPVoice v = Marshal.PtrToStructure<DSPVoice>(vp);
                    Console.Write(string.Format(" V{0}={1:X2}", i, v.srcn));
                }
                Console.WriteLine();
            }

            Console.WriteLine("Transmitting SPC to hardware...");
            uint result = Program.TransmitSPCEx(ref table);
            Console.WriteLine(string.Format("TransmitSPCEx result: 0x{0:X8}", result));
            if (result != 0)
                Console.WriteLine("[警告] TransmitSPCEx が非ゼロを返しました。");

            Console.WriteLine("Enjoy!");
        }

        // --play-midi <COM port> <spc file> [MIDI device index]
        static void RunMidiMode(string[] args)
        {
            if (args.Length < 3)
            {
                Console.WriteLine("Usage: SPCPlay.exe --play-midi <serial port> <spc file> [MIDI device index]");
                Console.WriteLine("Example: SPCPlay.exe --play-midi COM3 spc700\\custom_driver.spc 0");
                MidiPlayer.ListDevices();
                return;
            }

            string comPort   = args[1];
            string spcFile   = args[2];
            int midiDevice   = args.Length >= 4 ? int.Parse(args[3]) : 0;

            // SPC ファイルを読み込む
            byte[] spcData = File.ReadAllBytes(spcFile);
            if (spcData.Length < 66048) Array.Resize(ref spcData, 66048);

            // シリアルポートを開く
            Program.serialPort = new SerialPort(comPort, 115200, Parity.None, 8, StopBits.One);
            Program.serialPort.Open();
            Console.WriteLine("シリアルポートを開きました: " + comPort);

            // Arduino をリセット
            Program.serialPort.Write("I\n");
            Thread.Sleep(500);

            // SPC700 起動待ち ($AA/$BB 確認)
            Console.WriteLine("SPC700 初期化待ち...");
            bool ready = false;
            for (int retry = 0; retry < 10; retry++)
            {
                if (APURead(0) == 0xAA && APURead(1) == 0xBB) { ready = true; break; }
                Thread.Sleep(500);
            }
            if (!ready) { Console.WriteLine("SPC700 初期化タイムアウト"); return; }
            Console.WriteLine("SPC700 初期化完了");

            // MIDI ドライバー SPC をハードウェアに転送
            Console.WriteLine("SPC ドライバーを転送中...");
            Program.LoadSPCFile(spcData);
            var table = new TRANSMITSPCEXCALLBACK();
            table.cbSize       = (uint)Marshal.SizeOf(table);
            table.transmitType = 0x03;
            table.bScript700   = 0;
            table.pCallbackRead  = Program.dRead;
            table.pCallbackWrite = Program.dWrite;
            Program.TransmitSPCEx(ref table);
            Console.WriteLine("転送完了。ドライバー起動待ち...");

            // ドライバーの READY_SIGNAL ($CC) を待つ (最大 2 秒)
            bool driverReady = false;
            for (int i = 0; i < 200; i++)
            {
                if (APURead(0) == 0xCC) { driverReady = true; break; }
                Thread.Sleep(10);
            }
            if (!driverReady) { Console.WriteLine("ドライバー起動タイムアウト"); return; }
            Console.WriteLine("ドライバー準備完了 ($CC を確認)");

            // MIDI 演奏開始
            MidiPlayer.ListDevices();
            try
            {
                using (var midi = new MidiPlayer(Program.serialPort))
                {
                    midi.Start(midiDevice);
                    Console.WriteLine("MIDI 演奏中... Enter で終了");
                    Console.ReadLine();
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine("MIDI デバイスエラー: " + ex.Message);
                Console.WriteLine("MIDIキーボードなしで待機中... Enter で終了");
                Console.ReadLine();
            }

            Program.serialPort.Close();
        }
    }
}
