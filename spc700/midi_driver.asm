; ============================================================
; SHVC-SOUND MIDI ドライバー
; アセンブラ: WLA-DX (wla-spc700)
; ============================================================
;
; 【このプログラムの役割】
;   SHVC-SOUND チップ内の SPC700 CPU 上で動作する。
;   PC 側から MIDI ノートON/OFF コマンドを受け取り、
;   内蔵 DSP を直接操作して音を鳴らす。
;
; 【PC ↔ SPC700 通信プロトコル】
;   SHVC-SOUND には $F4-$F7 という 4 本の I/O ポートがある。
;   PC 側からは $2140-$2143 として見えるため、Arduino 経由で読み書きする。
;
;   PC → SPC700:
;     PORT0 ($F4) = コマンド ($00=なし, $01=NoteON, $02=NoteOFF)
;     PORT1 ($F5) = MIDI ノート番号 (0-127)
;     PORT2 ($F6) = ベロシティ (0-127)
;     PORT3 ($F7) = ボイス番号 (0-7, 同時発音チャンネル)
;
;   SPC700 → PC:
;     PORT0 ($F4) = $CC → 初期化完了・待機中
;     PORT0 ($F4) = $00 → コマンド受付完了 (ACK)
;
; 【メモリマップ (Flower Garden ベース)】
;   $0200-$07FF : このドライバーコード
;   $0800-$087F : ピッチテーブル 下位バイト (128 bytes)
;   $0880-$08FF : ピッチテーブル 上位バイト (128 bytes)
;   $3C00-$3FFF : サンプルディレクトリ (C# ビルダーが配置)
;   $4000-$CBFF : BRR サンプルデータ (Flower Garden より)
; ============================================================

; ---- WLA-DX メモリマップ設定 ----
; SPC700 は 64KB のフラットメモリ空間を持つ。
; WLA-DX では全領域を 32KB × 2 バンクとして定義する。
.MEMORYMAP
  DEFAULTSLOT 0
  SLOT 0 START $0000 SIZE $8000
  SLOT 1 START $8000 SIZE $8000
.ENDME
.ROMBANKSIZE $8000
.ROMBANKS 2
.BANK 0 SLOT 0

; ============================================================
; ハードウェアレジスター定数
;
; 【意図】
;   SPC700 のメモリ空間 $F0-$FF はハードウェアに直結した特殊アドレス。
;   通常の RAM と同じ MOV 命令で読み書きできるが、
;   書いた値がそのままハードウェアの動作を制御する。
;
; 【各アドレスの意味】
;   $F1 (CTRL)    : タイマーや IPL ROM の有効/無効を制御するレジスター
;                   bit0-2 = タイマー有効フラグ
;                   bit4   = PORT0/1 リセット
;                   bit5   = PORT2/3 リセット
;                   bit7   = IPL ROM 有効 (1=ROM, 0=RAM)
;
;   $F2 (DSPADDR) : 次に読み書きする DSP レジスターの番号 (0-127) を指定
;   $F3 (DSPDATA) : $F2 で選んだ DSP レジスターの値を読み書き
;                   ※ DSP へのアクセスは必ず $F2→$F3 の 2 ステップ
;
;   $F4-$F7 (PORT0-3) : PC (SNES CPU) との通信ポート
;                       PC が $2140-$2143 に書いた値が $F4-$F7 に現れる
;                       SPC700 が $F4-$F7 に書いた値が PC の $2140-$2143 に現れる
; ============================================================
.define CTRL     $F1
.define DSPADDR  $F2
.define DSPDATA  $F3
.define PORT0    $F4
.define PORT1    $F5
.define PORT2    $F6
.define PORT3    $F7

; ============================================================
; DSP レジスターアドレス定数
;
; 【意図】
;   SPC700 内蔵 DSP は 128 バイトのレジスター空間を持つ。
;   8 つのボイス (同時発音チャンネル) があり、
;   各ボイスのレジスターは 16 バイト間隔で並んでいる。
;
;   ボイス x のレジスター = x * 16 + オフセット
;   例: ボイス 3 の SRCN = 3 * 16 + $04 = $34
;
; 【ボイス別レジスター (オフセット)】
;   $00 (VVOLL)   : ボリューム 左  (-128〜+127, 負で位相反転)
;   $01 (VVOLR)   : ボリューム 右
;   $02 (VPITCHL) : ピッチ 下位バイト (16bit ピッチ値の低い方)
;   $03 (VPITCHH) : ピッチ 上位バイト (有効 14bit, $1000=サンプル原音)
;   $04 (VSRCN)   : 使用するサンプル番号 (サンプルディレクトリの何番目か)
;   $05 (VADSR1)  : エンベロープ設定1 (Attack 速度, Decay 速度)
;   $06 (VADSR2)  : エンベロープ設定2 (Sustain レベル, Release 速度)
;   $07 (VGAIN)   : ADSR を使わない場合のゲイン設定
;
; 【グローバルレジスター】
;   $0C (MVOLL)   : マスターボリューム 左 (全ボイスに掛かる)
;   $1C (MVOLR)   : マスターボリューム 右
;   $2C (EVOLL)   : エコー (残響) ボリューム 左
;   $3C (EVOLR)   : エコー (残響) ボリューム 右
;   $4C (KON)     : キーオン  ビットフラグ (bit N=1 → ボイス N 発音開始)
;   $4D (EON)     : エコーオン ビットフラグ (bit N=1 → ボイス N にエコー適用)
;   $5C (KOF)     : キーオフ  ビットフラグ (bit N=1 → ボイス N 発音停止)
;   $5D (DIR)     : サンプルディレクトリのページアドレス
;                   実アドレス = DIR * $100 (例: $3C → $3C00)
;   $6C (FLG)     : DSP フラグ (リセット/ミュート/エコー書き込み制御)
; ============================================================
.define DSP_VVOLL   $00
.define DSP_VVOLR   $01
.define DSP_VPITCHL $02
.define DSP_VPITCHH $03
.define DSP_VSRCN   $04
.define DSP_VADSR1  $05
.define DSP_VADSR2  $06
.define DSP_VGAIN   $07

.define DSP_MVOLL   $0C
.define DSP_MVOLR   $1C
.define DSP_EVOLL   $2C
.define DSP_EVOLR   $3C
.define DSP_KON     $4C
.define DSP_EON     $4D
.define DSP_KOF     $5C
.define DSP_DIR     $5D
.define DSP_FLG     $6C

; ============================================================
; ゼロページ変数 ($10-$17)
;
; 【意図】
;   SPC700 はレジスターが A/X/Y の 3 本しかない。
;   複数の値を同時に保持したいときは RAM に一時保存する。
;   $00-$FF はダイレクトページと呼ばれ、8bit アドレスで高速アクセスできる。
;   その中でも $10-$17 をこのドライバーの作業領域として使う。
;
;   C 言語で言うと: static uint8_t ZP_CMD, ZP_NOTE, ...; に相当
; ============================================================
.define ZP_CMD   $10   ; 受信コマンド ($01=NoteON, $02=NoteOFF)
.define ZP_NOTE  $11   ; MIDI ノート番号 (0-127)
.define ZP_VEL   $12   ; ベロシティ (強さ, 0-127)
.define ZP_VOICE $13   ; ボイス番号 (0-7, PORT3 bits 2-0)
.define ZP_VBASE $14   ; ボイスベースアドレス (= voice * 16, DSP レジスター計算用)
.define ZP_PTCHL $15   ; 計算したピッチ値 下位バイト
.define ZP_PTCHH $16   ; 計算したピッチ値 上位バイト
.define ZP_TMP   $17   ; 汎用テンポラリ (計算途中の一時退避)
.define ZP_SRCN  $18   ; サンプル番号 (0-31, PORT3 bits 7-3 から抽出)

; ============================================================
; 定数
;
; 【各定数の意味】
;   CMD_NOTE_ON  ($01) : NoteON コマンドの識別番号
;   CMD_NOTE_OFF ($02) : NoteOFF コマンドの識別番号
;   READY_SIGNAL ($CC) : 初期化完了を PC に伝えるマジックナンバー
;                        $CC = 11001100b (特徴的なビットパターンで誤検知を防ぐ)
;
;   DIR_PAGE ($3C)     : サンプルディレクトリの先頭ページ番号
;                        SPC ファイル解析結果: DIR=$3C → RAM の $3C00 にある
;
;   ADSR1_VAL ($FF)    : Flower Garden の Voice0 から取得したエンベロープ値
;                        bit7   = ADSR有効フラグ (1=有効)
;                        bit6-4 = Decay 速度 (7=最速)
;                        bit3-0 = Attack 速度 (15=最速, 瞬時に最大音量へ)
;
;   ADSR2_VAL ($E0)    : Flower Garden の Voice0 から取得
;                        bit7-5 = Sustain レベル (7=最大)
;                        bit4-0 = Release 速度 (0=最も長く伸びる)
;
;   DEFAULT_SRCN ($00) : サンプル番号 0 = Flower Garden のメイン音色
; ============================================================
.define CMD_NOTE_ON   $01
.define CMD_NOTE_OFF  $02
.define CMD_SET_PITCH $03  ; PORT3=voice, PORT1=pitch_lo, PORT2=pitch_hi → 発音中のピッチだけ変更
.define READY_SIGNAL $CC
.define DIR_PAGE     $3C
.define ADSR1_VAL    $FF   ; AR=15(瞬時アタック), DR=7(最速ディケイ)
.define ADSR2_VAL    $EC   ; SL=7(最高サステイン), SR=12(適度な減衰)
.define DEFAULT_SRCN $04   ; サンプル #4 (Voice2 で使用されていた音色)

; ============================================================
; エントリポイント ($0200)
;
; 【処理の意図】
;   SPC700 が起動したとき最初に実行される場所。
;   ハードウェアを安全な初期状態にしてから DSP を初期化し、
;   PC に「準備できた」と伝えてメインループに入る。
;
; [C 相当]
;   void main() {
;     SP = 0xCF;          // スタック領域を $01CF から確保
;     RAM[CTRL] = 0x00;   // IPL ROM を無効化
;     dsp_init();
;     RAM[PORT0] = READY_SIGNAL;  // PC に通知
;     while (1) { ... }
;   }
; ============================================================
.spc700
.bank 0
.org $0200

main:
    MOV X, #$CF
    MOV SP, X
    MOV CTRL, #$00

    CALL !dsp_init

    MOV PORT1, #$55        ; 診断: dsp_init完了マーカー (DOUT1=$55)
    MOV PORT0, #READY_SIGNAL

; ============================================================
; メインループ
;
; 【処理の意図】
;   PORT0 を繰り返し読み続け ($00=アイドル)、
;   コマンドが来たらパラメーターを読み取って処理する。
;   処理後に PORT0 を $00 に戻すことで PC に「受け取った」と伝える。
;   これはポーリング方式の通信で、割り込みを使わないシンプルな設計。
;
; [C 相当]
;   while (1) {
;     uint8_t cmd = RAM[PORT0];
;     if (cmd == 0x00) continue;         // アイドル → 待ち続ける
;
;     cmd   = RAM[PORT0];                // コマンド保存
;     note  = RAM[PORT1];                // ノート番号保存
;     vel   = RAM[PORT2];                // ベロシティ保存
;     voice = RAM[PORT3];                // ボイス番号保存
;     RAM[PORT0] = 0x00;                 // ACK (受信完了を通知)
;
;     if (cmd == CMD_NOTE_ON)  { note_on();  continue; }
;     if (cmd == CMD_NOTE_OFF) { note_off(); continue; }
;   }
; ============================================================
main_loop:
    ; --- PORT0 をポーリング ---
    ; 【意図】PC がコマンドを書き込むまで $00 が続くのでここでループする。
    ; [C] cmd = RAM[PORT0];
    MOV A, PORT0
    MOV PORT1, A          ; 診断: DOUT1 = SPC700が読んだDIN0の値
    ; [C] if (cmd == 0x00) continue;
    CMP A, #$00           ; A - 0 でフラグ更新 (A 自体は変化しない)
    BEQ main_loop         ; Z=1 (ゼロ) なら先頭に戻る

    ; --- パラメーターを変数に保存 ---
    ; 【意図】後続の処理中に PORT の値が変化しないよう RAM に退避する。
    ; [C] cmd = A;
    MOV ZP_CMD, A         ; RAM[$10] = A

    ; [C] note = RAM[PORT1];
    MOV A, PORT1
    MOV ZP_NOTE, A        ; RAM[$11] = A

    ; [C] vel = RAM[PORT2];
    MOV A, PORT2
    MOV ZP_VEL, A         ; RAM[$12] = A

    ; PORT3 = (srcn << 3) | voice
    ; ZP_VOICE = PORT3 & 0x07, ZP_SRCN = PORT3 >> 3
    MOV A, PORT3
    MOV ZP_TMP, A
    AND A, #$07            ; voice = bits 2-0
    MOV ZP_VOICE, A
    MOV A, ZP_TMP
    LSR A
    LSR A
    LSR A                  ; srcn = bits 7-3
    MOV ZP_SRCN, A

    ; --- コマンド振り分け ---
    ; [C] if (cmd == CMD_NOTE_ON) ...
    MOV A, ZP_CMD
    CMP A, #CMD_NOTE_ON
    BEQ do_note_on

    ; [C] if (cmd == CMD_NOTE_OFF) ...
    CMP A, #CMD_NOTE_OFF
    BEQ do_note_off

    ; [C] if (cmd == CMD_SET_PITCH) ...
    CMP A, #CMD_SET_PITCH
    BEQ do_set_pitch

    BRA main_loop         ; 未知コマンドは無視してループへ

do_note_on:
    CALL !note_on
    BRA cmd_ack

do_note_off:
    CALL !note_off
    BRA cmd_ack

do_set_pitch:
    CALL !set_pitch

cmd_ack:
    ; コマンド実行完了後、コマンド値を DOUT にエコーして PC に通知。
    ; PC は WaitAck でこの値を待ち、確認後 DIN0 を $00 にクリアする。
    ; $00 でなく実際のコマンド値を使う理由:
    ;   コマンド処理後 DOUT=$00 だと 2 回目以降の WaitAck が即リターンして
    ;   DIN0 を SPC700 が読む前にクリアしてしまうレースコンディションが起きる。
    MOV A, ZP_CMD
    MOV PORT0, A          ; DOUT = コマンド値 (ACK)

cmd_wait_clear:
    ; PC が DIN0 を $00 にクリアするまで待つ
    MOV A, PORT0
    CMP A, #$00
    BNE cmd_wait_clear
    MOV PORT0, #$00       ; DOUT = $00 (アイドル状態を明示)
    BRA main_loop

; ============================================================
; dsp_init: DSP 全体の初期化
;
; 【処理の意図】
;   電源投入直後の DSP は不定状態なので、音を鳴らす前に安全な値に設定する。
;   特にエコーを無効にしないと起動時にノイズが出ることがある。
;
; 【DSP 書き込みの仕組み (重要)】
;   DSP は $F2/$F3 という 2 本のポート経由でのみアクセスできる。
;     1. RAM[$F2] = レジスター番号  ← 「どの DSP レジスターか」を選ぶ
;     2. RAM[$F3] = 書き込む値      ← 実際に値を書く
;   C 言語では DSP[addr] = value と書けるが、
;   アセンブリでは必ずこの 2 ステップが必要。
;
; [C 相当]
;   void dsp_init() {
;     DSP[FLG]   = 0x20;    // エコー書き込み無効でノイズ防止
;     DSP[MVOLL] = 0x7F;    // マスター音量 左 = 最大
;     DSP[MVOLR] = 0x7F;    // マスター音量 右 = 最大
;     DSP[EVOLL] = 0x00;    // エコー音量 左 = 0 (エコーなし)
;     DSP[EVOLR] = 0x00;    // エコー音量 右 = 0
;     DSP[EON]   = 0x00;    // 全ボイスのエコーをオフ
;     DSP[DIR]   = 0x3C;    // サンプルディレクトリは $3C00 に
;     for (int v = 0; v < 8; v++) {
;       DSP[v*16 + VVOLL] = 0;  // 各ボイスの音量を 0 に
;       DSP[v*16 + VVOLR] = 0;
;     }
;   }
; ============================================================
dsp_init:
    ; --- FLG: エコー書き込み無効 (RESET なし) ---
    ; SOFT_RESET (bit7) は実機で初期化を妨げる副作用があるため使わない。
    ; bit5=$20 のみでエコーバッファ書き込みを無効化する。
    MOV DSPADDR, #DSP_FLG
    MOV DSPDATA, #$20

    ; --- KOF: 全ボイスをキーオフ ---
    ; 起動時に残っているかもしれない発音を停止させる。
    MOV DSPADDR, #DSP_KOF
    MOV DSPDATA, #$FF

    ; --- KON: $00 に明示クリア (エッジトリガー用) ---
    ; KON は 0→1 エッジトリガーのため、初期値を確実に $00 にしておく。
    MOV DSPADDR, #DSP_KON
    MOV DSPDATA, #$00

    ; --- マスターボリューム: 左右とも最大 ($7F = 127) ---
    ; 【意図】全ボイスの音量は個別設定するが、
    ;         マスターボリュームが 0 だと何も聞こえないので最大にしておく。
    ; [C] DSP[0x0C] = 0x7F;
    MOV DSPADDR, #DSP_MVOLL
    MOV DSPDATA, #$7F
    ; [C] DSP[0x1C] = 0x7F;
    MOV DSPADDR, #DSP_MVOLR
    MOV DSPDATA, #$7F

    ; --- エコーボリューム: 0 (エコーなし) ---
    ; 【意図】エコーは残響効果。今回は不要なので音量を 0 にして完全にオフ。
    ; [C] DSP[0x2C] = 0; DSP[0x3C] = 0; DSP[0x4D] = 0;
    MOV DSPADDR, #DSP_EVOLL
    MOV DSPDATA, #$00
    MOV DSPADDR, #DSP_EVOLR
    MOV DSPDATA, #$00
    MOV DSPADDR, #DSP_EON    ; エコーオン フラグ (全ビット=0 で全ボイスオフ)
    MOV DSPDATA, #$00

    ; --- サンプルディレクトリ設定 ---
    ; 【意図】DIR レジスターは「BRR サンプルの索引テーブルがどこにあるか」を示す。
    ;         $3C を書くと実アドレス $3C00 を指す (DIR * $100 = $3C * 256 = $3C00)。
    ;         この値は SPC ファイル解析で判明した Flower Garden の DIR 値。
    ; [C] DSP[0x5D] = 0x3C;
    MOV DSPADDR, #DSP_DIR
    MOV DSPDATA, #DIR_PAGE

    ; --- 全ボイス (0-7) のボリュームを 0 に初期化 ---
    ; 【意図】不定値のまま KON (キーオン) すると意図しない音量で鳴ってしまう。
    ;         あらかじめ 0 にしておくことで無音の安全な初期状態を作る。
    ;
    ; ループ構造:
    ;   Y = ループカウンター (ボイス番号, 0→7)
    ;   各反復: A = Y * 16 (ボイスベース) を計算して VOL L/R に 0 を書く
    ;
    ; [C] for (int v = 0; v < 8; v++) {
    MOV Y, #$00

dsp_init_voice_loop:
    ; --- ボイスベースアドレス計算: A = v * 16 ---
    ; 【意図】DSP のボイスレジスターは 16 バイト間隔。
    ;         SPC700 に乗算命令はないため、左シフト (×2) を 4 回繰り返す。
    ;         左シフト 1 回 = ×2 なので 4 回で ×16。
    ; [C] int vbase = v * 16;
    MOV A, Y   ; A = v
    ASL A      ; A = v * 2
    ASL A      ; A = v * 4
    ASL A      ; A = v * 8
    ASL A      ; A = v * 16

    ; [C] DSP[vbase + 0x00] = 0;  // VOL L
    ; vbase + DSP_VVOLL = A + 0 = A (そのままアドレスとして使える)
    MOV DSPADDR, A
    MOV DSPDATA, #$00

    ; [C] DSP[vbase + 0x01] = 0;  // VOL R
    ; vbase + DSP_VVOLR = A + 1
    CLRC             ; キャリークリア (ADC はキャリーを加算するため事前にクリアが必要)
    ADC A, #$01      ; A = A + 1
    MOV DSPADDR, A
    MOV DSPDATA, #$00

    ; [C] v++;  if (v != 8) goto loop;
    INC Y
    MOV A, Y
    CMP A, #$08
    BNE dsp_init_voice_loop  ; v が 8 になるまで繰り返す

    ; [C] }
    RET

; ============================================================
; note_on: ノートオン処理
;
; 【処理の意図】
;   指定ボイスで音を鳴らす。
;   DSP の設定は必ず「キーオフ → 各パラメーター設定 → キーオン」の順で行う。
;   いきなりキーオンすると前の音のエンベロープが引き継がれ音が濁るため、
;   必ず一度キーオフしてリセットしてから改めてキーオンする。
;
; 【ビットフラグとは】
;   KON/KOF は 1 バイトで 8 ボイス分を同時に制御するビットフラグ。
;   bit N = 1 でボイス N を操作する。
;   例: ボイス 3 だけキーオン → 00001000b = $08 を KON に書く
;
; [C 相当]
;   void note_on() {
;     int vbase = voice * 16;
;     DSP[KOF]           = 1 << voice;    // キーオフ (前の音を止める)
;     DSP[vbase + SRCN]  = DEFAULT_SRCN;  // 使うサンプル番号を指定
;     DSP[vbase + ADSR1] = ADSR1_VAL;     // エンベロープ (立ち上がり/減衰)
;     DSP[vbase + ADSR2] = ADSR2_VAL;     // エンベロープ (持続/解放)
;     int vol = vel / 2;
;     DSP[vbase + VVOLL] = vol;            // 音量 左
;     DSP[vbase + VVOLR] = vol;            // 音量 右
;     uint16_t pitch = pitch_table[note];
;     DSP[vbase + VPITCHL] = pitch & 0xFF; // 音程 下位バイト
;     DSP[vbase + VPITCHH] = pitch >> 8;   // 音程 上位バイト
;     DSP[KON] = 1 << voice;               // キーオン (発音開始)
;   }
; ============================================================
note_on:
    ; --- ボイスベースアドレス計算: vbase = voice * 16 ---
    ; 【意図】後続の DSP レジスター書き込みで繰り返し使うため ZP_VBASE に保存。
    ; [C] int vbase = voice * 16;
    MOV A, ZP_VOICE
    ASL A
    ASL A
    ASL A
    ASL A              ; A = voice * 16
    MOV ZP_VBASE, A    ; RAM[$14] = vbase

    ; --- SRCN: 使用サンプル番号 ---
    ; 【意図】DSP の各ボイスはサンプルディレクトリの何番目の BRR データを
    ;         鳴らすかを SRCN で指定する。今回は常にサンプル #0 (メイン音色) を使う。
    ; [C] DSP[vbase + SRCN] = DEFAULT_SRCN;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VSRCN    ; A = vbase + $04
    MOV DSPADDR, A
    MOV DSPDATA, ZP_SRCN   ; PC から受け取ったサンプル番号

    ; --- ADSR1: Attack/Decay エンベロープ設定 ---
    ; 【意図】鍵盤を押した後の音量の時間変化 (立ち上がり/減衰) を制御する。
    ;         $FF = Attack 最速 (瞬時に最大音量), Decay 最速。
    ;         Flower Garden の実測値をそのまま使う。
    ; [C] DSP[vbase + ADSR1] = 0xFF;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VADSR1   ; A = vbase + $05
    MOV DSPADDR, A
    MOV DSPDATA, #ADSR1_VAL

    ; --- ADSR2: Sustain/Release エンベロープ設定 ---
    ; 【意図】鍵盤を押し続けている間の音量 (Sustain) と
    ;         離した後の減衰時間 (Release) を制御する。
    ;         $E0 = Sustain レベル最大, Release 最長 (ゆっくり消える)。
    ; [C] DSP[vbase + ADSR2] = 0xE0;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VADSR2   ; A = vbase + $06
    MOV DSPADDR, A
    MOV DSPDATA, #ADSR2_VAL

    ; --- ボリューム設定 ---
    ; [C] int vol = vel / 2;
    MOV A, ZP_VEL
    LSR A                ; A = vel >> 1 = vel / 2  (0-63)
    MOV ZP_TMP, A

    ; [C] DSP[vbase + VVOLL] = vol;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VVOLL    ; A = vbase + $00
    MOV DSPADDR, A
    MOV DSPDATA, ZP_TMP

    ; [C] DSP[vbase + VVOLR] = vol;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VVOLR    ; A = vbase + $01
    MOV DSPADDR, A
    MOV DSPDATA, ZP_TMP

    ; --- ピッチ (音程) 設定 ---
    ; 【意図】ピッチレジスターは 14bit 値で、サンプルの再生速度を制御する。
    ;         $1000 = サンプルを原音で再生 (ノート 60 = C4 が基準)。
    ;         $2000 = 2倍速 = 1 オクターブ上、$0800 = 半速 = 1 オクターブ下。
    ;         MIDI ノート番号 → ピッチ値への変換は事前計算テーブルを使う。
    ;         (リアルタイムに 2^(n/12) を計算する浮動小数点演算は SPC700 には荷が重い)
    ; [C] uint16_t pitch = pitch_table[note];
    MOV X, ZP_NOTE          ; X = note (テーブルインデックス)
    MOV A, !$0800+X         ; A = pitch_lo[note]  (! = 16bit 絶対アドレス)
    MOV ZP_PTCHL, A
    MOV A, !$0880+X         ; A = pitch_hi[note]
    MOV ZP_PTCHH, A

    ; [C] DSP[vbase + VPITCHL] = pitch & 0xFF;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VPITCHL     ; A = vbase + $02
    MOV DSPADDR, A
    MOV DSPDATA, ZP_PTCHL

    ; [C] DSP[vbase + VPITCHH] = pitch >> 8;
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VPITCHH     ; A = vbase + $03
    MOV DSPADDR, A
    MOV DSPDATA, ZP_PTCHH

    ; --- キーオン (発音開始) ---
    ; NoteON 時は KOF を使わず直接 KON する。
    ; KOF → KON は SNES 実機 DSP でリリース状態のボイスに KON が効かない問題がある。
    ; NoteOFF 時の KOF で解放済みのボイスを再利用するため、KON エッジは保証される。
    ; 【意図】すべてのパラメーターが設定し終わった後に KON を書く。
    ;         KON に書いた瞬間 DSP が BRR データの読み込みを開始して発音する。
    ;         パラメーター設定前に KON すると不正なデータで鳴ってしまうため必ず最後。
    ; [C] DSP[KON] = 1 << voice; /* then clear after >1 DSP sample (31μs) */
    MOV A, ZP_VOICE
    CALL !get_voice_bit      ; A = 1 << voice
    MOV DSPADDR, #DSP_KON
    MOV DSPDATA, A           ; KON セット (発音トリガー)
    ; KON は 1 DSP サンプル周期 (31μs) の間 HIGH を保てばよい。
    ; クリアしないと毎サンプル (~31μs) 再トリガーされ silence になる。
    ; DBNZ Y, rel = 4 cycles; Y=10 → ×10 ≈ 40μs @1MHz (31μs を超える)
    MOV Y, #10
kon_wait:
    DBNZ Y, kon_wait
    MOV DSPDATA, #$00        ; KON クリア (DSPADDR は $4C のまま)

    RET

; ============================================================
; note_off: ノートオフ処理
;
; 【処理の意図】
;   鍵盤を離したときの処理。KOF (キーオフ) ビットを立てるだけ。
;   KOF を書いた後も DSP は ADSR2 の Release 設定に従ってゆっくり音量を下げる。
;   (Release=0 の場合は瞬時に消音)
;
; [C 相当]
;   void note_off() {
;     DSP[KOF] = 1 << voice;
;   }
; ============================================================
note_off:
    ; [C] DSP[KOF] = 1 << voice;
    MOV A, ZP_VOICE
    CALL !get_voice_bit
    MOV DSPADDR, #DSP_KOF
    MOV DSPDATA, A
    RET

; ============================================================
; set_pitch: ピッチ変更処理 (発音中のボイスの音程だけを変える)
;
; 【処理の意図】
;   ピッチベンドや LFO ビブラートで音程を変化させる際に使う。
;   KON/KOF を触らないので発音を止めずにピッチだけ更新できる。
;
; 入力 (ZP 変数):
;   ZP_VOICE  = ボイス番号 (0-7)
;   ZP_NOTE   = pitch_lo (PORT1 の値)
;   ZP_VEL    = pitch_hi (PORT2 の値)
;
; [C 相当]
;   void set_pitch() {
;     int vbase = voice * 16;
;     DSP[vbase + VPITCHL] = pitch_lo;
;     DSP[vbase + VPITCHH] = pitch_hi;
;   }
; ============================================================
set_pitch:
    ; --- ボイスベースアドレス計算: vbase = voice * 16 ---
    MOV A, ZP_VOICE
    ASL A
    ASL A
    ASL A
    ASL A              ; A = voice * 16
    MOV ZP_VBASE, A

    ; --- PITCH Lo ---
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VPITCHL     ; A = vbase + $02
    MOV DSPADDR, A
    MOV DSPDATA, ZP_NOTE    ; pitch_lo (PORT1 から)

    ; --- PITCH Hi ---
    MOV A, ZP_VBASE
    CLRC
    ADC A, #DSP_VPITCHH     ; A = vbase + $03
    MOV DSPADDR, A
    MOV DSPDATA, ZP_VEL     ; pitch_hi (PORT2 から)

    RET

; ============================================================
; get_voice_bit: ボイス番号 → ビットマスク変換
;
; 【処理の意図】
;   KON/KOF は 1 バイトのビットフラグ (bit N = ボイス N)。
;   ボイス番号 N から「N 番目のビットだけ 1」のマスクを作る必要がある。
;   これは 1 を N 回左シフトすることで実現できる (= 2^N)。
;   SPC700 にはビットシフト命令 (ASL) はあるが「N ビット一括シフト」はないため
;   ループで 1 回ずつシフトする。
;
; 入力: A = ボイス番号 (0-7)
; 出力: A = 1 << ボイス番号
;
; 例: voice=0 → 0b00000001 ($01) ← ボイス 0 だけ操作
;     voice=3 → 0b00001000 ($08) ← ボイス 3 だけ操作
;     voice=7 → 0b10000000 ($80) ← ボイス 7 だけ操作
;
; [C 相当]
;   uint8_t get_voice_bit(uint8_t voice) {
;     return (uint8_t)(1 << voice);
;   }
; ============================================================
get_voice_bit:
    ; [C] int count = voice;
    ;     uint8_t result = 1;
    ;     while (count-- > 0) result <<= 1;
    MOV Y, A     ; Y = シフト回数 (= voice)
    MOV A, #$01  ; A = 1 (初期値)

    ; [C] if (voice == 0) return 1;
    ; ボイス 0 はシフト不要なのでそのまま返す
    CMP Y, #$00
    BEQ get_voice_bit_done

get_voice_bit_loop:
    ; [C] result <<= 1;
    ASL A        ; A を 1 ビット左シフト (= ×2)

    ; DBNZ = Decrement and Branch if Not Zero
    ; 【意図】Y を 1 減らし、0 でなければループに戻る。
    ;         「カウンターを減らしながら指定回数繰り返す」定番パターン。
    ; [C] if (--count != 0) goto loop;
    DBNZ Y, get_voice_bit_loop

get_voice_bit_done:
    ; [C] return A;
    RET

; ============================================================
; ピッチルックアップテーブル ($0800/$0880)
;
; 【処理の意図】
;   MIDI ノート番号を SPC700 ピッチ値に変換するための事前計算テーブル。
;   計算式: pitch[n] = round(0x1000 * 2^((n - 60) / 12))
;
;   なぜテーブルを使うか:
;     正確には 2^(n/12) という計算が必要だが、SPC700 に浮動小数点演算はなく、
;     整数演算だけでリアルタイムに計算するのは難しい。
;     そのため 128 音分を C# で事前計算してバイナリとして埋め込んでいる。
;
;   なぜ Lo/Hi に分けるか:
;     SPC700 ピッチ値は 16bit (2 バイト) だが、
;     SPC700 で配列を扱う際は 1 バイト単位しか操作できないため
;     下位バイト・上位バイトを別々のテーブルに格納している。
;     (MOV A, !$0800+X で 1 バイトずつ取得)
;
;   ノート 60 (C4) でピッチ = $1000 = サンプルが原音で鳴る基準。
;   音程がずれる場合は実機で調整が必要 (サンプルの録音音程による)。
;
; [C 相当]
;   const uint8_t pitch_lo[128] = { 0x80, 0x88, ... };
;   const uint8_t pitch_hi[128] = { 0x00, 0x00, ... };
; ============================================================
.org $0800

pitch_table_lo:
; ノート  0- 11 (C-1 〜 B-1)
.db $80,$88,$90,$98,$A1,$AB,$B5,$C0,$CB,$D7,$E4,$F2
; ノート 12- 23 (C0  〜 B0)
.db $00,$0F,$1F,$30,$43,$56,$6A,$80,$96,$AF,$C8,$E3
; ノート 24- 35 (C1  〜 B1)
.db $00,$1E,$3F,$61,$85,$AB,$D4,$FF,$2D,$5D,$90,$C7
; ノート 36- 47 (C2  〜 B2)
.db $00,$3D,$7D,$C2,$0A,$57,$A8,$FE,$59,$BA,$21,$8D
; ノート 48- 59 (C3  〜 B3)
.db $00,$7A,$FB,$83,$14,$AE,$50,$FD,$B3,$74,$41,$1A
; ノート 60- 71 (C4  〜 B4) ← ノート60でピッチ=$1000
.db $00,$F4,$F6,$07,$29,$5C,$A1,$F9,$66,$E9,$82,$34
; ノート 72- 83 (C5  〜 B5)
.db $00,$E7,$EB,$0E,$51,$B7,$41,$F2,$CC,$D1,$04,$68
; ノート 84- 95 (C6  〜 B6)
.db $00,$CE,$D6,$1C,$A3,$6E,$82,$E4,$98,$A2,$09,$D1
; ノート 96-107 (C7  〜 B7)
.db $00,$9C,$AD,$38,$45,$DC,$05,$C9,$30,$45,$12,$A2
; ノート108-119 (C8  〜 B8)
.db $00,$39,$5A,$70,$8A,$B8,$0A,$91,$60,$8A,$24,$43
; ノート120-127 (C9  〜 G9)
.db $00,$72,$B3,$E0,$14,$70,$14,$22

.org $0880

pitch_table_hi:
; ノート  0- 11
.db $00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00
; ノート 12- 23
.db $01,$01,$01,$01,$01,$01,$01,$01,$01,$01,$01,$01
; ノート 24- 35
.db $02,$02,$02,$02,$02,$02,$02,$02,$03,$03,$03,$03
; ノート 36- 47
.db $04,$04,$04,$04,$05,$05,$05,$05,$06,$06,$07,$07
; ノート 48- 59
.db $08,$08,$08,$09,$0A,$0A,$0B,$0B,$0C,$0D,$0E,$0F
; ノート 60- 71 ← ノート60でピッチ=$1000
.db $10,$10,$11,$13,$14,$15,$16,$17,$19,$1A,$1C,$1E
; ノート 72- 83
.db $20,$21,$23,$26,$28,$2A,$2D,$2F,$32,$35,$39,$3C
; ノート 84- 95
.db $40,$43,$47,$4C,$50,$55,$5A,$5F,$65,$6B,$72,$78
; ノート 96-107
.db $80,$87,$8F,$98,$A1,$AA,$B5,$BF,$CB,$D7,$E4,$F1
; ノート108-119
.db $00,$0F,$1F,$30,$42,$55,$6A,$7F,$96,$AE,$C8,$E3
; ノート120-127
.db $00,$1E,$3E,$60,$85,$AB,$D4,$FF
