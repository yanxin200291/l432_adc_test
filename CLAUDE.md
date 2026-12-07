# l432_adc_test：給 Claude Code 的專案說明

請全程用繁體中文回答。

## 這是什麼

X1nye 的碩士研究：立方衛星電力次系統（EPS）的測試平台（HIL／EGSE）。受測物是 EPS_V1。
這個 repo 是平台的量測韌體：NUCLEO-L432KC，8 路 ADC（6 路負載電流 R3、太陽能輸入電壓、COMM 輸出電壓）＋VREFINT，
TIM6 每 1 ms 觸發、16 倍過取樣、DMA，每 100 ms 經 USART2 輸出碼值總和；Flash Page 127 存感測電阻校正值。

## 研究文件：docs/ 是副本

- 研究文件的正本在 claude.ai Project「研究內容」，你讀不到。`docs/` 是由 claude.ai 端自動同步、推到 GitHub 的副本。
- **每個對話開始時做一次**：`git pull --ff-only`，然後讀 `docs/SYNC.md`，記下各份副本的同步時間。之後讀 docs 不必再檢查版本。
- **不要修改 `docs/`**。發現內容有誤或需要更新時告訴使用者，由使用者在 claude.ai 更新後自動同步。
- 和使用者當下說的有衝突時，以使用者說的為準。

| 檔案 | 內容 |
|---|---|
| `docs/HIL_EPS_研究架構與項目.md` | 主文件：研究定位、平台架構、量測（第 7 節）、校正（8.1）、待確認（第 17 節） |
| `docs/L432_ADC_設定筆記.md` | 時脈、ADC、DMA、UART 指令、Flash 校正的設定與原因（第 9 節＝目前版本）；VSCode／CMake 環境（第 12 節） |
| `docs/感測電阻校正_實作步驟.md` | 校正流程、Flash 資料格式（calib_t 版本 2） |
| `docs/HIL_EPS_實驗紀錄.md` | 所有原始實測數據（ADC 五點測試、1 ms 觸發、一輪 552 µs、校正擬合、CALFACT） |

動手改韌體前，先讀 `docs/L432_ADC_設定筆記.md` 第 0 節摘要和相關章節。

## 硬性規則

- `Core/` 裡 CubeMX 產生的檔案：程式只能寫在 `USER CODE BEGIN … END` 區塊內，區塊外會在重新產生時被覆蓋。
- linker script 必須用 `STM32L432KCUX_FLASH.ld`（FLASH 254K，`CALIB` 區 0x0803F800、2K＝Page 127 校正資料）。
  不可改用 CubeMX 產生的 `STM32L432xx_FLASH.ld`（設定在 `cmake/gcc-arm-none-eabi.cmake` 的 `-T`）。
- 自己新增的 `.c` 檔要加進根目錄 `CMakeLists.txt` 的 `target_sources`。
- 不要用文字方式改 `.ioc`；周邊、腳位、時脈要改時，告訴使用者用 CubeMX 改。
- 改到 ADC 取樣時間、過取樣、CALFACT 處理或 `calib_t` 格式時要提醒：校正值會失效，需要重新校正。
- 編譯與燒錄預設由使用者在 VSCode 操作（ST 套件，preset Debug，輸出在 `build/<電腦名稱>/Debug`）。
- 只有使用者要求時才 git commit／push（`docs/` 的同步 commit 由 claude.ai 端產生，不是你）。

## 其他

- 電腦端 Python（`l432_link.py`、`calib_run.py` 等）在 repo 外的 `../calib_files`，不在這個 git 裡。
