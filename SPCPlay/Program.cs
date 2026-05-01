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
            int result = 0;

            //Console.Write("[<--] Read $214{0}", address);

            Program.serialPort.Write(String.Format("R{0}\n", address));
            while (Program.serialPort.BytesToRead < 4) ;

            string readLine = Program.serialPort.ReadLine();

            result = Convert.ToInt32(readLine.Substring(1, 2), 16);

            //Console.WriteLine(" -> 0x{0,0:X2}", result);

            return result;
        }

        private static void APUWrite(int address, int data)
        {
            //Console.WriteLine("[-->] Write 0x{0,0:X2} to $214{1}", data, address);

            Program.serialPort.Write(String.Format("W{0}{1,0:X2}\n", address, data));
        }

        private static CallbackPortReadP dRead = new CallbackPortReadP(Program.APURead);
        private static CallbackPortWriteP dWrite = new CallbackPortWriteP(Program.APUWrite);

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

            // Send reset command
            Program.serialPort.Write("I\n");
            //Thread.Sleep(50);
            Thread.Sleep(500);
            Console.WriteLine("Reset command sent to SPC700.");

            // リセット後の確認: $2140 と $2141 が設定されているか
            int result2140 = APURead(0); // $2140
            int result2141 = APURead(1); // $2141
            if (result2140 == 0xAA && result2141 == 0xBB)
            {
                Console.WriteLine("SPC700 initialization complete: $2140=0xAA, $2141=0xBB");
            }
            else
            {
                // 何度かリトライを試みる
                for (int retry = 0; retry < 5; retry++)
                {
                    Console.WriteLine("Retrying SPC700 initialization...");
                    Thread.Sleep(500); // 500ms待ってリトライ
                    result2140 = APURead(0); // $2140
                    result2141 = APURead(1); // $2141
                    if (result2140 == 0xAA && result2141 == 0xBB)
                    {
                        Console.WriteLine("SPC700 initialization complete after retry.");
                        break;
                    }
                    else if (retry == 4)
                    {
                        Console.WriteLine("SPC700 initialization failed after retries.");
                        return; // すべてのリトライが失敗した場合
                    }
                }
            }

            var table = new TRANSMITSPCEXCALLBACK();
            table.cbSize = (uint)Marshal.SizeOf(table);
            table.transmitType = 0x03; // TRANSMIT_TYPE_CALLBACK
            table.bScript700 = 0;
            table.pCallbackRead = Program.dRead;
            table.pCallbackWrite = Program.dWrite;

            // Send data to SHVC-SOUND
            Console.WriteLine("Loading SPC file into SPC700...");
            Program.LoadSPCFile(spcData);
            Console.WriteLine("SPC file loaded successfully.");

            Thread.Sleep(500);

            IntPtr pRAM, pXRAM, pOutPort, pT64Cnt, pDSP, pVoice, pVMMaxL, pVMMaxR;

            GetAPUData(out pRAM, out pXRAM, out pOutPort, out pT64Cnt, out pDSP, out pVoice, out pVMMaxL, out pVMMaxR);

            Console.WriteLine("pRAM Address: " + pRAM.ToString("X"));
            Console.WriteLine("pXRAM Address: " + pXRAM.ToString("X"));
            Console.WriteLine("pOutPort Address: " + pOutPort.ToString("X"));
            Console.WriteLine("pT64Cnt Address: " + pT64Cnt.ToString("X"));
            Console.WriteLine("pDSP Address: " + pDSP.ToString("X"));
            Console.WriteLine("pVoice Address: " + pVoice.ToString("X"));
            Console.WriteLine("pVMMaxL Address: " + pVMMaxL.ToString("X"));
            Console.WriteLine("pVMMaxR Address: " + pVMMaxR.ToString("X"));

            for (int i = 0; i < 16; i++)
            {
                short value = Marshal.ReadInt16(pVoice, i * sizeof(short));
                Console.WriteLine("sBuf[" + i + "]: " + value);
            }

            for (int i = 0; i < 8; i++)
            {
                short value = Marshal.ReadInt16(pVoice, 16 * sizeof(short) + i * sizeof(short));
                Console.WriteLine("sBufP[" + i + "]: " + value);
            }

            byte[] buffer = new byte[64]; // 適切なサイズを指定
            Marshal.Copy(pVoice, buffer, 0, buffer.Length);

            // メモリ内容を16進数で出力
            for (int i = 0; i < buffer.Length; i++)
            {
                Console.Write(buffer[i].ToString("X2") + " ");
                if ((i + 1) % 16 == 0) Console.WriteLine();
            }

            // 各 Voice 構造体のアドレスを確認
            for (int i = 0; i < 8; i++)
            {
                IntPtr voicePtr = new IntPtr(pVoice.ToInt64() + Marshal.SizeOf(typeof(Voice)) * i);
                Console.WriteLine("Voice " + i + " Address: " + voicePtr.ToString("X"));
            }

            DSPReg dspReg = Marshal.PtrToStructure<DSPReg>(pDSP);

            for (int i = 0; i < 8; i++)
            {
                IntPtr voicePtr = new IntPtr(pDSP.ToInt64() + Marshal.SizeOf(typeof(DSPVoice)) * i);
                DSPVoice voice = Marshal.PtrToStructure<DSPVoice>(voicePtr);

                // 各 Voice の情報を表示
                Console.WriteLine($"Voice {i}:");
                Console.WriteLine($"  Volume Left: {voice.volL}");
                Console.WriteLine($"  Volume Right: {voice.volR}");
                Console.WriteLine($"  Pitch: {voice.pitch}");
                Console.WriteLine($"  Sound Source (srcn): {voice.srcn}");
            }

            Voice[] voices = new Voice[8]; // DSPVoice の場合、8つの Voice
            for (int i = 0; i < voices.Length; i++)
            {
                // 各 Voice に対するポインタを取得して構造体に変換
                IntPtr voicePtr = new IntPtr(pVoice.ToInt64() + Marshal.SizeOf(typeof(Voice)) * i);
                voices[i] = Marshal.PtrToStructure<Voice>(voicePtr);

                Console.WriteLine("voices" + i + " sBuf: " + string.Join(", ", voices[i].sBuf));
                Console.WriteLine("voices" + i + " sBufP: " + string.Join(", ", voices[i].sBufP));
            }

            Console.WriteLine("Transmitting SPC data to SPC700..." + DateTime.Now);
            //Program.TransmitSPCEx(ref table);
            uint result = Program.TransmitSPCEx(ref table);
            Console.WriteLine("Data transmission completed. result is " + result + " " + DateTime.Now);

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

            // ドライバーの READY_SIGNAL ($CC) を待つ (診断待機 ~450ms 込みで最大 2 秒)
            bool driverReady = false;
            for (int i = 0; i < 200; i++)
            {
                if (APURead(0) == 0xCC) { driverReady = true; break; }
                Thread.Sleep(10);
            }
            if (!driverReady) { Console.WriteLine("ドライバー起動タイムアウト"); return; }
            Console.WriteLine("ドライバー準備完了 ($CC を確認)");

            // [DIAG] DSP 診断値を読み取る (PORT1=ENDX, PORT2=MVOLL, PORT3=DIR)
            int diagEndx  = APURead(1);
            int diagMvoll = APURead(2);
            int diagDir   = APURead(3);
            Console.WriteLine($"[DSP診断] ENDX=0x{diagEndx:X2}  MVOLL=0x{diagMvoll:X2}  DIR=0x{diagDir:X2}");
            Console.WriteLine($"  ENDX  bit0 (Voice0): {((diagEndx & 1) != 0 ? "★ セット → DSP はサンプルを再生している (音の生成は正常)" : "  未セット → DSP がサンプルを再生していない可能性あり")}");
            Console.WriteLine($"  MVOLL: {(diagMvoll == 0x7F ? "OK (0x7F)" : $"NG! 期待値=0x7F 実際=0x{diagMvoll:X2}")}");
            Console.WriteLine($"  DIR  : {(diagDir   == 0x3C ? "OK (0x3C)" : $"NG! 期待値=0x3C 実際=0x{diagDir:X2}")}");
            Console.WriteLine();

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
