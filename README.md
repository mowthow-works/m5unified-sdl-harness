# m5unified-sdl-harness

M5Stack（主に CoreS3 / CoreS3 SE）向けに書いたアプリを、**実機に焼かずに PC の中でそのまま動かす**ための開発用シミュレータ基盤です。

対象は `M5Unified` / `M5GFX` + Arduino ベースのアプリ。ビルドは WSL2（Ubuntu + WSLg）上で行い、公式 SDL2 バックエンドを使ってネイティブ実行します。

## 何ができるか

- **焼き込みなしで実行**：実機向けビルド（ESP-IDF で約17分）＋書き込みのサイクルを回さずに、PC 上で画面・音・入力の動作を確認できます
- **速い開発ループ**：増分ビルドは実測で約3秒（後述）。直してすぐ見る、が成立します
- **本物のデバッグ**：gdb のブレークポイント／ステップ実行、ASan・UBSan・TSan 等のサニタイザが使えます
- **自動テスト**：ヘッドレス実行＋スクリーンショット撮影＋入力注入をスクリプト化でき、CTest で回帰テストを回せます
- **実績**：ファミコンエミュレータ（M5StackNesEmu）をこの基盤に接続し、ゲーム（ツインビー等）が PC 上で動作することを確認済みです。実機コードの変更は2ファイルのみ（いずれも実機の挙動を変えない範囲）でした。接続方法は同リポジトリの `native_sim/` が参考実装になります

## 先に知っておいてほしいこと（できることの境界と制約）

これは ESP32 のチップを再現する「エミュレータ」ではありません。同じソースコードを PC 用にコンパイルし直し、画面・音・入力・OS の機能を互換レイヤー（シム）で受けて動かす仕組みです。アプリのロジック、画面の見た目、入力への反応は信用できますが、ハードウェアに依存する部分には以下の制約があります。

### 再現されないもの

- **速度とタイミング**：CPU 速度、fps、割り込みの遅延、FreeRTOS のスケジューリング精度は再現されません。タスクの優先度とコア固定（`xTaskCreatePinnedToCore` のコア指定）は無視されます
- **メモリの制約**：内部 RAM / PSRAM の容量と圧迫は再現されません。PSRAM 向けの確保はホストのヒープに割り当てられるため、メモリ不足の挙動は実機と異なります。タスクのスタックもホスト側の大きなサイズになるため、**実機の小さなスタックで起きるオーバーフローは PC では再現しません**
- **電源まわり**：AXP2101 等の PMIC は「存在しない」ものとして扱われます。バッテリー残量・充電・スリープ／ディープスリープの挙動は実物ではありません
- **実機そのものの動作**：実機用 `.bin` は動きません。書き込み、パーティション、OTA のレイアウトは対象外です

### 挙動が実機と異なるもの

- **通信**：Wi-Fi / WebServer はスタブで、本物の通信はしません。OTA も実際の書き込みは行いません
- **入力**：タッチパネルはマウス、ボタンはキーボードで代用します。物理ゲームパッドは未対応です（WSL2 側の制約のため凍結中）。Faces 等の I2C デバイスは、レジスタ読み書きの意味だけを再現し、電気的なタイミングや実物の癖は再現しません
- **音**：スピーカー出力は SDL 経由で、遅延や音質は実機（I2S）と異なります。マイク入力は未対応です
- **ストレージ**：SD / LittleFS はローカルディレクトリへの対応付けです。速度、ファイルシステムの癖、抜き差しの挙動は再現しません
- **LED**：RMT LED はスタブで、実際の発光はしません

**最終確認は実機で行ってください**。この基盤の役割は「実機確認の回数を減らすこと」です。

実機側の接続情報（コネクタ・バス・外付け LED 等）は [docs/REAL_DEVICE_GUIDE.md](docs/REAL_DEVICE_GUIDE.md) を参照してください。

## アーキテクチャ

上から下へ読むと、アプリが実機の代わりに何を通って PC で動くかが分かります。ハーネス本体とシム群が「実機のふり」をする層で、その下は全部 WSL2 上の SDL2 です。

