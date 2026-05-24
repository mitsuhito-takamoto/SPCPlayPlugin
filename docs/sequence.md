# SPCPlay シーケンス図

```mermaid
sequenceDiagram
    autonumber

    participant DAW as DAW / Host
    participant Proc as SPCPlayProcessor
    participant Editor as SPCPlayEditor<br/>(Timer 500ms)
    participant MidiDev as MidiInput Device
    participant Worker as MidiWorker<br/>(専用スレッド)
    participant Loader as SPCLoader /<br/>SnesApuLoader
    participant VM as VoiceManager
    participant Serial as SerialPort
    participant HW as SHVC-SOUND<br/>(SNES実機)

    %% ── 起動 ──────────────────────────────────────
    rect rgb(40, 60, 80)
        Note over DAW,HW: 起動 / プラグインロード
        DAW->>Proc: createPluginFilter()
        Proc->>Proc: addParameter(srcn, adsr1, adsr2)
        Proc->>VM: new VoiceManager(serial, logFn)
        Proc->>Worker: midiWorker.start(voices)
        DAW->>Proc: createEditor()
        Proc->>Editor: new SPCPlayEditor(*this)
        Editor->>Editor: startTimer(500ms)
    end

    %% ── シリアル接続 ──────────────────────────────
    rect rgb(50, 70, 50)
        Note over Editor,HW: ユーザー操作: COM Port 接続
        Editor->>Proc: connectSerial("COMx")
        Proc->>Serial: serial.open("COMx")
    end

    %% ── SPC 初期化 ────────────────────────────────
    rect rgb(70, 50, 50)
        Note over Editor,HW: ユーザー操作: Init HW ボタン
        Editor->>Proc: startInit(driverSpcPath, gameSpcPath)
        Proc->>Worker: midiWorker.stop()
        Proc->>Loader: InitThread 起動 (バックグラウンド)
        activate Loader
        Loader->>Loader: driverFile.loadFileAsData()
        Loader->>Loader: gameFile.loadFileAsData() (optional)
        Loader->>Loader: SPCLoader::upload(...)
        Loader->>Loader: SnesApuLoader::upload(...) [Win32]
        loop SPC データ転送 (数十秒)
            Loader->>Serial: aputWrite / aputRead
            Serial->>HW: シリアル通信
            HW-->>Serial: ACK
            Loader->>Proc: onProgress(0.0→1.0)
        end
        Loader->>Proc: initStatus = "Ready"
        Loader->>Worker: midiWorker.start(voices)
        deactivate Loader
    end

    %% ── UI タイマーポーリング ─────────────────────
    rect rgb(40, 40, 70)
        Note over Editor,Proc: 500ms ごとの UI 更新
        loop Timer 500ms
            Editor->>Proc: isSerialConnected()
            Editor->>Proc: isMidiDeviceOpen()
            Editor->>Proc: isInitializing() / getInitProgress()
            Editor->>Proc: getInitStatus()
            Editor->>Proc: popLogs()
            Proc-->>Editor: ログ行[]
            Editor->>Editor: logArea に追記
        end
    end

    %% ── MIDI (DAW ルート) ─────────────────────────
    rect rgb(60, 50, 80)
        Note over DAW,HW: MIDI 演奏 (DAW ルート)
        DAW->>Proc: processBlock(buffer, midiMessages)
        Proc->>VM: setParams(srcn, adsr1, adsr2)
        loop MIDIメッセージ
            Proc->>Worker: midiWorker.post(MidiMessage)
        end
        Worker->>VM: sendNoteOn(note, vel)
        VM->>VM: allocVoice(note)
        VM->>Serial: aputWrite PORT3,2,1,0
        Serial->>HW: CMD_NOTE_ON
        HW-->>Serial: ACK (0xCC)
        Serial-->>VM: waitAck 完了
    end

    %% ── MIDI (直接デバイス ルート) ────────────────
    rect rgb(80, 55, 40)
        Note over MidiDev,HW: MIDI 演奏 (スタンドアロン / 直接デバイス)
        MidiDev->>Proc: handleIncomingMidiMessage(msg)
        Proc->>VM: setParams(srcn, adsr1, adsr2)
        Proc->>Worker: midiWorker.post(msg)
        Worker->>VM: sendNoteOn / sendNoteOff
        VM->>Serial: aputWrite
        Serial->>HW: コマンド送信
    end

    %% ── NoteOff ──────────────────────────────────
    rect rgb(60, 60, 40)
        Note over Worker,HW: NoteOff
        Worker->>VM: sendNoteOff(note)
        VM->>VM: findVoice(note)
        VM->>Serial: aputWrite PORT3,1,0 (CMD_NOTE_OFF)
        Serial->>HW: CMD_NOTE_OFF
        Note over VM,HW: 20ms 待機後 PORT0=0x00 送信
        VM->>Serial: aputWrite 0, 0x00
        VM->>VM: releaseVoice(v)
    end

    %% ── LFO (ビブラート) ─────────────────────────
    rect rgb(40, 70, 60)
        Note over Worker,HW: LFO / ピッチベンド (20ms ごと)
        loop MidiWorker 20ms タイムアウト
            Worker->>VM: tickLfo()
            alt curMod > 0 (ビブラート有効)
                VM->>VM: computePitch(note) [sin波]
                VM->>Serial: aputWrite CMD_SET_PITCH
                Serial->>HW: PITCH レジスタ更新
            end
        end
    end
```

## 図の読み方まとめ

| フェーズ | トリガー | 主な流れ |
|---|---|---|
| **起動** | DAW がプラグインをロード | `createPluginFilter` → `VoiceManager` + `MidiWorker` 生成 |
| **SPC初期化** | "Init HW" ボタン | バックグラウンドスレッドでSPCデータをシリアル転送、数十秒かかる |
| **UI更新** | 500ms タイマー | `popLogs` / `getInitProgress` でポーリング、Processorへの直接参照 |
| **MIDI (DAW)** | `processBlock` | DAWのMIDIバッファ → `MidiWorker` キュー → `VoiceManager` → SerialPort |
| **MIDI (直接)** | MIDIデバイスコールバック | `handleIncomingMidiMessage` → 同じキュー経路 |
| **LFO** | MidiWorker の 20ms タイムアウト | `tickLfo` → sinカーブ計算 → 全発音ボイスのPITCHレジスタを更新 |

## スレッド構成

- **オーディオスレッド**: DAW が `processBlock` を呼ぶ。MIDIメッセージをキューに積むだけで SerialPort は触らない。
- **MidiWorker スレッド**: キューを 20ms ごとに処理。`VoiceManager` 経由で SerialPort へ書き込む。LFO ティックもここ。
- **InitThread**: "Init HW" 時のみ存在。SPC データ転送中は MidiWorker を停止させる。
- **UIスレッド (JUCE メッセージスレッド)**: `Timer` で 500ms ごとにポーリング。SerialPort には触らない。
