using System;
using System.Runtime.InteropServices;
using System.IO.Ports;
using System.Threading;

namespace SPCPlay
{
    // MIDI キーボードからの NoteON/NoteOFF を受け取り、
    // シリアル経由で SHVC-SOUND の SPC700 ドライバーに送るクラス。
    //
    // 使い方:
    //   MidiPlayer.ListDevices();          // 接続済み MIDI デバイス一覧
    //   using var p = new MidiPlayer(...);
    //   p.Start(deviceIndex);              // MIDI 受信開始
    //   Console.ReadLine();                // Enter で終了
    class MidiPlayer : IDisposable
    {
        // ---- winmm.dll P/Invoke (Windows 組み込みの MIDI API) ----
        private const int CALLBACK_FUNCTION = 0x00030000;
        private const int MIM_DATA          = 0x3C3; // 短い MIDI メッセージ到着

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
        private struct MIDIINCAPS
        {
            public ushort wMid, wPid;
            public uint   vDriverVersion;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
            public string szPname;
            public uint   dwSupport;
        }

        private delegate void MidiInProc(IntPtr hMidi, int msg, IntPtr inst, IntPtr p1, IntPtr p2);

        [DllImport("winmm.dll")] static extern int  midiInGetNumDevs();
        [DllImport("winmm.dll")] static extern int  midiInGetDevCaps(int id, ref MIDIINCAPS c, int sz);
        [DllImport("winmm.dll")] static extern int  midiInOpen(out IntPtr h, int id, MidiInProc cb, IntPtr inst, int flags);
        [DllImport("winmm.dll")] static extern int  midiInStart(IntPtr h);
        [DllImport("winmm.dll")] static extern int  midiInStop(IntPtr h);
        [DllImport("winmm.dll")] static extern int  midiInClose(IntPtr h);

        // ---- SPC700 ドライバーとの通信定数 ----
        // midi_driver.asm の .define と対応
        private const int CMD_NOTE_ON  = 0x01; // PORT0 に書くコマンド
        private const int CMD_NOTE_OFF = 0x02;
        private const int READY_SIGNAL = 0xCC; // ドライバー起動完了サイン

        // ---- 状態 ----
        private readonly SerialPort port;
        private readonly int[]      voiceNote = new int[8]; // voice → 鳴っているノート番号 (-1=空き)
        private int                 nextVoice = 0;           // ラウンドロビン用
        private IntPtr              hMidi     = IntPtr.Zero;
        private MidiInProc          callback;                // GC に回収されないよう保持

        public MidiPlayer(SerialPort serialPort)
        {
            port     = serialPort;
            callback = OnMidiData;
            for (int i = 0; i < 8; i++) voiceNote[i] = -1;
        }

        // 接続済み MIDI 入力デバイスの一覧を表示する
        public static void ListDevices()
        {
            int n = midiInGetNumDevs();
            if (n == 0) { Console.WriteLine("MIDI デバイスが見つかりません。"); return; }
            Console.WriteLine(string.Format("MIDI 入力デバイス ({0} 台):", n));
            for (int i = 0; i < n; i++)
            {
                var caps = new MIDIINCAPS();
                midiInGetDevCaps(i, ref caps, Marshal.SizeOf(caps));
                Console.WriteLine(string.Format("  [{0}] {1}", i, caps.szPname));
            }
        }

        // MIDI 受信を開始する
        public void Start(int deviceIndex)
        {
            int r = midiInOpen(out hMidi, deviceIndex, callback, IntPtr.Zero, CALLBACK_FUNCTION);
            if (r != 0) throw new InvalidOperationException(string.Format("midiInOpen 失敗: {0}", r));
            midiInStart(hMidi);
            Console.WriteLine("MIDI 受信開始。Enter キーで終了します。");
        }

        public void Stop()
        {
            if (hMidi == IntPtr.Zero) return;
            midiInStop(hMidi);
            midiInClose(hMidi);
            hMidi = IntPtr.Zero;
        }

        public void Dispose() => Stop();