```mermaid
flowchart TB
    subgraph L1["アプリケーション層"]
        App["ユーザーのアプリ（例：M5StackNesEmu）<br/>setup() / loop() ・ displayTask ・ faces_pad.cpp ・ SD / Preferences"]
    end
    subgraph L2["ライブラリ層"]
        Libs["M5Unified / M5GFX（公式 SDL2 バックエンド）<br/>M5.Display ・ M5.Speaker ・ M5.BtnA/B/C ・ M5.In_I2C"]
    end
    subgraph L3["ハーネス層"]
        Harness["実行基盤（m5_sdl_harness）<br/>sdl_main / Panel_sdl::main ・ display_mutex ・ save_screenshot_ppm ・ M5_SDL_SCRIPT"]
        subgraph L3b["互換シム層"]
            FreeRTOS["FreeRTOS シム<br/>タスク / Queue / vTaskDelay"]
            I2C["仮想 I2C バス<br/>Faces Gamepad3（0x08）"]
            Storage["ストレージ・設定<br/>SD / LittleFS / Preferences → ローカル"]
            ESP["ESP32 / Arduino 基本<br/>esp_timer / heap_caps / esp_restart"]
            VFS["仮想 VFS<br/>--wrap fopen / stat ・ /xip/ → ROM へ"]
            Stubs["スタブ群<br/>RMT / Wi-Fi / OTA / 電源（通信はしない）"]
        end
    end
    subgraph L4["ホスト層"]
        Host["WSL2 + WSLg / SDL2<br/>ウィンドウ 320×240 ・ 音声 ・ キーボード / マウス"]
    end

    App --> Libs
    Libs --> Harness
    Harness --> FreeRTOS
    Harness --> I2C
    Harness --> Storage
    Harness --> ESP
    Harness --> VFS
    Harness --> Stubs
    FreeRTOS --> Host
    I2C --> Host
    Storage --> Host
    ESP --> Host
    VFS --> Host
    Stubs --> Host
```

## クイックスタート

### 1. 必要パッケージ（初回のみ、WSL2 の Ubuntu で）

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config libsdl2-dev
```

### 2. ビルド

```bash
cd <repo-root>
./scripts/build.sh
```

ビルド成果物は WSL2 の Linux 側（既定 `~/build/m5unified-sdl-harness`）に置かれます。Windows マウント配下でビルドすると I/O がボトルネックになるため、この配置が前提です。

直接 CMake を呼ぶ場合は：

```bash
cmake -S . -B ~/build/m5unified-sdl-harness -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build ~/build/m5unified-sdl-harness --parallel
```

### 3. 実行

最小サンプル（ウィンドウ表示・音・マウス＝タッチ・キー入力）：

```bash
~/build/m5unified-sdl-harness/m5_minimal_example
```

総合デモ（シム一式＋仮想 Faces Gamepad3 の確認）：

```bash
~/build/m5unified-sdl-harness/m5_shim_demo
```

ヘッドレス（画面なし・自動終了）のスモークテスト：

```bash
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy M5_SDL_AUTO_EXIT_MS=1500 \
  ~/build/m5unified-sdl-harness/m5_minimal_example
