```mermaid
%%{init: { 'theme': 'base', 'themeVariables': { 'signalColor': '#1a56db', 'signalTextColor': '#1a1a1a', 'actorBorderColor': '#1a56db', 'actorLineColor': '#aaaaaa', 'actorTextColor': '#111111', 'actorBkg': '#dbeafe' }}}%%
sequenceDiagram
    participant U as ユーザー
    participant MK as MIDIキーボード
    participant SP as SPCPlay.exe
    participant AR as Arduino
    participant SH as SHVC-SOUND
    participant SK as スピーカー

    rect rgb(200, 220, 255)
        Note over U,SK: 【フェーズ1: 起動・初期化】
        U->>SP: 起動コマンド実行
        Note right of U: --play-midi COM4 custom_driver.spc
        SP->>AR: シリアル接続を開く (115200bps)
        SP->>AR: "I\n" リセット送信
        AR->>SH: RESET 信号
        SH->>SH: IPL ROM 起動
        SH-->>AR: $AA / $BB をポートに出力
        AR-->>SP: $AA / $BB を返答
        SP->>SP: SPC700 起動確認
    end

    rect rgb(200, 255, 210)
        Note over U,SK: 【フェーズ2: ドライバー転送】
        SP->>SP: custom_driver.spc を読み込み
        Note right of SP: BRRサンプル+MIDIドライバーが入ったSPCファイル
        SP->>AR: SPC データを順番に送信
        AR->>SH: SPC RAM ($0200〜) にドライバーを書き込み
        SH->>SH: midi_driver 実行開始
        SH->>SH: DSP 初期化
        Note right of SH: MVOLL=$7F, DIR=$3C 等を設定
        SH-->>AR: $CC をポートに出力 (初期化完了)
        AR-->>SP: $CC を返答
        SP->>SP: ドライバー準備完了
        SP->>SP: MIDI入力の受付開始
    end

    rect rgb(255, 235, 180)
        Note over U,SK: 【フェーズ3: MIDI演奏 (NoteOn)】
        U->>MK: 鍵盤を押す
        MK->>SP: NoteOn (ノート番号, ベロシティ)
        SP->>SP: ボイス番号を割り当て
        SP->>AR: CMD=$01, NOTE=xx, VEL=xx, VOICE=xx
        AR->>SH: PORT0〜3 に書き込み
        SH->>SH: コマンド受信 (main_loop)
        SH->>SH: note_on 処理
        Note right of SH: SRCN / ADSR / PITCH / VOL を設定<br/>KON=$01 で発音開始
        SH-->>AR: $00 (ACK)
        AR-->>SP: $00 を返答
        SH->>SK: DSP → D6376 DAC → アナログ音声
        SK->>U: 音が聞こえる
    end

    rect rgb(255, 200, 200)
        Note over U,SK: 【フェーズ4: MIDI演奏 (NoteOff)】
        U->>MK: 鍵盤を離す
        MK->>SP: NoteOff (ノート番号)
        SP->>AR: CMD=$02, VOICE=xx
        AR->>SH: PORT0〜3 に書き込み
        SH->>SH: note_off 処理
        Note right of SH: KOF で発音停止
        SH-->>AR: $00 (ACK)
        AR-->>SP: $00 を返答
        SH->>SK: 音声出力停止
        SK->>U: 音が止まる
    end

```