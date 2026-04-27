# SPC700 命令セット一覧

## レジスター（使える変数）

```
A   (8bit) アキュムレーター  ← 演算の中心、ほぼ毎回使う
X   (8bit) インデックス      ← アドレス計算やループカウンター
Y   (8bit) インデックス      ← X と同様
YA  (16bit) Y=上位, A=下位   ← MUL/DIV のみで使う
SP  (8bit) スタックポインター ← $01FF から下に伸びる
PC  (16bit) プログラムカウンター ← 次の命令のアドレス
PSW (8bit) フラグレジスター  ← 演算結果の状態を記録
```

PSW のビット構成：

```
  N V P B H I Z C
  │ │ │ │ │ │ │ └─ Carry (キャリー)
  │ │ │ │ │ │ └─── Zero (結果がゼロ)
  │ │ │ │ │ └───── Interrupt enable
  │ │ │ │ └─────── Half carry (bit3→4 のキャリー)
  │ │ │ └───────── Break
  │ │ └─────────── Direct Page (0=$00xx, 1=$01xx)
  │ └───────────── Overflow (符号付き演算の桁あふれ)
  └─────────────── Negative (結果が負)
```

---

## 1. データ転送命令 `MOV`

SPC700 で最も頻出の命令です。

```asm
; レジスター ← 即値
MOV A, #$42       ; A = 0x42
MOV X, #$00       ; X = 0
MOV Y, #$08       ; Y = 8

; レジスター ← メモリー (直接ページ, 8bitアドレス $00-$FF)
MOV A, $10        ; A = RAM[$10]
MOV A, $10+X      ; A = RAM[$10 + X]  ← X でオフセット

; レジスター ← メモリー (絶対アドレス, 16bit, ! が必要)
MOV A, !$0800     ; A = RAM[$0800]
MOV A, !$0800+X   ; A = RAM[$0800 + X]  ← ピッチテーブル参照に使用

; メモリー ← レジスター
MOV $10, A        ; RAM[$10] = A
MOV $F2, A        ; RAM[$F2] = A  ← DSP アドレス選択に使用

; レジスター間転送
MOV A, X          ; A = X
MOV A, Y          ; A = Y
MOV X, A          ; X = A
MOV Y, A          ; Y = A
MOV SP, X         ; SP = X  ← SP への代入は X 経由のみ
MOV X, SP         ; X = SP

; メモリー ← 即値 (レジスター介さず直接書ける)
MOV $10, #$FF     ; RAM[$10] = 0xFF
```

**ドライバーでの使用例：**

```asm
MOV X, #$CF
MOV SP, X         ; スタックポインター初期化

MOV A, !$0800+X   ; ピッチテーブルから X 番目のバイトを読む
```

---

## 2. 算術命令

```asm
; 加算 (Add with Carry)
CLRC              ; まずキャリーをクリア
ADC A, #$04       ; A = A + 4 + carry  ← 実質 A += 4

; 減算 (Subtract with Carry)
SETC              ; まずキャリーをセット
SBC A, #$01       ; A = A - 1 - (1-carry) ← 実質 A -= 1

; インクリメント / デクリメント (キャリー影響なし)
INC A             ; A++
INC X             ; X++
INC Y             ; Y++
INC $10           ; RAM[$10]++
DEC A             ; A--
DEC Y             ; Y--

; 比較 (フラグのみ変化、A は変わらない)
CMP A, #$08       ; A と 8 を比較して Z/N/C フラグを更新
CMP A, $10        ; A と RAM[$10] を比較

; 乗算・除算 (16bit 演算)
MUL YA            ; YA = Y × A  (Y=上位, A=下位)
DIV YA, X         ; A = YA ÷ X の商、Y = 余り
```

---

## 3. 論理演算命令

```asm
AND A, #$0F       ; A = A & 0x0F  (下位4ビットだけ残す)
OR  A, #$80       ; A = A | 0x80  (最上位ビットをセット)
EOR A, #$FF       ; A = A ^ 0xFF  (全ビット反転)

; ダイレクトページ同士の演算 (A を使わずに直接操作できる)
AND $10, $11      ; RAM[$10] &= RAM[$11]
OR  $10, $11      ; RAM[$10] |= RAM[$11]
```

---

## 4. シフト・ローテート命令

```asm
; ASL = Arithmetic Shift Left (左シフト = ×2)
ASL A             ; A <<= 1  (最上位ビットは C へ)

; LSR = Logical Shift Right (右シフト = ÷2)
LSR A             ; A >>= 1  (最下位ビットは C へ)

; ROL = Rotate Left (C を含む循環左シフト)
ROL A             ; {C, A} を1ビット左回転

; ROR = Rotate Right (C を含む循環右シフト)
ROR A             ; {A, C} を1ビット右回転

; XCN = Exchange Nibble (上位・下位4ビットを入れ替え)
XCN A             ; A = (A>>4) | (A<<4)
```

