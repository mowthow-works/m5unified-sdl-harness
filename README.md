# m5unified-sdl-harness

`M5Unified` / `M5GFX` + Arduino ベースの M5Stack（主に **CoreS3 / CoreS3 SE**）アプリケーションを、WSL2（Ubuntu + WSLg）上の公式 SDL2 バックエンドで高速ビルド＆ネイティブ実行するための汎用シミュレータ基盤です。

- 対象環境: WSL2（Ubuntu） + `libsdl2-dev` + CMake + Ninja
- デフォルトターゲット設定: `M5GFX_BOARD=board_M5StackCoreS3SE`（320×240）, `M5GFX_SCALE=2`
- ビルド出力先: WSL2 の Linux ファイルシステム側（既定 `~/build/m5unified-sdl-harness`）に配置し、Windows 側マウント配下での I/O ボトルネックを回避

---

## ディレクトリ構成

- `CMakeLists.txt`: `M5GFX` / `M5Unified` の取得とネイティブ静的ライブラリ・サンプル定義
- `harness/include/m5_sdl_harness.hpp`: ハーネス公開ヘッダ
- `harness/src/sdl_main.cpp`: `lgfx::Panel_sdl::main()` を起動する最小ランナー（`M5_SDL_AUTO_EXIT_MS` 対応）
- `examples/minimal/main.cpp`: 320×240 描画・`M5.Speaker` 音声・マウス（タッチ）・キーボード入力の最小サンプル
- `examples/thread_spike/main.cpp`: FreeRTOS キュー／ワーカースレッド描画の安全性検証スパイク
- `scripts/build.sh`: WSL2 側ビルドディレクトリへ CMake + Ninja ビルドを行うヘルパー

---

## 依存ライブラリの取り込み方式と理由

`CMakeLists.txt` では CMake の **`FetchContent`** を用いて以下をタグ固定で取得しています。

- `m5stack/M5GFX`: `0.3.0`
- `m5stack/M5Unified`: `0.2.29`

### 採用理由
1. **再現性**: リポジトリ単体でバージョンが厳密に固定され、手動クローンや PlatformIO のグローバルキャッシュに依存せず誰でも同じ構成を再現できる。
2. **ESP-IDF 用 `CMakeLists.txt` の回避**: 上流の `M5GFX` / `M5Unified` ルートの `CMakeLists.txt` は ESP-IDF（`register_component()`）向けであるため、`FetchContent_Populate` でソースのみを展開し、ネイティブ SDL2 用の静的ライブラリ（`m5gfx_sdl` / `m5unified_sdl`）として明示的に構成している。
3. **ビルド速度**: 展開先とビルド成果物を WSL2 側（`~/build/m5unified-sdl-harness`）に置くため、2回目以降の configure / 増分ビルドは極めて高速に完了する。

---

## 前提パッケージとビルド・実行手順（WSL2）

### 1. 必要パッケージ（初回のみ）

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config libsdl2-dev
```

### 2. ビルド（ビルド出力先は Linux 側 `~/build/...`）

```bash
cd <repo-root>
./scripts/build.sh
```

または直接 CMake を呼び出す場合：

```bash
cmake -S . -B ~/build/m5unified-sdl-harness -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build ~/build/m5unified-sdl-harness --parallel
```

ASan / UBSan を有効にする場合：

```bash
cmake -S . -B ~/build/m5unified-sdl-harness-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DM5_SDL_SANITIZERS=ON
cmake --build ~/build/m5unified-sdl-harness-asan --parallel
```

### 3. 実行（WSLg / ヘッドレス）

WSLg 上でウィンドウと音声を出して動作確認する（マウスクリック／ドラッグで描画＋音、矢印キーで BtnA/B/C/PWR 反応）：

```bash
~/build/m5unified-sdl-harness/m5_minimal_example
```

ヘッドレス（`dummy` ドライバ＋自動終了）でスモークテストする場合：

```bash
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy M5_SDL_AUTO_EXIT_MS=1500 \
  ~/build/m5unified-sdl-harness/m5_minimal_example