        // winmm から呼ばれる MIDI メッセージコールバック
        private void OnMidiData(IntPtr hMidi, int msg, IntPtr inst, IntPtr p1, IntPtr p2)
        {
            if (msg != MIM_DATA) return;

            int raw    = p1.ToInt32();
            int status = raw & 0xFF;
            int note   = (raw >> 8)  & 0x7F;
            int vel    = (raw >> 16) & 0x7F;

            // NoteON (velocity > 0)
            if ((status & 0xF0) == 0x90 && vel > 0)
                SendNoteOn(note, vel);
            // NoteOFF (または NoteON velocity=0 — 多くのキーボードがこの形式)
            else if ((status & 0xF0) == 0x80 || ((status & 0xF0) == 0x90 && vel == 0))
                SendNoteOff(note);
        }

        private void SendNoteOn(int note, int velocity)
        {
            int voice = AllocVoice(note);
            Console.WriteLine(string.Format("NoteON  note={0,3} vel={1,3} voice={2}", note, velocity, voice));

            // SPC700 ドライバーのプロトコル:
            //   PORT3 → ボイス番号, PORT2 → ベロシティ, PORT1 → ノート番号
            //   PORT0 = コマンド (最後に書くと SPC700 が処理を開始する)
            AputWrite(3, voice);
            AputWrite(2, velocity);
            AputWrite(1, note);
            AputWrite(0, CMD_NOTE_ON);
            WaitAck(CMD_NOTE_ON);
        }

        private void SendNoteOff(int note)
        {
            int voice = FindVoice(note);
            if (voice < 0) return; // 対応するボイスがなければ無視

            Console.WriteLine(string.Format("NoteOFF note={0,3}         voice={1}", note, voice));
            AputWrite(3, voice);
            AputWrite(1, note);
            AputWrite(0, CMD_NOTE_OFF);
            WaitAck(CMD_NOTE_OFF);
            ReleaseVoice(voice);
        }

        // SPC700 がコマンド実行後にエコーする cmd 値を待つ。
        // $00 でなく cmd 値を待つ理由: DOUT=$00 を待つと 2 回目以降に即リターンして
        // DIN0 を SPC700 が読む前にクリアするレースコンディションが起きる。
        private void WaitAck(int cmd)
        {
            int firstDout = -1;
            for (int i = 0; i < 200; i++)
            {
                int dout = AputRead(0);
                if (i == 0) firstDout = dout;
                if (dout == cmd)
                {
                    AputWrite(0, 0x00);
                    Console.WriteLine(string.Format("  [ACK] OK iter={0} first=0x{1:X2}", i, firstDout));
                    return;
                }
                Thread.Sleep(1);
            }
            Console.WriteLine(string.Format("[警告] ACK タイムアウト cmd=0x{0:X2} first=0x{1:X2}", cmd, firstDout));
            AputWrite(0, 0x00);
        }

        // ---- ボイス割り当て ----

        // 空きボイスを探してノートを割り当てる。全ボイス使用中ならスティール。
        private int AllocVoice(int note)
        {
            // 同じノートが既に鳴っていれば同じボイスを再利用
            for (int i = 0; i < 8; i++)
                if (voiceNote[i] == note) return i;

            // 空きボイスをラウンドロビンで探す
            for (int i = 0; i < 8; i++)
            {
                int v = (nextVoice + i) % 8;
                if (voiceNote[v] < 0)
                {
                    voiceNote[v] = note;
                    nextVoice    = (v + 1) % 8;
                    return v;
                }
            }

            // 全ボイス使用中: 最も古いボイスを奪う (ボイス・スティール)
            int stolen    = nextVoice;
            nextVoice     = (nextVoice + 1) % 8;
            voiceNote[stolen] = note;
            return stolen;
        }

        private int FindVoice(int note)
        {
            for (int i = 0; i < 8; i++)
                if (voiceNote[i] == note) return i;
            return -1;
        }

        private void ReleaseVoice(int v) => voiceNote[v] = -1;

        // ---- シリアル通信ヘルパー ----
        // Arduino → SHVC-SOUND の I/O ポート ($F4-$F7) に読み書きする

        private void AputWrite(int portIndex, int data)
        {
            port.Write(string.Format("W{0}{1:X2}\n", portIndex, data));
        }

        private int AputRead(int portIndex)
        {
            port.Write(string.Format("R{0}\n", portIndex));
            while (port.BytesToRead < 4) ;
            string line = port.ReadLine();
            return Convert.ToInt32(line.Substring(1, 2), 16);
        }
    }
}