**ドライバーでの使用例（ボイス番号 → ベースアドレス変換）：**

```asm
MOV A, ZP_VOICE   ; A = ボイス番号 (例: 3)
ASL A             ; A = 6
ASL A             ; A = 12
ASL A             ; A = 24
ASL A             ; A = 48 = $30  ← voice 3 のレジスターベース
```

---

## 5. 分岐命令（すべて相対ジャンプ ±127 バイト）

```asm
; 比較結果で分岐
BEQ label         ; Z=1 なら分岐 (Branch if EQual)
BNE label         ; Z=0 なら分岐 (Branch if Not Equal)
BCS label         ; C=1 なら分岐 (Branch if Carry Set)
BCC label         ; C=0 なら分岐 (Branch if Carry Clear)
BMI label         ; N=1 なら分岐 (Branch if MInus)
BPL label         ; N=0 なら分岐 (Branch if PLus)
BVS label         ; V=1 なら分岐
BVC label         ; V=0 なら分岐

; 無条件分岐
BRA label         ; 常に分岐 (Branch Always)

; デクリメントして0でなければ分岐 (ループによく使う)
DBNZ Y, label     ; Y-- して Y≠0 なら label へ
DBNZ $10, label   ; RAM[$10]-- して ≠0 なら label へ
```

**ドライバーでの使用例（ループ）：**

```asm
    MOV Y, #$08
loop:
    ; 何かの処理
    DBNZ Y, loop  ; Y を 8→7→6→...→1→0 と減らしながらループ
```

---

## 6. ジャンプ・サブルーチン命令

```asm
; ジャンプ (戻らない)
JMP !$0200        ; PC = $0200 に飛ぶ

; サブルーチン呼び出し (戻りアドレスをスタックに積む)
CALL !dsp_init    ; スタックに PC を push して dsp_init へ

; サブルーチンから戻る
RET               ; スタックから PC を pop して戻る
```

---

## 7. スタック命令

```asm
PUSH A            ; RAM[$0100 + SP] = A, SP--
PUSH X            ; RAM[$0100 + SP] = X, SP--
PUSH Y            ; SP を使って Y を保存
PUSH PSW          ; フラグを保存 (割り込みハンドラーで使用)

POP A             ; SP++, A = RAM[$0100 + SP]
POP X
POP Y
POP PSW
```

---

## 8. ビット操作命令（SPC700 の特徴的な命令）

```asm
; ダイレクトページの特定ビットを直接操作
SET1 $10.3        ; RAM[$10] のビット3 をセット
CLR1 $10.3        ; RAM[$10] のビット3 をクリア

; 特定ビットの状態で分岐
BBS $10.3, label  ; RAM[$10] のビット3 が 1 なら分岐
BBC $10.3, label  ; RAM[$10] のビット3 が 0 なら分岐
```

---

## 9. フラグ操作命令

```asm
CLRC              ; C = 0 (キャリークリア, ADC で桁上がりなし加算に使う)
SETC              ; C = 1 (キャリーセット)
NOTC              ; C = !C (キャリー反転)
CLRV              ; V = 0 (オーバーフロークリア)
CLRP              ; P = 0 (ダイレクトページを $0000 に)
SETP              ; P = 1 (ダイレクトページを $0100 に)
EI                ; 割り込み有効
DI                ; 割り込み無効
NOP               ; 何もしない (タイミング調整に使う)
```

---

## まとめ：命令の使用頻度イメージ

| 頻度 | 命令 |
|---|---|
| よく使う | `MOV`, `ADC`, `CMP`, `ASL`, `LSR` |
| よく使う | `BEQ`, `BNE`, `BRA`, `DBNZ` |
| よく使う | `CALL`, `RET`, `CLRC` |
| たまに使う | `AND`, `OR`, `EOR`, `INC`, `DEC` |
| たまに使う | `PUSH`, `POP` |
| 特殊用途 | `MUL`, `DIV`, `XCN` |
| 特殊用途 | `SET1`, `CLR1`, `BBS`, `BBC` |
| 特殊用途 | `SLEEP`, `STOP` |

---

## アドレッシングモード早見表

| 記法 | 意味 | 例 |
|---|---|---|
| `#$XX` | 即値 | `MOV A, #$42` |
| `$XX` | ダイレクトページ (8bit) | `MOV A, $10` |
| `$XX+X` | ダイレクトページ + X | `MOV A, $10+X` |
| `!$XXXX` | 絶対アドレス (16bit) | `MOV A, !$0800` |
| `!$XXXX+X` | 絶対アドレス + X | `MOV A, !$0800+X` |
| `(X)` | X の指すアドレス | `MOV A, (X)` |
