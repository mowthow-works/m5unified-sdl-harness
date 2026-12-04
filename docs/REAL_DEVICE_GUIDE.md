# 実機ガイド：コネクタ・バス・外付け LED（CoreS3 SE）

CoreS3 SE 実機まわりの接続情報のまとめ。本体に無い機能（アプリから制御できる LED 等）は、ポートやバスに外付けして使う。

## 本体の前提

- 本体にアプリから制御できる LED は無い。あるのは AXP2101 管理の充電インジケータ（赤 LED）と、ダウンロードモード用の内部緑 LED のみ
- 画面は 320×240（ILI9342C）、タッチは FT6336U（I2C 0x38）

## コネクタ（Grove ポート、HY2.0-4P）

側面の3ポート。色で役割が決まっている。

| ポート | 色 | 信号 | 用途 |
|---|---|---|---|
| PORT.A | 赤 | I2C（G2 / G1） | I2C 機器（センサー等） |
| PORT.B | 黒 | GPIO（G9 / G8） | デジタル入出力。LED 等はここ |
| PORT.C | 青 | UART（G18 / G17、RX / TX） | シリアル機器 |

## M5-Bus（底面バス）

本体底面のバスコネクタ。Faces Bottom3 等のベースはここに接続する。出ているピンは：

G0 / G1 / G2 / G5 / G6 / G7 / G8 / G9 / G10 / G11 / G12 / G13 / G14 / G17 / G18 / G35 / G36 / G37 / G43 / G44

- Grove ポートの信号も、元はこのバスのピンと対応している（例：PORT.B の GPIO は G8 / G9）
- ベースを付けると底面の microSD スロットが隠れる機種構成があるため、カードの抜き差しはベースを外してから行う

## 外付け LED の点滅（Lチカ）

PORT.B（黒）を使う。

### 接続

- Grove 規格の LED モジュールが簡単（抵抗内蔵のものが多い）
- 裸の LED の場合は GPIO → 抵抗（220Ω〜1kΩ）→ LED（アノード→カソード）→ GND の直列。GPIO 出力は 3.3V で、1ピンに流せる電流には上限があるため、抵抗なしで直接つながない

### コード（Arduino / M5Unified）

```cpp
#include <M5Unified.h>

static constexpr int LED_PIN = 8;  // PORT.B の G8

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  pinMode(LED_PIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_PIN, HIGH);
  delay(500);
  digitalWrite(LED_PIN, LOW);
  delay(500);
}
```

## ハーネス側との関係

- ハーネス（m5unified-sdl-harness）では現在、GPIO 出力の可視化は未実装。実機のこの方法に対応する確認手段は今のところ無い（仮想 LED / GPIO 表示は今後の課題）
- 仮想 I2C バスと仮想 Faces Gamepad3（0x08）は実装済みで、I2C 機器のレジスタ読み書きの意味は PC 上でも再現される