```

---

## ビルド時間の実測値（Phase 1）

測定環境: WSL2 (Ubuntu, GCC 15.2.0, Ninja 1.13.2, SDL 2.32.10, `~/build/...` に出力)

| 対象 | フェーズ | 所要時間 | 備考 |
|---|---|---|---|
| 公式 `M5Unified/examples/PlatformIO_SDL` (`board_M5StackCoreS3SE`) | 初回ビルド（`pio run -e native`） | **22.07 秒**（全体 23 秒） | PlatformIO venv 導入 22 秒、公式クローン 12 秒 |
| 本リポジトリ（CMake + Ninja） | CMake configure（`FetchContent` 含む） | **23 秒** | `M5GFX 0.3.0` + `M5Unified 0.2.29` 取得含む |
| 本リポジトリ（CMake + Ninja） | 初回全コンパイル・リンク（25 ステップ） | **12 秒** | `m5gfx_sdl` + `m5unified_sdl` + `m5_sdl_harness` + `m5_minimal_example` |
| 本リポジトリ（CMake + Ninja） | **増分ビルド**（`examples/minimal/main.cpp` 編集後） | **2.345 秒（約 2.3 秒）** | 目標「数秒ビルド」を達成 |

---

## スレッドモデルの設計指針（Phase 1 スパイク結果）

### `M5GFX` (`Panel_sdl`) の内部構造
- OS のメインスレッドは `Panel_sdl::main()` 内で SDL イベント処理と `SDL_UpdateTexture` / `SDL_RenderPresent` のみを担当する。
- アプリ側の `setup()` / `loop()`（`user_func`）自体が `SDL_CreateThread` で作られたサブスレッド上で動作する。
- `M5.Display` のピクセル書き込みは SDL Video API を直接呼ばず、`_sdl_mutex` で保護された CPU メモリ上のフレームバッファへ書き込み、セマフォでメインスレッドへ更新通知する設計になっている。
- ただし **`LGFXBase` / `IPanel` のトランザクション状態（`startWrite()` / `endWrite()` / `setWindow()` / `setCursor()` 等）にはスレッド間の排他が存在しない**。

### スパイク実測結果（`examples/thread_spike/main.cpp`）

`272×240` RGB565 フレームを Queue（サイズ 2、満杯時上書き）経由で転送し、Debug（WSLg 120 フレーム）、ASan/UBSan（90 フレーム）、ThreadSanitizer（60 フレーム）で比較した：

| モード | 説明 | Debug 実行 (WSLg) | ASan/UBSan | ThreadSanitizer（新規データレース） |
|---|---|---|---|---|
| `main`（方式a） | `loop()` スレッドで Queue 受信＋描画＋HUD | **60.9 fps** (120f / 1971ms, drop 0) | 正常完走（終了時 `Panel_sdl` 内部 LSan のみ） | ベースラインと同等（追加レース **0 件**） |
| `worker`（方式b） | 専用ワーカースレッドのみで直接描画（`loop()` は非描画） | **61.0 fps** (120f / 1967ms, drop 0) | 正常完走（同上） | ベースラインと同等（追加レース **0 件**） |
| `worker_locked` | ワーカースレッド描画＋`loop()` HUD 描画（`std::mutex` で排他） | **60.9 fps** (120f / 1970ms, drop 0) | 正常完走（同上） | ベースラインと同等（追加レース **0 件**） |
| `worker_unlocked` | ワーカースレッド描画＋`loop()` HUD 描画（**排他なし**） | 60.7 fps (120f / 1977ms, drop 0) | 正常完走（同上） | **`IPanel::startWrite` / `endWrite` に新規データレース発生** |

※ ASan/UBSan 実行時は `M5GFX` の `Panel_sdl` が終了時に解放しない内部バッファに対する LeakSanitizer 報告、および `Panel_FrameBufferBase.inl` の未アラインコピーに対する UBSan 警告が出るため、CI 等でメモリ破壊のみ検証する場合は `ASAN_OPTIONS=detect_leaks=0` 等を併用する想定とする。

### Phase 2（FreeRTOS シム）への設計指針
1. **OS メインスレッドの専有維持**: `Panel_sdl::main()` に SDL イベント＆テクスチャ更新を任せ、`xTaskCreatePinnedToCore` シムで生成したタスク（`std::thread`）は OS メインスレッドをブロックしない。
2. **単一描画タスク専有の許容**: 方式(b)のように **1 つの描画タスク（例：`displayTask`）だけが `M5.Display` を専有する設計**（ポーズ遷移時はタスクアイドル待ちする構成）であれば、ワーカースレッドからの直接描画でも安全かつ 60fps で動作する。
3. **複数スレッド競合の防止**: 複数タスクまたは `loop()` から同時に `M5.Display` を呼ぶ場合は、`startWrite()`〜`endWrite()` や描画ブロック単位での **ディスプレイ排他ミューテックス**、あるいは方式(a)（単一スレッドへの描画キュー集約）を必須とする。
4. **安全な終了順序**: アプリ終了・再起動時は、生成した全 FreeRTOS タスク／ワーカースレッドを停止・`join` してから `SDL_QUIT` を発行する。

---

## Phase 2 向け設計方針メモ

Phase 2 で実装する汎用シム群は以下の設計方針に従う。

- **仮想 I2C バス**:
  - I2C アドレス（`uint8_t addr`）をキーにした仮想デバイス登録 API を用意し、`M5.In_I2C` / `Wire` のトランザクションをアドレス別にディスパッチする。
  - **Faces Gamepad3**（I2C アドレス `0x08` のレジスタ `0x00` / `0xD0` 読み取り）は、その仮想デバイス登録 API 上の 1 デバイスとして実装し、PC キーボード／SDL ゲームパッド入力へ割り当てる。
- **`heap_caps` シム**:
  - `heap_caps_malloc` / `heap_caps_calloc` 等において、`MALLOC_CAP_SPIRAM`（および `MALLOC_CAP_DMA` / `MALLOC_CAP_INTERNAL`）指定時はホスト側の通常ヒープ（`malloc` / `calloc`）へ割り当てる。
  - `esp_ptr_external_ram()` 等の判定 API も整合させ、実機の PSRAM 前提の大きな ROM／フレームバッファ確保がそのまま無改造で通るようにする。
- **ヘッドレス実行とスクリーンショット**:
  - 自動テストや CI でのスクリーンショット取得は、SDL の **`SDL_VIDEODRIVER=dummy`**（または **`offscreen`**）および **`SDL_AUDIODRIVER=dummy`** の環境変数切替で対応する想定とする。

---

## License

MIT License（詳細は `LICENSE` を参照）。
取得するサードパーティライブラリ（`M5GFX`, `M5Unified`, `SDL2`）はそれぞれのライセンスに従います。