```

### 4. 自動テスト

```bash
ctest --test-dir ~/build/m5unified-sdl-harness --output-on-failure
```

## サンプル一覧

| サンプル | 内容 |
|---|---|
| `examples/minimal` | 320×240 描画、`M5.Speaker` の音、マウス（タッチ）、矢印キー（BtnA/B/C/PWR）の最小構成 |
| `examples/thread_spike` | FreeRTOS の Queue とワーカー描画の安全性を検証したスパイク（後述のスレッド設計指針の根拠） |
| `examples/shim_demo` | Phase 2 の全シム＋仮想 Faces＋PPM スクリーンショットの総合デモ／自己テスト |

## 自分のアプリを載せるには

アプリ側の CMake から `m5_sdl_shims`（必要に応じて `m5_sdl_harness`）をリンクすると、次節のシムが使えるようになります。実例として M5StackNesEmu の `native_sim/`（接続レシピ一式）がそのまま参考になります。

実機コードへの変更が必要になるのは例外的な箇所だけで、実際に NES エミュレータで必要だったのは、64bit 環境でのポインタ切り捨て修正など数箇所でした。

## シムがカバーするもの

実機コードを無改造〜最小修正で動かすための互換レイヤーです。

- **仮想 I2C バス**：`m5::I2C_Class` をリンカの `--wrap` でフックし、登録済みアドレスへのアクセスを仮想デバイスへ振り分けます（未登録アドレスは元の実装へフォールバック）
- **仮想 Faces Gamepad3**（I2C アドレス `0x08`）：既定で登録済み。キーボードと、自動テスト用のプログラム注入（`set_injected_mask()`）に対応
- **メモリ**：`heap_caps_*` / `ps_malloc` 等の PSRAM 向け確保をホストのヒープへ割り当てます
- **時間**：`esp_timer`、`millis()` / `micros()` / `delay()` 等
- **FreeRTOS**：タスク（`xTaskCreate` / `xTaskCreatePinnedToCore`）、Queue、タイマー、遅延。コア指定は無視されます
- **ストレージ・設定**：`SD` / `LittleFS` をローカルディレクトリへ、`Preferences` をローカルファイルへ対応付けます
- **スタブ**：RMT LED（SK6812）、OTA / パーティション、DeepSleep、Wi-Fi / WebServer / DNS は「呼ばれても壊れない」互換スタブです。**本物の通信はしません**
- **電源**：AXP2101 等は「存在しない」扱いになり、アプリ側の機種判定で安全にスキップされる想定です

### Faces Gamepad3 のキーボード割り当て

| 実機の入力 | キーボード |
|---|---|
| 十字キー | `WASD` / 矢印キー |
| A ボタン | `Z` / `J` |
| B ボタン | `X` / `K` |
| SELECT | `Tab` / 右 `Shift` |
| START | `Enter` / `Space` |

## 環境変数

| 環境変数 | 意味 |
|---|---|
| `M5_SDL_SD_ROOT` | `SD` のマウント先ディレクトリ（既定 `./sdcard`） |
| `M5_SDL_FLASH_ROOT` | `LittleFS` のマウント先ディレクトリ（既定 `./flash`） |
| `M5_SDL_PREFS_PATH` | `Preferences` の保存ファイル（既定 `./prefs.ini`） |
| `M5_SDL_AUTO_EXIT_MS` | 指定ミリ秒後に自動終了する（ヘッドレス検証用） |
| `M5_SDL_SCREENSHOT_OUT` | スクリーンショット（PPM）の保存先 |
| `M5_SDL_SCRIPT` | 時刻指定スクリプト：スクリーンショット／パッド入力注入／終了を自動実行する（例は後述） |
| `SDL_VIDEODRIVER` | `dummy` または `offscreen` でヘッドレス実行 |

`M5_SDL_SCRIPT` の例（3.6秒でメニューを撮影 → Aボタンを注入 → 6秒でゲーム画面を撮影 → 終了）：

```bash
M5_SDL_SCRIPT="3600:shot:shot_menu.ppm;3800:pad:A;4000:pad:0;6000:shot:shot_game.ppm;6200:quit"
```

## ビルド時間の実測値

測定環境：WSL2（Ubuntu、GCC 15.2.0、Ninja 1.13.2、SDL 2.32.10）、ビルド出力は Linux 側。

| 対象 | 所要時間 |
|---|---|
| 公式 `PlatformIO_SDL` サンプルの初回ビルド | 22.07 秒 |
| 本リポジトリの初回ビルド（configure 23 秒＋全ビルド） | 12 秒 |
| 増分ビルド（最小サンプルを1ファイル変更） | **2.35 秒** |
| 増分ビルド（総合デモ、シム群リンク込み） | **3.14 秒** |

比較として、実機向け ESP-IDF ビルドは同等規模のファームで約17分（1,041秒）でした。

## スレッド設計の指針（重要）

SDL バックエンドの内部構造と実測（`examples/thread_spike`、ASan/TSan 併用）から得た結論です。アプリを載せるときはこの3点を守ってください。

1. **SDL のイベント処理と画面更新は OS のメインスレッドが担当します**。タスク側でメインスレッドをブロックしないでください
2. **描画は「1つのタスクが `M5.Display` を専有する」構成なら安全です**（実測で約61fps、競合なし）。NES エミュレータの displayTask 型の構成がこれにあたります
3. **複数タスクから同時に描画する場合は排他が必要です**。`startWrite()`〜`endWrite()` の区間には内部の排他がないため、ハーネスが提供する `display_mutex()` で囲うか、描画を単一タスクへ集約してください。無保護の複数タスク描画では ThreadSanitizer でデータ競合が検出されています

サニタイザを使う場合：

```bash
cmake -S . -B ~/build/m5unified-sdl-harness-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DM5_SDL_SANITIZERS=ON
cmake --build ~/build/m5unified-sdl-harness-asan --parallel
```

※ ASan/UBSan 実行時は、上流 `M5GFX` 内部の既知の報告（終了時のバッファ未解放に対する LSan、未アラインメモリコピーに対する UBSan）が出ます。メモリ破壊の検証が目的なら `ASAN_OPTIONS=detect_leaks=0` を併用してください。

## ディレクトリ構成

- `CMakeLists.txt`：依存ライブラリの取得、静的ライブラリ・サンプル・CTest の定義
- `harness/`：SDL ランナーと公開ヘッダ（`display_mutex`、`save_screenshot_ppm`、`request_quit` 等）
- `shims/`：互換レイヤー（シム）のヘッダと実装
- `examples/`：サンプル3種（前述）
- `scripts/build.sh`：Linux 側ビルドディレクトリへビルドするヘルパー

## 依存ライブラリの取り込み方式

CMake の `FetchContent` でタグ固定して取得します（`M5GFX 0.3.0` / `M5Unified 0.2.29`）。

上流の `CMakeLists.txt` は ESP-IDF 用のため、そのままでは使えません。`FetchContent_Populate` でソースだけを展開し、SDL2 用の静的ライブラリ（`m5gfx_sdl` / `m5unified_sdl`）としてこちらで構成しています。これにより、リポジトリ単体で同じバージョン構成を再現できます。

## License

MIT License（詳細は `LICENSE` を参照）。

取得するサードパーティライブラリ（`M5GFX`、`M5Unified`、`SDL2`）はそれぞれのライセンスに従います。
