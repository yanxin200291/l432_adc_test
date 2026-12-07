> **這是副本，不是正本。**正本是 claude.ai Project「研究內容」的 `claude/L432_ADC_設定筆記.md`。
> - **claude.ai 對話中的 Claude**：不要讀本檔，請改用 Project 文件（project_read）。
> - **本機 Claude Code**：可參考本檔，但內容可能比較舊（同步於 2026-12-05）；與使用者說的衝突時以使用者為準。
> - 請勿在此修改，修改一律在 claude.ai 進行。

# STM32L432 ADC 量測：設定筆記與文件對照

最後更新：2026-12-05。對應「HIL_EPS_研究架構與項目.md」第 7 節（量測）的第一階段。

本筆記只放**設定、原理與文件頁碼**（為什麼這樣設、去哪裡查）。其他內容的位置：

| 內容 | 在哪裡 |
|---|---|
| 實測數據（五點測試、1 ms 觸發、一輪時間、校正結果） | 「claude/HIL_EPS_實驗紀錄.md」§2、§3 |
| 感測電阻校正的操作步驟 | 「claude/感測電阻校正_實作步驟.md」 |
| 結論、進度與待確認 | 主文件第 7 節、8.1、第 17 節 |
| 更新紀錄 | 「claude/HIL_EPS_研究日誌.md」 |

頁碼以專案內上傳的版本為準：

| 代號 | 文件 | 版本 | 專案內檔名 |
|---|---|---|---|
| UM1956 | NUCLEO-32 使用手冊 | Rev 6 | UM1956_NUCLEO-32_使用手冊.pdf |
| DS11451 | STM32L432KC 資料手冊 | Rev 4 | DS11451_STM32L432KC_資料手冊.pdf |
| RM0394 | STM32L4 參考手冊 | Rev 5 | RM0394…Page1-818.pdf（第 1–818 頁）、RM0394…Page819-1628.pdf（第 819–1628 頁） |
| AN2834 | 如何得到最佳 ADC 準確度 | 英文 Rev 10；中文版為舊版次，章節編號不同 | AN2834_…pdf、AN2834_…_中.pdf |
| HAL 原始碼 | ST 提供的驅動程式 | 隨專案產生 | 不在專案文件裡，在 CubeIDE 專案的 `Drivers/STM32L4xx_HAL_Driver/` |
| BE-3 | Keysight E36731A 規格（BE-3 Battery Emulator data sheet） | 3123-1042.EN，2026-10-02 | 不在專案文件裡 |
| Fluke 287/289 | Fluke 287/289 使用手冊 | Rev. 2, 3/09 | 不在專案文件裡 |

**AN2834 英文 Rev 10 與中文版的頁碼對照**（中文版 DocID15067 譯自英文 Rev 3，章節編號少 1）：

| 內容 | 英文 Rev 10 | 中文版 |
|---|---|---|
| 偏移誤差 EO 定義 | 第 9 頁 3.1.1 | 第 10 頁 2.1.1 |
| 增益誤差 EG 定義 | 第 11 頁 3.1.2 | 第 12 頁 2.1.2 |
| 積分非線性（550 µV 例） | 第 13 頁 3.1.4 | 第 14–15 頁 2.1.4 |
| 偏移、增益可由自我校正或韌體補償；非線性難校正 | 第 20 頁 4.1 | 第 22 頁 3.1 |

各份文件的分工：

- UM1956：板子。板上標示對應晶片哪支腳、銲錫橋、ST-LINK 接線。
- DS11451：晶片的規格數字。腳位功能、時脈準確度、ADC 特性與誤差。
- RM0394：周邊的運作原理。為什麼這樣設。
- AN2834：ADC 誤差來源與外部電路做法。
- HAL 原始碼：`HAL_…` 函式實際做什麼。每個 `.c` 檔開頭有一段「How to use this driver」說明。

---

## 0. 目前設定摘要

| 項目 | 設定 | 詳見 |
|---|---|---|
| 系統時脈 | MSI 4 MHz（LSE 校正）→ PLL 80 MHz | 第 1 節 |
| ADC 時脈 | SYSCLK 80 MHz，非同步 ÷1 | 第 2 節 |
| 通道 | 8 路外部（A0–A5、D3、D6）＋ VREFINT | 第 3 節 |
| 觸發 | TIM6 每 1 ms 硬體觸發一輪 | 第 9 節 |
| 取樣時間 | 外部 8 路 247.5 cycles；VREFINT 640.5 cycles | 第 4、9 節 |
| 過取樣 | 16 倍、右移 2 → 14 位元 | 第 9 節 |
| 資料搬移 | DMA1 Channel 1 循環模式；每 100 ms 輸出 n 輪碼值總和 | 第 9 節 |
| VDDA 修正 | 每輪量 VREFINT，配合 VREFINT_CAL 換算 | 第 5 節 |
| 校正值 | Page 127（Flash）＋電腦端檔案；開機寫回 CALFACT（版本 2） | 第 9.2 節 |
| 輪詢版 | Git 標籤 `polling-v1`，程式說明見第 7 節 | 第 7 節 |
| 開發環境 | VSCode＋CMake（CubeMX 仍獨立）；linker 沿用 `STM32L432KCUX_FLASH.ld` | 第 12 節 |

---

## 1. 時脈

### 設定

- HSE 關閉；LSE 用板上 32.768 kHz 晶體。
- MSI 選第 6 檔（4 MHz，也是重置後的預設值），開啟 PLL 模式由 LSE 自動校正。
- 主 PLL：4 MHz ÷1 ×40 ÷2 ＝ 80 MHz，作為系統時脈。
- 程式碼對應：`MSIClockRange = RCC_MSIRANGE_6`、`PLLM = 1`、`PLLN = 40`、`PLLR = RCC_PLLR_DIV2`、`HAL_RCCEx_EnableMSIPLLMode()`。

### 為什麼選 MSI

| 時脈源 | 準確度 | 這塊板子的狀況 |
|---|---|---|
| HSE（外部） | 取決於外部來源 | 出廠沒有接（SB17 斷開）；要用得改銲錫橋，並佔用 PA0 |
| HSI16（內建 16 MHz） | 出廠 15.88–16.08 MHz；0–85 °C 再漂 ±1 % | 可用，但沒有自動校正 |
| MSI（內建，4 MHz 檔） | 單獨用：出廠 3.948–4.052 MHz，0–85 °C 再漂 −3.5 %～+3 % | 板上有 32.768 kHz 晶體，PLL 模式校正後優於 ±0.25 % |

- PLL 輸入必須在 4–16 MHz，MSI 的 4 MHz 檔符合。
- PA0 在 CubeMX 開新專案時被標成時脈輸入，這是軟體的預設值；實際板子的 SB17 是斷開的。關 HSE 是為了在 CubeMX 裡把 PA0 釋放成 ADC 腳。
- 實測 TIM6 每輪 1.0006 ms（+0.06 %），在 ±0.25 % 內（實驗紀錄 §2.7）。

### 為什麼是 80 MHz

- 和量測準確度無關。這是留運算餘裕的選擇：之後要加兩顆 DAC 的 I2C、DS18B20、提高取樣率。
- 目前的工作量用 16 MHz 也夠。代價只有耗電，而板子由 USB 供電。

### 時脈範圍要不要自己檢查

- 老師（11/19）：CubeMX 會依參數算出各段頻率，超出範圍會提示不行，所以用 CubeMX 時不必逐項自己檢查；自己寫暫存器、沒有工具幫忙算時才需要。〔教〕
- 例外：PLLSAI1 VCO 64 MHz，CubeMX 沒有警告，因為它依 RM0394 的下限 64 MHz；DS11451 表 49 寫 96 MHz。這種兩份文件不一致的情況，CubeMX 不會發現。

### 時脈誤差對量測的影響

- 不影響電壓讀值（那由 VDDA 與 VREFINT 決定）。
- 影響取樣間隔，也就是能量積分的時間軸，以及 UART 鮑率。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| UM1956 | 20 | 7.8 OSC clock、表 6：STM32L 系列預設是 LSE，SB17 斷開 |
| DS11451 | 30–31 | 3.11 Clocks and startup：四種時脈源概述；MSI 經 LSE 校正優於 ±0.25 % |
| DS11451 | 95 | 表 45 HSI16 特性 |
| DS11451 | 97–99 | 表 46 MSI 特性（各檔頻率、PLL 模式、溫度漂移） |
| DS11451 | 102 | 表 49 PLL 特性：輸入 4–16 MHz、輸出最高 80 MHz |
| RM0394 | 187 | 6.2.3 MSI clock：12 個檔位、4 MHz 為預設、用 LSE 自動校正（PLL-mode） |
| RM0394 | 188–189 | 6.2.5 PLL、6.2.6 LSE clock |
| RM0394 | 186 起 | 6.2 Clocks 開頭的 Clock tree 圖，可和 CubeMX 的時脈圖對照 |

---

## 2. ADC 時脈

### 設定

- 來源：系統時脈 SYSCLK ＝ 80 MHz（CubeMX 時脈圖下方 ADC Clock Mux 選 SYSCLK）；非同步模式，預除頻 ÷1。
- 程式碼：`stm32l4xx_hal_msp.c` 的 `HAL_ADC_MspInit`，`PeriphClkInit.AdcClockSelection = RCC_ADCCLKSOURCE_SYSCLK;`。

### 為什麼不用 PLLSAI1

- CubeMX 最初自動解出 PLLSAI1（4 MHz ×16 ÷2）＝ 32 MHz，其 VCO ＝ 64 MHz，低於 DS11451 第 102 頁表 49 的 VCO 下限 96 MHz（2026-11-17 改掉）。
- 改用系統時脈：不用另開一組 PLL，80 MHz 剛好是 ADC 時脈上限，主 PLL 的 VCO 160 MHz 在 96–344 MHz 內。
- CubeMX 時脈圖上 PLLSAI1 那塊仍會顯示 32 MHz，`.ioc` 也還記著 `VCOSAI1OutputFreq_Value=64000000`；這只是 CubeMX 算出來的值。沒有周邊選用它，程式碼裡就沒有 PLLSAI1 的設定，晶片不會啟動它。
  - 想在板子上確認：讀 `RCC->CR & RCC_CR_PLLSAI1ON`（RM0394 RCC_CR 暫存器 bit 26），0 ＝ 沒開。

### 真正的要求

- ADC 時脈要在允許範圍內：0.14–80 MHz（DS11451 表 63，Range 1）。80 MHz 符合。
- 取樣時間（cycles ÷ ADC 時脈）要夠長，見第 4 節。
- 一次轉換的時間 ＝ 取樣時間 ＋ 12.5 個 ADC 時脈週期：
  - 640.5 cycles：(640.5 ＋ 12.5) ÷ 80 MHz ≈ 8.16 µs。
  - 247.5 cycles：(247.5 ＋ 12.5) ÷ 80 MHz ≈ 3.25 µs。

### 同步與非同步

| | 非同步（目前） | 同步 |
|---|---|---|
| 來源 | PLLSAI1 或系統時脈，ADC 專用 | 系統匯流排時脈 ÷1、÷2 或 ÷4 |
| 本專案可得的頻率 | 系統時脈 80 MHz | 80、40 或 20 MHz |
| 優點 | 頻率不受系統時脈限制 | 計時器觸發到開始轉換的延遲固定 |
| 缺點 | 觸發時刻有不確定性 | 頻率只能是系統時脈的整數分頻 |

- 非同步時，觸發延遲是 1.5–2.5 個 ADC 週期，變動 ±0.5 個週期，80 MHz 下約 ±6 ns。
- 相對 1 ms 的取樣週期不到 0.001 %，可忽略。結論：維持非同步。
- 不要和「計時器觸發」混淆：同步時脈固定的是觸發到開始轉換的延遲（奈秒級），不需要；計時器觸發固定的是每輪取樣的間隔（1 ms），需要（第 9 節）。兩者無關，計時器觸發搭配非同步時脈即可。
- 也不要和 callback 抖動（約 0.78 µs，實驗紀錄 §2.7）混淆：那是軟體中斷被執行的時間在變動；ADC 取樣時刻由 TIM6 硬體觸發，只有這裡的 ±6 ns。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| RM0394 | 383–384 | 16.4.3 ADC clocks：兩種時脈方式的優缺點；圖 40 時脈架構 |
| RM0394 | 191 | 6.2.12 ADC clock：RCC 這邊的說明 |
| RM0394 | 486 | CKMODE 位元說明：同步模式下觸發到轉換沒有抖動 |
| DS11451 | 102 | 表 49：PLL／PLLSAI1 的 VCO 範圍 96–344 MHz |
| DS11451 | 114 | 表 63，fADC：ADC 時脈範圍 0.14–80 MHz |
| DS11451 | 115 | 表 63，tLATR：觸發延遲；tCONV：轉換時間 |

---

## 3. ADC 通道與腳位

### 為什麼是這 8 支

- 這顆 32 腳晶片能當 ADC 輸入的腳共 10 支：PA0–PA7、PB0、PB1。
- PA2 是虛擬序列埠的 TX；PA7 留給 I2C3。剩下剛好 8 支。

### 分配

| 通道 | 晶片腳 | 板上標示 | 快速／慢速 | 之後接什麼 |
|---|---|---|---|---|
| IN5 | PA0 | A0 | 快速 | OBC R3 |
| IN6 | PA1 | A1 | 快速 | COMM R3 |
| IN8 | PA3 | A2 | 慢速 | APRS R3 |
| IN9 | PA4 | A3 | 慢速 | ADCS R3 |
| IN10 | PA5 | A4 | 慢速 | PAYLOAD R3 |
| IN11 | PA6 | A5 | 慢速 | GPS R3 |
| IN15 | PB0 | D3 | 慢速 | 太陽能輸入電壓（100 kΩ／15 kΩ 分壓） |
| IN16 | PB1 | D6 | 慢速 | COMM 輸出電壓（10 kΩ／10 kΩ 分壓） |
| VREFINT | 晶片內部（IN0） | — | — | 修正 VDDA |

- 快速通道只有 PA0、PA1；慢速通道容許的訊號源阻抗較低（第 4 節）。
- 晶片只有一個 ADC，前面有多工器輪流接到各腳；哪支腳對應哪個通道是固定的。
- Single-ended 是量腳位對地的電壓。

### 銲錫橋的限制

- SB16：A5（PA6）接到 PB6（D5）。SB18：A4（PA5）接到 PB7（D4）。出廠為接通（實驗紀錄 §2.2）。
- 所以 D4、D5 不要接任何東西；PB6、PB7 在 CubeMX 保持未設定。
- I2C1 因此不用 PB6／PB7，改用 PA9／PA10。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| UM1956 | 30 | 表 16：NUCLEO-L432KC 的 Arduino Nano 接頭腳位、對應的 ADC 通道；附註說明 A7（PA2）與虛擬序列埠互斥 |
| UM1956 | 21–22 | 7.10 表 8：SB16、SB18 的說明 |
| DS11451 | 52–53 | 表 14 腳位定義：Additional functions 欄的 ADC1_INx |
| DS11451 | 55–56 | 表 15 複用功能：I2C1、I2C3、USART2 在哪些腳 |
| DS11451 | 117 | 表 64 附註：快速通道是 PA0、PA1（另有本封裝沒有的 PC0–PC3） |
| RM0394 | 385 | 16.4.4 ADC1 connectivity：通道與內部訊號的連接圖 |

---

## 4. ADC 參數與取樣時間

### 各參數的意義（以輪詢版為例）

目前的設定見第 9 節；下表是輪詢版（`polling-v1`），用來說明每個選項的意義。

| 設定 | 輪詢版的值 | 原理與用途 |
|---|---|---|
| Resolution | 12 bits | 0 到 VDDA 切成 4096 階，一階約 0.81 mV |
| Data Alignment | Right | 結果直接是 0–4095 |
| Scan Conversion Mode | Enabled | 啟動一次就依序轉完清單上所有通道 |
| Number Of Conversion | 9 | 8 路加 VREFINT |
| Rank 1–9 | IN5、6、8、9、10、11、15、16、VREFINT | 決定輸出時 9 個數字的順序 |
| Continuous Conversion | Disabled | 轉完一輪就停 |
| External Trigger | Software | 由程式呼叫 `HAL_ADC_Start` 啟動 |
| End Of Conversion | Single conversion | 每轉完一個通道通知一次，程式逐個讀 |
| Low Power Auto Wait | Enabled | 上一個結果還沒被讀走前，不轉下一個，避免資料被蓋掉 |
| Sampling Time（Rank 1–9） | 640.5 cycles ÷ 80 MHz ≈ 8.0 µs | 見下方 |
| Oversampling | Disabled | 每次只量一次 |

這些設定在程式碼裡的位置見 7.5 節。

### 取樣時間的原理

- ADC 內部有一顆約 5 pF 的取樣電容。量測時先接到輸入腳充電（取樣），再斷開來量（轉換）。
- 訊號源阻抗越大，充得越慢；取樣時間不夠，讀值會偏低。
- 取樣時間可選 2.5、6.5、12.5、24.5、47.5、92.5、247.5、640.5 個 ADC 週期。

### 取樣時間對應的最大訊號源阻抗

DS11451 表 64 的 cycles 欄是以 80 MHz 為準，ADC 時脈 80 MHz 時可以直接對。

| 設定 | 實際時間 | 快速通道上限 | 慢速通道上限 |
|---|---|---|---|
| 640.5 cycles（目前只有 VREFINT） | 約 8.0 µs | 約 39 kΩ | 約 33 kΩ |
| 247.5 cycles（目前外部 8 路） | 約 3.1 µs | 約 12 kΩ | 約 10 kΩ |

- 「至少 4 µs」只規定 VREFINT（DS11451 表 24）：它的輸出阻抗由晶片決定，ST 直接給固定值。外部 8 路沒有固定下限，依外接訊號源阻抗查表 64。
- 查表 64 的方法：12 bits 那一段 → 自己的 cycles 那一列 → 依快速（PA0、PA1）或慢速通道取上限。
- 外部阻抗的絕對上限是 50 kΩ。
- 各訊號源的等效阻抗：
  - R3（0.1 Ω 或 1 Ω）：可忽略。
  - COMM 電壓分壓 10 kΩ／10 kΩ：約 5 kΩ。
  - 太陽能分壓 100 kΩ／15 kΩ：約 13 kΩ，超過 247.5 cycles 的上限。

### 高阻抗訊號源不能靠並大電容解決

實測 10 kΩ 並 100 nF 時讀值穩定偏低約 1.9 mV，不加電容反而準（實驗紀錄 §2.6）。原因：
- 取樣電容每次接上都要從前一個通道的電壓拉到本通道電壓，從外部電容拿走電荷；每 1 ms 連續 16 次，形成平均電流（3 V 時約 16 × 5 pF × (3.0 − 1.2) V ÷ 1 ms ≈ 0.14 µA），流過訊號源電阻產生壓降（× 10 kΩ ≈ 1.4 mV，實測 1.9 mV 同一數量級）。這個壓降只和電阻有關，換更大的電容也一樣。
- 不加電容時，10 kΩ × 5 pF ＝ 50 ns，247.5 cycles（3.1 µs）約 60 倍時間常數，取樣電容充得滿。
- 誤差大小正比於「本通道電壓 − 前一個通道電壓」。A0 前面是 VREFINT（固定），誤差和 A0 電壓成直線，可由校正修掉；D3 前面是 A5（GPS 電流，會變），誤差會隨另一路改變，校正修不掉。
- 太陽能分壓的可行做法（主文件第 7 節【議】）：D3 取樣時間改回 640.5 cycles、不並大電容（上限約 33 kΩ；一輪多約 16 × 4.9 µs ≈ 79 µs，仍小於 1 ms）；或降低分壓電阻（例如 10 kΩ／1.5 kΩ，等效約 1.3 kΩ）；或加運放緩衝。
- R3 那 6 路不加電容，否則抓不到 eFuse 跳脫這類快速變化；阻抗極低，也不受上述效應影響。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| DS11451 | 114–115 | 表 63 ADC 特性：CADC 5 pF、RAIN 最大 50 kΩ、取樣時間範圍、轉換時間 |
| DS11451 | 116–117 | 表 64 取樣時間對應的最大訊號源阻抗；快速、慢速通道定義 |
| DS11451 | 70 | 表 24，tS_vrefint：讀 VREFINT 的取樣時間至少 4 µs |
| RM0394 | 394 | 16.4.12 取樣時間：原理、可選值、轉換時間算式 |
| RM0394 | 397 | 16.4.16 ADC timing：圖 47 轉換時間 |
| RM0394 | 393 起 | 通道選擇與轉換序列（regular group、SQR 暫存器） |
| RM0394 | 420–421 | 資料溢位（overrun）與不用 DMA 時的讀法 |
| RM0394 | 422–423 | 16.4.28 Auto-delayed conversion：Low Power Auto Wait 的原理 |
| AN2834 | 英文 4.4.3 節；中文第 29 頁 | 取樣時間與訊號源阻抗的公式和算例 |
| AN2834 | 英文 4.2.8 節；中文 3.2.7 節 | 外部電容、訊號源阻抗與訊號頻率的關係 |
| AN2834 | 中文 3.4 節（第 39 頁起） | 高阻抗源量測：切換電容 ADC 的輸入行為 |

---

## 5. VREFINT 與 VDDA 修正

### 三個名詞

| 名稱 | 是什麼 | 會不會變 | 本專案的數值 |
|---|---|---|---|
| VDDA | 類比電源。**ADC 的參考電壓其實是 VREF+**；L432 的 32 腳封裝沒有拉出 VREF+ 腳，晶片內部接到 VDDA，所以這顆的參考電壓 ＝ VDDA ＝ 板上 3.3 V 穩壓器 | 有誤差，會漂 | 電表量到 3.3215 V |
| VREFINT | 晶片內部的固定電壓，典型 1.212 V（範圍 1.182–1.232 V） | 幾乎固定，不隨 VDDA 變；但每顆晶片略有不同 | 約 1.207 V（由下方回推） |
| raw[8] | ADC 去量 VREFINT 得到的碼值 | 隨 VDDA 變 | 約 1490（12 位元）；過取樣後約 5958（14 位元） |

### VREF+ 與 VDDA 的關係

- 老師（11/19）指出：VDDA 本身不是參考電壓，只是在這顆晶片上和 VREF+ 接在一起。〔教〕
- 腳數較多的封裝有獨立的 VREF+ 腳，可以接精密參考電壓晶片或內建的 VREFBUF，讓參考電壓固定，不隨電源漂（AN2834 中文 3.2.5 節：100、144 腳封裝可選參考電壓）。
- L432（32 腳）是特例：沒有 VREF+ 腳，參考電壓跟著 VDDA 漂，所以才需要用 VREFINT 回推。
- 講法：「ADC 的參考電壓是 VREF+，L432 在晶片內部把它接到 VDDA。」

### 為什麼要量 VREFINT

- ADC 輸出的碼值是「輸入電壓佔 VDDA 的比例」。不知道 VDDA 實際多少，就換不成電壓。
- 做法是反過來用：拿 ADC 去量一個已知的固定電壓（VREFINT），從量到的比例回推 VDDA。
- VDDA 變高，VREFINT 佔的比例變小，raw[8] 變小；VDDA 變低，raw[8] 變大。
- 實例：11/21 五點重測時 VDDA 從 3317 變到 3315 mV，VREFINT 碼值同時從 5957.7 變成 5960.6；換算有用 VREFINT 修正，VDDA 漂 2 mV 不會變成讀值誤差。

### VREFINT_CAL 是什麼

- 每顆晶片的 VREFINT 不同（約 ±2 %）。只用典型值 1.212 V 去算，結果會偏。
- ST 出廠時用精密電源供應 VDDA ＝ 3.0 V（±10 mV）、30 °C，讓晶片的 ADC 量自己的 VREFINT，把得到的**碼值**存在位址 0x1FFF75AA。這個碼值就是 VREFINT_CAL。
- 晶片裡存的是碼值，不是電壓。3.0 V 和 VREFINT_CAL 永遠一起出現，合起來代表「這顆晶片的 VREFINT 實際是幾伏特」：
  - `VREFINT = 3.0 V × VREFINT_CAL ÷ 4095`
- 3.0 V 是工廠量測時的已知條件，和板子現在的 VDDA 無關。VDDA 的浮動全部反映在 raw[8] 上。
- 「校正」的對象是 VREFINT 的個體差異，不是 VDDA。
- 本顆晶片的 VREFINT_CAL ＝ 1647 → VREFINT ≈ 3.0 × 1647 ÷ 4095 ≈ 1.207 V。

### 算式

工廠那次和現在這次，量的是同一個 VREFINT，只是 VDDA 不同：

| | VDDA | 量到的碼值 |
|---|---|---|
| 工廠 | 3.0 V（已知） | VREFINT_CAL（1647） |
| 現在 | 未知 | raw[8]（約 1490） |

- 兩步算法：
  - `VDDA = 3.0 V × VREFINT_CAL ÷ raw[8]`　→　3000 × 1647 ÷ 1490 ≈ 3316 mV
  - `電壓 = raw[i] × VDDA ÷ 4095`
- 合併成一步（VDDA 被消掉，數學上相同）：
  - `電壓 = 3.0 V × VREFINT_CAL × raw[i] ÷ (raw[8] × 4095)`
- 兩種都用：
  - 韌體輸出原始碼值和 VDDA。VDDA 可以拿電表量 3V3 腳來對照，也能監看電源有沒有漂。
  - 電腦端換算電壓時用合併的式子，避免 VDDA 取整數 mV 的捨入（最多約 0.015 %）。
- DMA 版輸出的是 n 輪的碼值總和 s_i、s8。合併式直接代入總和即可：`電壓 = 3.0 V × VREFINT_CAL × s_i ÷ (s8 × 4095)`。s_i 和 s8 是同樣 n 輪的總和，n 消掉；過取樣的 ×4 也消掉，所以和 12 位元版是同一條式子。

### 除以 4095 還是 4096

- 碼值範圍是 **0 到 4095**，共 **4096 個值**（2¹²）。「把 0 到 VREF+ 切成 4096 格」和「碼值 0 到 4095」說的是同一件事。
- 兩種寫法的出處：

| 文件 | 寫法 | 用途 |
|---|---|---|
| RM0394 第 454 頁（16.4.34） | V ＝ VREF+ × ADC_DATA ÷ FULL_SCALE，FULL_SCALE ＝ 2¹² − 1 ＝ **4095** | 碼值換成電壓 |
| AN2834 英文第 3 章（第 9 頁） | 1 LSB ＝ VREF+ ÷ 2ᴺ ＝ VREF+ ÷ **4096** | 定義 1 LSB 的大小、誤差分析 |
| HAL／LL | `__LL_ADC_CALC_DATA_TO_VOLTAGE` 用 `__LL_ADC_DIGITAL_SCALE` ＝ 0xFFF ＝ 4095 | 程式庫實作 |

- 除以 4095：讓最大碼值 4095 剛好對應 VREF+。除以 4096：每格寬 VREF+ ÷ 4096，最大碼值對應 VREF+ − 1 LSB。
- 差別 4096 ÷ 4095 ≈ 0.024 %，是固定的增益差。3 V 點：÷4095 得 2998.5 mV（差 −4.5 mV、−5.6 LSB）；÷4096 得 2997.7 mV（差 −5.3 mV、−6.5 LSB），仍在表 67 ET 最大 7.5 LSB 內。
- 只影響碼值換電壓那一步；VDDA ＝ 3.0 × VREFINT_CAL ÷ raw[8] 是碼值相除，與 4095／4096 無關。
- 決定：照 RM0394 用 4095。老師（11/19）認為應除 4096，要求查證，以上為回覆內容。〔教〕
- 感測電阻校正的多點擬合會把這個固定增益差，連同 ADC 增益誤差、電阻誤差一起併入擬合出的 R，換算時不再需要區分（第 9.2 節）。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| RM0394 | 453–454 | 16.4.34 Monitoring the internal voltage reference；「Calculating the actual VREF+ voltage using the internal reference voltage」；其後一段是合併成一步的公式 |
| DS11451 | 36 | 3.15.2 VREFINT 說明；表 8 校正值的量測條件（30 °C、3.0 V）與位址 |
| DS11451 | 70–71 | 表 24 VREFINT 規格：電壓範圍、最短取樣時間、溫度係數；圖 11 隨溫度的變化 |
| DS11451 | 第 4 章 Pinouts | UFQFPN32 的 VREF+ 標示（待確認，主文件第 17 節） |
| UM1956 | 21 | 表 8，SB10：VREF+ 接到 VDD |
| AN2834 | 英文 3.2.1 節 | 參考電壓雜訊對讀值的影響 |

---

## 6. USART2、I2C、其他

### USART2

- 設定：Asynchronous、115200、8N1；PA2（TX）、PA15（RX）。
- 這兩支腳在板上接到 ST-LINK，再經 USB 變成電腦上的 COM 埠。所以 PA2 不能當 ADC。
- NVIC 開啟 USART2 global interrupt：用中斷一次收 1 byte，接收電腦送來的指令（第 9 節）。
- **序列埠積壓**：電腦一段時間沒讀（例如等人輸入電表值），板子每 0.1 s 送出的資料會卡在 ST-LINK 虛擬序列埠或驅動程式裡；`reset_input_buffer()` 只清電腦端，之後約 1.5–2 s 的舊資料會一口氣湧進來，被當成新量測。`l432_link.py` 量測前先丟掉「間隔 < 60 ms 連續湧入」的行，連續兩行間隔 ≥ 60 ms 才開始收（驗證見實驗紀錄 §3.2）。

### I2C1（PA9／PA10）、I2C3（PA7／PB4）

- 設定：標準模式 100 kHz。目前只是先佔好腳位，程式還沒用到。
- 用途：之後接兩顆 MCP4728（主文件 6.1）。
- I2C 兩條線要外接上拉電阻到 3.3 V（常用 4.7 kΩ）。

### 其他

- PA13、PA14：SWD，ST-LINK 燒錄與除錯用，不能挪用。
- PB3（D13，板上綠色 LED LD3）：ADC 時序指示。TIM6 更新中斷拉高（`GPIOB->BSRR`）、ADC callback 最後一行拉低（`GPIOB->BRR`）→ 1 kHz 脈波，週期＝觸發間隔、高的寬度＝一輪所需時間。LD3 持續半亮代表 ADC／DMA 正常在跑。
  - CubeMX 中 PB3 顯示「under BSP control」（建立專案時選了 NUCLEO 板，LD3 交給 BSP 管理），不能在晶片圖上改。改在 `USER CODE BEGIN 2` 以 `HAL_GPIO_Init` 直接設成推挽輸出。
  - CubeMX 產生的 `BSP_LED_Init(LED_GREEN)` 在 USER CODE 2 之後也會初始化 PB3 一次，之後由 TIM6 中斷接手，不影響。
  - PB3 也是 SWO 腳：SWD 燒錄不受影響；之後若要在 CubeIDE 用 SWV（SWO 輸出），要移除這段。
- 預定之後使用：PA8／D9（兩顆 MCP4728 的 LDAC）、PA11／D10（負載急停）。
- 備用：PA12／D2、PB5／D11（例如 DS18B20）。
- PC14、PC15（D7、D8）接 32.768 kHz 晶體，不接東西。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| UM1956 | 21 | 7.9 USART virtual communication、表 7：SB2、SB3 |
| UM1956 | 30 | 表 16：D13 ＝ PB3 |
| DS11451 | 55–56 | 表 15：USART2、I2C1、I2C3 的腳位 |
| RM0394 | 267–268、275、279 | GPIO BSRR／BRR（單次寫入的原子操作） |
| RM0394 | 用書籤找 | USART 章、I2C 章：用到時再查 |

---

## 7. 韌體程式碼（輪詢版 main.c）

專案：`l432_adc_test`，檔案 `Core/Src/main.c`。本節記錄的是輪詢版（Git 標籤 `polling-v1`），用來說明 CubeMX 產生的程式與設定的對應；目前使用的計時器觸發＋DMA 版見第 9 節。行號以 2026-11-16 的版本為準；CubeMX 重新產生程式碼後行號會變，請以函式名稱和 `USER CODE` 區塊名稱為準。

### 7.1 檔案結構

| 行號 | 內容 | 來源 | 重要性 |
|---|---|---|---|
| 24 | `#include <stdio.h>` | 自己寫 | 一定要懂 |
| 43–48 | `hadc1`、`hi2c1`、`hi2c3`、`huart2`：各周邊的控制代碼 | CubeMX | 知道是什麼 |
| 51–52 | `N_CH`、`raw[]` | 自己寫 | 一定要懂 |
| 76–139 | `main()` | 混合 | 一定要懂 |
| 86–104 | 初始化順序：HAL → 時脈 → GPIO → ADC → I2C1 → I2C3 → USART2 | CubeMX | 要能對回設定 |
| 106 | ADC 自我校正 | 自己寫 | 一定要懂 |
| 120–136 | 主迴圈 | 自己寫 | 一定要懂 |
| 145–199 | `SystemClock_Config` | CubeMX | 要能對回設定 |
| 206–330 | `MX_ADC1_Init` | CubeMX | 要能對回設定 |
| 337–426 | `MX_I2C1_Init`、`MX_I2C3_Init` | CubeMX | 知道是什麼 |
| 433–461 | `MX_USART2_UART_Init` | CubeMX | 知道是什麼 |
| 468–482 | `MX_GPIO_Init`：開啟 GPIO 的時脈 | CubeMX | 知道是什麼 |
| 492–501 | `Error_Handler`：初始化失敗就停在這裡 | CubeMX | 知道是什麼 |

規則：

- 只能在 `USER CODE BEGIN` 和 `USER CODE END` 之間寫程式；區塊外的內容在重新產生時會被覆蓋。
- 腳位設定不在這個檔，在 `stm32l4xx_hal_msp.c`（哪支腳設成類比輸入、哪支給 I2C）。
- 中斷處理在 `stm32l4xx_it.c`。
- `while (1)` 的右大括號在 `USER CODE BEGIN 3` 與 `END 3` 之間；換掉區塊內容時要保留它，否則 `main()` 不會結束，後面所有函式都會出現「invalid storage class」錯誤。callback 函式要貼在檔案靠下方的 `USER CODE BEGIN 4`，不能放在 `main()` 裡。

**要看的文件**

| 文件 | 位置 | 內容 |
|---|---|---|
| HAL 原始碼 | `Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal.c` 開頭註解 | HAL 的整體架構、`HAL_Init`、`HAL_Delay`、`HAL_GetTick` |
| HAL 原始碼 | `Core/Src/stm32l4xx_hal_msp.c` | 對照第 3、6 節的腳位分配 |

### 7.2 自己寫的部分

```c
/* USER CODE BEGIN Includes */
#include <stdio.h>

/* USER CODE BEGIN PV */
#define N_CH 9
uint16_t raw[N_CH];

/* USER CODE BEGIN 2 */
HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED);

/* USER CODE BEGIN 3 */
HAL_ADC_Start(&hadc1);
for (int i = 0; i < N_CH; i++) {
  HAL_ADC_PollForConversion(&hadc1, 10);
  raw[i] = HAL_ADC_GetValue(&hadc1);
}
HAL_ADC_Stop(&hadc1);

uint32_t vdda = __HAL_ADC_CALC_VREFANALOG_VOLTAGE(raw[8], ADC_RESOLUTION_12B); // mV

char buf[160];
int n = snprintf(buf, sizeof buf, "%lu", HAL_GetTick());
for (int i = 0; i < 8; i++)
  n += snprintf(buf + n, sizeof buf - n, ",%u", raw[i]);
n += snprintf(buf + n, sizeof buf - n, ",%u,%lu\r\n", raw[8], vdda);
HAL_UART_Transmit(&huart2, (uint8_t *)buf, n, 100);

HAL_Delay(100);
```

| 行號 | 程式 | 做什麼 |
|---|---|---|
| 106 | `HAL_ADCEx_Calibration_Start` | ADC 自我校正，開機做一次。資料手冊的準確度數字是在校正後量的 |
| 120 | `HAL_ADC_Start` | 啟動一輪掃描 |
| 121–124 | `for` 迴圈 | 重複 9 次：等一個通道轉完（最多等 10 ms），把碼值存進 `raw[i]` |
| 125 | `HAL_ADC_Stop` | 這一輪結束 |
| 127 | `__HAL_ADC_CALC_VREFANALOG_VOLTAGE` | 用 `raw[8]` 回推 VDDA（mV），見 7.4 |
| 129–133 | `snprintf` 三段 | 組成一行逗號分隔的文字；`n` 是目前的字串長度 |
| 134 | `HAL_UART_Transmit` | 從 USART2 送出，最多等 100 ms |
| 136 | `HAL_Delay(100)` | 等 100 ms 再做下一輪 |

**要看的文件**

| 文件 | 頁或位置 | 內容 |
|---|---|---|
| RM0394 | 389–390 | ADC 校正：圖 43、圖 44（對應第 106 行） |
| DS11451 | 114 | 表 63 上方的說明：建議每次上電後做一次校正；tCAL 校正時間 |
| DS11451 | 119–124 | 表 65–68 附註：準確度數值是在內部校正後量的 |
| RM0394 | 396 | 啟動轉換（ADSTART）的說明（對應第 120 行） |
| RM0394 | 420 | Managing a sequence of conversions without using the DMA：用 EOC 旗標逐個讀（對應第 121–124 行） |
| RM0394 | 422–423 | 16.4.28 Auto-delayed conversion：輪詢時為什麼不會漏資料 |
| HAL 原始碼 | `stm32l4xx_hal_adc.c` 開頭註解 | `HAL_ADC_Start`、`PollForConversion`、`GetValue`、`Stop` 的用法 |
| HAL 原始碼 | `stm32l4xx_hal_adc_ex.c` | `HAL_ADCEx_Calibration_Start` |
| HAL 原始碼 | `stm32l4xx_hal_uart.c` 開頭註解 | `HAL_UART_Transmit` |

### 7.3 資料的順序與輸出格式

`raw[]` 的順序就是 CubeMX 裡 Rank 1–9 的順序。存的是 0–4095 的碼值，不是電壓。

| `raw[]` | 腳位 | 板上標示 | 輸出的第幾個數字 |
|---|---|---|---|
| — | — | — | 1：時間（ms，開機起算） |
| `raw[0]` | PA0 | A0 | 2 |
| `raw[1]` | PA1 | A1 | 3 |
| `raw[2]` | PA3 | A2 | 4 |
| `raw[3]` | PA4 | A3 | 5 |
| `raw[4]` | PA5 | A4 | 6 |
| `raw[5]` | PA6 | A5 | 7 |
| `raw[6]` | PB0 | D3 | 8 |
| `raw[7]` | PB1 | D6 | 9 |
| `raw[8]` | VREFINT | — | 10 |
| — | — | — | 11：VDDA（mV） |

- 每行 11 個數字，逗號分隔，結尾是換行。
- 每行間隔約 105 ms：`HAL_Delay(100)` 100 ms ＋ UART 傳送約 5 ms（一行約 55 個字元、115200 baud）＋ ADC 轉換 9 × 8.16 µs ≈ 73 µs。
- 這個版本的限制：每 105 ms 只取一個瞬間值，間隔不固定，讀值會跳。第 9 節的計時器觸發版改掉了這點。

**要看的文件**

| 文件 | 頁 | 內容 |
|---|---|---|
| RM0394 | 393 起 | 轉換序列：Rank 的順序如何決定 |
| RM0394 | 394、397 | 轉換時間算式（取樣時間 ＋ 12.5 個週期） |
| UM1956 | 21 | 7.9：USART2 經 ST-LINK 變成虛擬序列埠 |

### 7.4 第 127 行：VDDA 的計算

- `__HAL_ADC_CALC_VREFANALOG_VOLTAGE(raw[8], ADC_RESOLUTION_12B)` 是一個巨集，展開後大致是：
  - `vdda = 3000 * (*VREFINT_CAL_ADDR) / raw[8];`
- 三個部分：

| 程式 | 意義 |
|---|---|
| `3000` | 工廠量測時的 3.0 V，單位 mV；HAL 裡的名稱是 `VREFINT_CAL_VREF` |
| `*VREFINT_CAL_ADDR` | 從位址 0x1FFF75AA 讀出校正值 VREFINT_CAL |
| `raw[8]` | 這一輪量到的 VREFINT 碼值 |

- VREFINT_CAL 這幾個字在 main.c 裡看不到，因為藏在巨集裡。在 CubeIDE 把游標放在巨集名稱上按 F3，可以跳到定義。
- 原理見第 5 節。
- 想直接看這顆晶片的校正值：DMA 版送 `INFO?` 指令即可讀回 VREFINT_CAL（第 9 節）。

**要看的文件**

| 文件 | 頁或位置 | 內容 |
|---|---|---|
| RM0394 | 453–454 | VDDA 公式 |
| DS11451 | 36 | 表 8：校正值的條件與位址 |
| DS11451 | 70 | 表 24：VREFINT 電壓範圍 |
| HAL 原始碼 | `Drivers/STM32L4xx_HAL_Driver/Inc/stm32l4xx_hal_adc.h` | `__HAL_ADC_CALC_VREFANALOG_VOLTAGE` 的定義 |
| HAL 原始碼 | `Drivers/STM32L4xx_HAL_Driver/Inc/stm32l4xx_ll_adc.h` | `VREFINT_CAL_ADDR`、`VREFINT_CAL_VREF`、`__LL_ADC_CALC_VREFANALOG_VOLTAGE` |

### 7.5 CubeMX 產生的部分與設定的對應

CubeMX 上的每個選項都會變成程式裡的一行。改設定後重新產生，這些行會跟著變。

**`SystemClock_Config`（第 145–199 行）**

| 行號 | 程式 | 對應的設定 |
|---|---|---|
| 152 | `PWR_REGULATOR_VOLTAGE_SCALE1` | 電壓調節 Range 1，才能跑到 80 MHz。Range 1／2 是整顆晶片主穩壓器的模式（核心電壓 1.2 V／1.0 V），限制系統時脈（80／26 MHz）和 Flash 存取；ADC 時脈上限另外看 DS11451 表 63 的 fADC，同樣分 Range 1／2 |
| 165–167 | `LSEState = RCC_LSE_ON`、`MSIState = RCC_MSI_ON` | 開啟 LSE 和 MSI |
| 169 | `MSIClockRange = RCC_MSIRANGE_6` | MSI 4 MHz |
| 171 | `PLLSource = RCC_PLLSOURCE_MSI` | PLL 來源選 MSI |
| 172、173、176 | `PLLM = 1`、`PLLN = 40`、`PLLR = RCC_PLLR_DIV2` | ÷1、×40、÷2 ＝ 80 MHz |
| 186 | `SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK` | 系統時脈選 PLL |
| 191 | `FLASH_LATENCY_4` | 80 MHz 下讀取 Flash 需要的等待週期 |
| 198 | `HAL_RCCEx_EnableMSIPLLMode()` | MSI 由 LSE 自動校正 |

ADC 的時脈來源不在這個函式裡，在 `stm32l4xx_hal_msp.c` 的 `HAL_ADC_MspInit`：`AdcClockSelection = RCC_ADCCLKSOURCE_SYSCLK`。

**`MX_ADC1_Init`（第 206–330 行，輪詢版）**

| 行號 | 程式 | 對應的 CubeMX 選項 |
|---|---|---|
| 222 | `ClockPrescaler = ADC_CLOCK_ASYNC_DIV1` | 非同步時脈、÷1 |
| 223 | `Resolution = ADC_RESOLUTION_12B` | Resolution |
| 224 | `DataAlign = ADC_DATAALIGN_RIGHT` | Data Alignment |
| 225 | `ScanConvMode = ADC_SCAN_ENABLE` | Scan Conversion Mode |
| 226 | `EOCSelection = ADC_EOC_SINGLE_CONV` | End Of Conversion Selection |
| 227 | `LowPowerAutoWait = ENABLE` | Low Power Auto Wait |
| 228 | `ContinuousConvMode = DISABLE` | Continuous Conversion Mode |
| 229 | `NbrOfConversion = 9` | Number Of Conversion |
| 231 | `ExternalTrigConv = ADC_SOFTWARE_START` | External Trigger：軟體啟動 |
| 233 | `DMAContinuousRequests = DISABLE` | DMA Continuous Requests |
| 234 | `Overrun = ADC_OVR_DATA_PRESERVED` | Overrun behaviour |
| 235 | `OversamplingMode = DISABLE` | Oversampling |
| 243–248 | `Channel = ADC_CHANNEL_5`、`Rank = ADC_REGULAR_RANK_1`、`SamplingTime = ADC_SAMPLETIME_640CYCLES_5` | Rank 1：通道與取樣時間 |
| 256–315 | 通道 6、8、9、10、11、15、16 | Rank 2–8；沒有再設 `SamplingTime`，沿用 Rank 1 |
| 319–321 | `ADC_CHANNEL_VREFINT` | Rank 9 |

DMA 版變動的行：227、231、233、234、235、245、321，另外多出 `MX_DMA_Init` 和 `MX_TIM6_Init`（第 9 節）。

**其他**

| 行號 | 程式 | 說明 |
|---|---|---|
| 348、396 | `Timing = 0x10D19CE4` | I2C 時序值，由 CubeMX 依 80 MHz 和 100 kHz 算出 |
| 444–448 | `BaudRate = 115200`、8 位元、1 停止位元、無同位 | USART2 |

**要看的文件**

| 文件 | 頁 | 內容 |
|---|---|---|
| RM0394 | 186–191 | 6.2 各時脈源；第 190 頁表 31：Range 1 才能到 80 MHz |
| RM0394 | 83 | 3.3.3 表 9：等待週期與頻率的對照（80 MHz、Range 1 → 4 WS） |
| DS11451 | 102 | 表 49：PLL 各段的頻率限制 |
| RM0394 | 465–467 | ADC_CFGR 暫存器：AUTDLY、CONT、DISCEN 等位元，對照第 225–234 行 |
| RM0394 | 394 | 16.4.12：取樣時間的可選值，對照第 245、321 行 |
| RM0394 | 383–384 | 16.4.3：非同步時脈，對照第 222 行 |

### 7.6 操作注意事項

- 燒錄用「專案上按右鍵 → Run As → STM32 C/C++ Application」。用 Debug（蟲子圖示）啟動時，程式會停在 `main()` 開頭，要按 F8 才會跑。
- Run As 燒錄完成後，程式不一定會自己開始跑（PuTTY 沒有輸出、指令沒有回應）：**燒完按板子上的黑色 RESET 鈕（B1）**，再開 PuTTY 或 Python。
- 在新的工作區打開專案時，工具列的 Run 按鈕會出現「The selection cannot be launched, and there are no recent launches」：工作區還沒有執行紀錄。改在 Project Explorer 的 `l432_adc_test.launch` 上按右鍵 → Run As → 選 `l432_adc_test`，執行一次之後 Run 按鈕就能用。
- 燒錄前確認 Console 沒有還在跑的舊程序（紅色方塊是灰的）。卡在「Waiting for debugger connection」時按紅色方塊結束，再按板上的 RESET。
- 板上的紅燈是正常的：LD1 是 ST-LINK 連線，LD2 是電源。LD3（綠）是使用者 LED，DMA 版持續半亮。
- 雙擊 `.ioc` 若開成純文字，改用右鍵 → Open With → STM32CubeMX；不要在文字模式改 `.ioc`。
- 序列埠：PuTTY、Serial、COM4、115200。PuTTY 和 Python 不能同時開同一個 COM 埠。
- 專案資料夾不要在建立後搬動；搬動後 CubeIDE 會顯示「Resource … does not exist」，要從清單移除再重新匯入。
  - 專案目前在 `E:\l432_all_project\20261114_l432_adc\l432_adc_test`。重新匯入時 CubeIDE 會問「Project exists… remove it and import the new version?」：移除舊連結時**不要勾**「Delete project contents on disk」；匯入用 File → Import → Existing Projects into Workspace，不勾「Copy projects into workspace」。重新匯入前就開著的編輯器分頁（main.c、.ld）會指向不存在的資源：關掉分頁，從 Project Explorer 重新打開。
- 專案放本機並用 Git 管理，不放雲端同步資料夾；`.gitignore` 加上 `Debug/`、`Release/`，保留 `.ioc`。
- Git：專案在外接硬碟（exFAT）時，Git 會出現「detected dubious ownership」，執行 `git config --global --add safe.directory <路徑>` 加入信任清單（換路徑後要對新路徑再執行一次）。Git 根目錄就是 `l432_adc_test`；`calib_files`（Python）在外面，不在這個 Git 裡。提交時用 `git add -A`（`commit -a` 不會收進新檔）。換電腦改用 GitHub 同步（第 12.5 節）。
- 程式沒反應時，用除錯模式跑幾秒再暫停，看是不是停在 `Error_Handler`。

---

## 8. 量測結果

數據都在「claude/HIL_EPS_實驗紀錄.md」：

| 內容 | 實驗紀錄 |
|---|---|
| 第一次輸出、VDDA 對照、腳位對應 | §2.1、§2.2 |
| 五點電壓測試（輪詢版 11/14、11/17；DMA 版 11/21） | §2.3、§2.5 |
| 10 kΩ 加不加 100 nF | §2.6 |
| 1 ms 觸發驗證、一輪所需時間 | §2.7、§2.8 |
| 感測電阻校正（擬合、CALFACT、驗證點、保存、回讀重算） | §3 |

對照規格時用的文件：

| 文件 | 頁 | 內容 |
|---|---|---|
| DS11451 | 119–124 | 表 65–68 ADC 準確度（偏移、增益、線性度）；本設定（VDDA ＝ VREF+、Range 1、ADC ≤ 80 MHz）對照第 122 頁表 67 |
| DS11451 | 30–31 | MSI 經 LSE 校正優於 ±0.25 %（對照 1.0006 ms） |
| AN2834 | 英文第 3 章 | 誤差種類的定義：偏移、增益、線性度、總誤差 |
| Fluke 289 規格 | 官方產品頁 | DC V 量程 50 mV–1000 V，基本準確度 0.025 %；頻率基本準確度 0.005 %；DC A 基本準確度 0.05 %（最佳檔位） |
| Fluke 287/289 使用手冊 | 71 | DC Current Specifications：50 mA 檔 0.05 % ＋ 10、400 mA 檔 0.15 % ＋ 2、5 A 檔 0.3 % ＋ 10（解析度 0.1 mA） |
| BE-3（E36731A） | 13 | 電源模式回讀準確度：電流 Mid 2 A 檔 0.03 % ＋ 300 µA；程式設定 0.035 % ＋ 1.5 mA |
| RM0394 | 388–391、483 | ADC 自我校正、校正因子寫回、啟用 ADC、ADC_CALFACT |
| RM0394 | 389 | 16.4.8：VREF+ 變化超過 10 % 建議重新校正 |

---

## 9. 計時器觸發＋DMA＋過取樣（目前使用的版本）

### 目的

| 項目 | 做什麼 | 解決的問題 |
|---|---|---|
| 計時器觸發 | TIM6 每 1 ms 啟動一輪掃描 | 取樣間隔固定 |
| DMA | 轉換結果由硬體搬進記憶體 | 主程式空出來，不漏資料 |
| 過取樣 | 每個通道連續量 16 次，由硬體加總 | 雜訊變小，解析度從 12 位元提高到約 14 位元 |

每 100 ms 輸出約 100 輪的結果，每個數字是 1600 次取樣的總和（電腦端再除）。

要先改 CubeMX 並重新產生程式碼，再換程式碼。只貼程式碼會因為 `htim6` 不存在而編譯失敗。

### CubeMX 設定

**時脈**：Clock Configuration 的 APB1 Timer clocks ＝ 80 MHz。

**TIM6**：Activated；Prescaler 79；Counter Period 999（80 MHz ÷ 80 ÷ 1000 ＝ 1 kHz）；auto-reload preload Disable；Trigger Event Selection 選 Update Event。

**ADC1 → DMA Settings**（先做，有些版本沒加 DMA 時 DMA Continuous Requests 是灰色）：Add → ADC1 → DMA1 Channel 1、Peripheral To Memory；Mode 選 Circular；Peripheral 位址不遞增、Memory 遞增；Data Width 都是 Half Word。

**ADC1 → Parameter Settings**

| 項目 | 設定 | 原因 |
|---|---|---|
| Low Power Auto Wait | Disabled | 開著時，延遲期間的硬體觸發會被忽略 |
| DMA Continuous Requests | Enabled | 循環 DMA 一直接收 |
| Overrun behaviour | Overrun data overwritten | 出狀況時不讓 ADC 停下來 |
| External Trigger Conversion Source | Timer 6 Trigger Out event | |
| External Trigger Conversion Edge | Rising edge | |
| Oversampling | Enabled；Ratio 16x；Right Shift 2 bit | 16 次加總 ÷ 4 → 14 位元，滿刻度 16380 |
| Regular Oversampling Mode | Continued mode | 沒用 injected 通道，兩種一樣 |
| Triggered Regular Oversampling | Single trigger（一次觸發做完全部過取樣） | |
| Rank 1–8 Sampling Time | 247.5 Cycles | 約 3.1 µs |
| Rank 9（VREFINT）Sampling Time | 640.5 Cycles | 約 8 µs；VREFINT 至少 4 µs，247.5 只有 3.1 µs，不夠 |

- 取樣時間縮短的原因：過取樣 16 次後，若 8 路都維持 640.5 cycles，一輪要 16 × 9 × 8.16 µs ≈ 1.18 ms，超過 1 ms 的觸發週期。外部 8 路改 247.5 cycles 後：16 × (8 × 3.25 ＋ 8.16) µs ≈ 0.55 ms。

**USART2 → NVIC Settings**：勾 USART2 global interrupt（接收指令用）。

**TIM6 → NVIC Settings**：勾 TIM6 global interrupt（只用於 PB3 時序指示；ADC 觸發本身不需要中斷）。

產生程式碼後確認：`main()` 裡 `MX_DMA_Init()` 排在 `MX_ADC1_Init()` 之前；`MX_ADC1_Init` 有 `ADC_EXTERNALTRIG_T6_TRGO`、`OversamplingMode = ENABLE`；`MX_TIM6_Init` 有 `Prescaler = 79`、`Period = 999`、`TIM_TRGO_UPDATE`；`stm32l4xx_it.c` 有 `DMA1_Channel1_IRQHandler`、`USART2_IRQHandler`。

### 程式碼

實際使用的程式：`fw/main_user_code.c`（分段貼進 main.c）、`fw/calib_store.c`／`.h`（版本 2，`calib_v2_20261130.zip`；放 `Core/Src`、`Core/Inc`）。操作步驟見「claude/感測電阻校正_實作步驟.md」。設計重點：

| 項目 | 做法 | 原因 |
|---|---|---|
| 輸出 | 碼值**總和** s 與 n，電腦端再除 | 1600 筆平均可分辨到碼值的小數，整數除法會丟掉 |
| 100 ms 間隔 | 比對 `HAL_GetTick()`，不阻塞 | 等待期間也要能處理指令 |
| UART | 也收：中斷一次 1 byte，遇到換行交給主迴圈；出錯時在 `HAL_UART_ErrorCallback` 重新啟動接收 | 校正值要能寫進板子 |
| Flash 寫入後 | 那一段累加丟掉重算 | 抹除時 CPU 停約 22 ms（RM0394 第 86 頁），中斷會延遲 |
| PB3 | TIM6 觸發時拉高、ADC 處理完拉低 | 量一輪所需時間（實驗紀錄 §2.8） |
| ADC 校正因子 | 自我校正後，Flash 有效就寫回校正時的 CALFACT | 每次開機 CALFACT 可能不同，偏移跟著跳（實驗紀錄 §3.4） |

`USER CODE BEGIN 2`：
```c
  /* PB3（D13，LD3）設成輸出：TIM6 觸發時拉高、ADC 處理完拉低 */
  GPIO_InitTypeDef g = {0};
  __HAL_RCC_GPIOB_CLK_ENABLE();
  g.Pin = GPIO_PIN_3; g.Mode = GPIO_MODE_OUTPUT_PP;
  g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &g);

  HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED);
  calib_init();                                       /* 開機讀 Flash 校正值 */
  calib_apply_calfact();                              /* Flash 有效時寫回校正時的 ADC CALFACT（RM0394 p.390） */
  HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, N_CH);
  HAL_TIM_Base_Start_IT(&htim6);                      /* _IT：開更新中斷給 PB3 用 */
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
  uint32_t t_last = HAL_GetTick();
```

`USER CODE BEGIN 4`（節錄）：
```c
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  for (int i = 0; i < N_CH; i++) acc[i] += adc_buf[i];
  acc_n++;
  GPIOB->BRR = GPIO_PIN_3;          /* 這輪處理完：PB3 拉低 */
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6)
    GPIOB->BSRR = GPIO_PIN_3;       /* TIM6 觸發：PB3 拉高 */
}
```

- TIM6 的同一個更新事件同時送 TRGO 給 ADC、設 UIF 產生中斷（RM0394 第 983–984 頁），所以拉高時刻＝ADC 開始轉換＋進中斷的延遲。
- 主迴圈每 100 ms 關中斷取出累加值並清零，輸出一行；VDDA ＝ 3000 × VREFINT_CAL × 4 × n ÷ s8（過取樣後 VREFINT 是 14 位元，校正值是 12 位元，乘 4 對齊）。

### 輸出格式與指令

- 每行 12 個數字：`時間ms, n, s0…s7, s8(VREFINT), VDDA_mV`。s 是 n 輪的 14 位元碼值總和（每輪過取樣 16 次，滿刻度 16380）。
- n 應該約 100。是 0 或沒輸出，代表觸發或 DMA 沒動（`if (n == 0) continue;` 會跳過不輸出）。
- 換算：`電壓 = 3.0 V × VREFINT_CAL × s_i ÷ (s8 × 4095)`（第 5 節）。Python：`l432_link.py`、`adc_check.py`。
- 指令：

| 指令 | 回覆／作用 |
|---|---|
| `INFO?` | `INFO,<UID 三段>,<VREFINT_CAL>,<Flash 狀態>` |
| `CAL?` | 目前使用的校正值，最後一欄 calfact |
| `CALW,<ch>,<g>,<o>` | 寫入一路 gain、offset（暫存 RAM） |
| `CALT,<unix秒>` | 校正時間 |
| `CALC,<0–127>` | 要和 R、b 一起存的 CALFACT |
| `CALSAVE` | 寫進 Flash |
| `CALERASE` | 抹除 Page 127 |
| `CALF?` | `OK,CALF,<目前 CALFACT_S>,<這次開機自我校正>,<使用中校正值的 calfact>` |

- PuTTY 裡打字預設不顯示（Terminal → Local echo → Force on 可顯示）。

### 時間預算

- 一輪實測 552 µs（佔 1 ms 週期 55 %），callback 讀資料的餘裕約 500 µs（實驗紀錄 §2.8）。
- 增加通道或延長取樣時間都會吃掉這段餘裕（例：D3 改 640.5 cycles 約多 79 µs）；超過 1 ms 就會漏觸發（每行 n < 100）。
- 例外：Flash 抹除時 CPU 停約 22 ms，callback 一定趕不上 → 程式在 `CALSAVE`／`CALERASE` 後丟掉那段累加。

### 要看的文件

| 文件 | 頁 | 內容 |
|---|---|---|
| RM0394 | 399–401 | 16.4.18 外部觸發：表 62 觸發極性；表 64 觸發來源，TIM6_TRGO 是 EXT13 |
| RM0394 | 302–303 | 圖 25、表 45：ADC1 ＝ DMA1 Channel 1（CxS ＝ 0000） |
| RM0394 | 420–421 | Managing conversions using the DMA：單次模式與循環模式 |
| RM0394 | 422–423 | 16.4.28：自動延遲期間硬體觸發會被忽略，所以要關掉 |
| RM0394 | 431–435 | 過取樣：表 71（16 倍、右移 2 位的最大值是 0x3FFC ＝ 16380）、觸發模式、Continued 與 Resumed |
| RM0394 | 469–470 | ADC_CFGR2 暫存器：過取樣各位元（對照 CubeMX 的選項名稱） |
| RM0394 | 974–986 | 第 29 章 Basic timers (TIM6/TIM7)：預除頻、自動重載、更新事件。在第二個檔 |
| RM0394 | 983–984 | 29.4.3 TIMx_DIER（UIE）、TIMx_SR |
| DS11451 | 116 | 表 64：247.5 cycles 下的阻抗上限 |
| HAL 原始碼 | `stm32l4xx_hal_adc.c` 開頭註解 | `HAL_ADC_Start_DMA`、`HAL_ADC_ConvCpltCallback` |
| HAL 原始碼 | `stm32l4xx_hal_uart.c` 開頭註解 | `HAL_UART_Receive_IT`、`HAL_UART_RxCpltCallback`、`HAL_UART_ErrorCallback` |
| HAL 原始碼 | `stm32l4xx_hal_gpio.c` 開頭註解 | `HAL_GPIO_Init`、`HAL_GPIO_TogglePin` |

### 9.2 電流量測與感測電阻校正

**原理**：ADC 只能量電壓，電流 I ＝ V_R3 ÷ R3。R3 放在低側（靠 GND），ADC 量 R3 上端對 GND 的電壓。

**桌上驗證用 1 Ω**（還不接負載板）：

| R3 | 0.67 A 時電壓 | 1 LSB 對應電流 | 偏移 −2.7 mV 換成電流 |
|---|---|---|---|
| 0.1 Ω | 67 mV | 約 8 mA | 約 27 mA |
| 1 Ω | 670 mV | 約 0.8 mA | 約 2.7 mA |

**老師（11/19）提的問題**〔教〕：每顆電阻的實際值都不同，焊上去之後不可能每次拆下來量。要能用程式量出電阻值，而且斷電後還記得。

- 怎麼量：讓幾個已知電流流過 R3（E36731A 定電流，實際電流以參考儀器為準），ADC 量電壓並取多筆平均，對「電壓 vs 電流」做線性擬合 V ＝ R × I ＋ b。斜率 R 是電阻值，截距 b 是 ADC 偏移。每一路存一組斜率和截距，等於連 ADC 的偏移、增益一起校正。
- 0 A 那一點只記錄、不放進擬合：ADC 讀不到負電壓；而且 0 V 附近讀值比直線外插高 2.4–2.8 mV（非線性，實驗紀錄 §3.3）。校正範圍 10–600 mA。
- b 要和校正當時的 ADC 自我校正因子 CALFACT 綁在一起，所以 CALFACT 也要存、開機寫回（實驗紀錄 §3.4）。
- 存在哪裡：

| 方法 | 做法 | 優點 | 缺點 |
|---|---|---|---|
| 外接 EEPROM | 例如 24LC 系列，接在現有 I2C | 和程式分開，重燒韌體也不會被清掉 | 要多一顆晶片 |
| L432 內部 Flash | 256 KB 最後一頁不放程式，專門存校正值 | 不用加硬體 | 寫入前要整頁抹除；要改 linker，避免程式蓋到這頁 |
| 電腦端存檔 | 校正值存成電腦檔案，Python 換算時讀取 | 最簡單；符合「韌體只送碼值、電腦換算」的架構 | 校正值跟著電腦，不跟著板子；CALFACT 無法靠檔案固定 |

- 目前內部 Flash 與電腦端檔案兩種都做（主文件 8.1）；比較見 Claude Docs「感測電阻校正值儲存方式比較（內部 Flash vs 電腦端檔案）」。
- 老師舉 VREFINT_CAL 為例：ST 出廠時量好校正值，寫進晶片的固定位置，之後程式去讀。電阻校正值是同樣的概念，只是由自己量、自己寫。

**內部 Flash 規格**

| 項目 | 內容 | 出處 |
|---|---|---|
| 大小與頁數 | 256 KB，128 頁 × 2 KB | DS11451 第 15 頁 3.4 |
| 最後一頁 | Page 127：0x0803 F800–0x0803 FFFF | RM0394 第 82 頁 表 8 |
| 抹除 | 一次一整頁（2 KB）或整顆 | RM0394 第 81 頁 3.2、第 87 頁 3.3.6 |
| 寫入單位 | 只能寫 64 位元（double word），8 bytes 對齊；byte／half-word → SIZERR，沒對齊 → PGAERR | RM0394 第 88–90 頁 3.3.7 |
| 不能覆寫 | 已寫過的位置不能再寫（全 0 例外）→ PROGERR；每次更新都要整頁抹除 | RM0394 第 88、90 頁；第 108 頁 FLASH_SR bit 3 |
| 錯誤旗標位元 | FLASH_SR：PROGERR bit 3（0x08）、WRPERR bit 4（0x10）、PGAERR bit 5（0x20）、SIZERR bit 6（0x40）、PGSERR bit 7（0x80） | RM0394 第 106–108 頁 3.7.5 |
| 解鎖 | KEY1 ＝ 0x45670123、KEY2 ＝ 0xCDEF89AB；順序錯了鎖到下次重置並產生 Hard Fault | RM0394 第 87 頁 |
| 斷電風險 | 寫入或抹除途中重置／斷電，結果不保證 → 用 CRC 檢查 | RM0394 第 86 頁 3.3.5 |
| ECC | 每個 double word 加 8 位元 ECC；單位元錯誤自動修正，雙位元錯誤產生 **NMI**；全 0xFF 的空白資料讀取不會觸發 | RM0394 第 82–83 頁 3.3.2 |
| 期間讀 Flash | 會讓匯流排停住（CPU 暫停，中斷延遲） | RM0394 第 86 頁 3.3.5 |
| 寫入後讀回 | 抹除的區域若在資料快取裡，要設 DCRST 清除；只能在 DCEN＝0 時清 | RM0394 第 91 頁「Programming and caches」 |
| 時間 | 寫一個 double word 81.69／90.76 µs（典型／最大）；抹一頁 22.02／24.47 ms | DS11451 第 103 頁 表 50 |
| 壽命 | 1 萬次；抹寫 1000 次後 85 °C 保存 30 年 | DS11451 第 103 頁 表 51 |
| UID | 96 位元，0x1FFF 7590 | RM0394 第 1607 頁 48.1 |

**韌體設計（版本 2）**
- `calib_store.c` 把 8 路的 gain、offset（float）、UID、時間、寫入次數 seq、CALFACT、CRC-32 存成 104 bytes，放在 Page 127；linker 把 FLASH 改成 254K，另開 2 KB 的 CALIB 區。資料格式見實作步驟第 3 步。
- 開機 `calib_apply_calfact()` 在 ADC 已啟用、尚未轉換時寫回 CALFACT_S（RM0394 第 389–390 頁 re-inject、第 391 頁 16.4.9 啟用 ADC、第 483 頁 16.7.22 ADC_CALFACT）。
- Python 的 JSON 也記 calfact；`calib_run` 量測前後 CALFACT 不同就作廢；檔案裡不同 CALFACT 下量的通道拒絕混存。
- 開機檢查不通過（EMPTY／BADMAGIC／BADCRC／BADUID）時：R 用標稱值、b ＝ 0、CALFACT 用這次開機自我校正的值；RAM 裡的寫入次數、校正時間為 0（Flash 內容不變，但不採用）。量測照常，準確度回到未校正，狀態由 `CAL?`、`calib_check.py` 回報。重新寫入時 seq 從 1 開始（`calib_store.c` 第 286 行），所以 seq 是「從上次有效資料起的寫入次數」，不是總抹寫次數；壽命 1 萬次，餘裕大。
- 何時重新校正：RM0394 第 389 頁 16.4.8 建議 VREF+ 變化超過 10 % 時重新校正 ADC → R、b、CALFACT 一起重量、一起更新；換電阻、換 NUCLEO、校正資料格式改版也要重校。

---

## 10. 文件閱讀順序

### 第一級：和量測準確度直接相關（先讀，約 1.5 小時）

| 順序 | 文件 | 頁 | 內容 | 對應本筆記 |
|---|---|---|---|---|
| 1 | UM1956 | 30 | 表 16 腳位對照 | 第 3 節 |
| 2 | DS11451 | 35–36 | 3.15 ADC 概述、表 8 | 第 5 節 |
| 3 | DS11451 | 114–117 | 表 63、表 64。最重要的兩張表 | 第 2、4 節 |
| 4 | DS11451 | 70 | 表 24 VREFINT | 第 5 節 |
| 5 | RM0394 | 394 | 16.4.12 取樣時間 | 第 4 節 |
| 6 | RM0394 | 453–454 | 16.4.34 VREFINT 與 VDDA 公式 | 第 5 節、7.4 |

### 第二級：向老師解釋設定與程式用（約 1.5 小時）

| 順序 | 文件 | 頁或位置 | 內容 | 對應本筆記 |
|---|---|---|---|---|
| 7 | UM1956 | 20–22 | 表 6、表 7、表 8 | 第 1、3、6 節 |
| 8 | DS11451 | 30–31 | 3.11 時脈概述 | 第 1 節 |
| 9 | DS11451 | 95–102 | 表 45、46、49 | 第 1 節 |
| 10 | RM0394 | 186–191 | 6.2 各時脈源 | 第 1、2 節、7.5 |
| 11 | RM0394 | 383–384 | 16.4.3 ADC 時脈 | 第 2 節 |
| 12 | DS11451 | 52–56 | 表 14、表 15 腳位 | 第 3、6 節 |
| 13 | RM0394 | 389–390、396、420 | ADC 校正、啟動轉換、不用 DMA 的讀法 | 7.2 |
| 14 | HAL 原始碼 | `stm32l4xx_hal_adc.c` 開頭註解 | ADC 驅動的使用方式 | 7.2 |

### 第三級：計時器觸發＋DMA＋過取樣

| 順序 | 文件 | 頁 | 內容 |
|---|---|---|---|
| 15 | RM0394 | 431–435 | 過取樣 |
| 16 | RM0394 | 399–401 | 外部觸發 |
| 17 | RM0394 | 420–423 | DMA 讀法、自動延遲 |
| 18 | RM0394 | 974–986 | TIM6／TIM7 |

### 第四級：接負載板前、寫誤差分析時

| 順序 | 文件 | 頁 | 內容 |
|---|---|---|---|
| 19 | AN2834 | 英文第 3 章 | 誤差種類 |
| 20 | AN2834 | 英文 4.2 節 | 參考電壓雜訊、接地、阻抗、注入電流、串擾 |
| 21 | DS11451 | 119–124 | 表 65–68 ADC 準確度規格 |

### 第五級：感測電阻校正、Flash 儲存

| 順序 | 文件 | 頁 | 內容 |
|---|---|---|---|
| 22 | RM0394 | 81–91 | 第 3 章 Flash：組織（表 8）、ECC、抹除、寫入、錯誤、快取 |
| 23 | RM0394 | 106–109 | FLASH_SR、FLASH_CR 暫存器 |
| 24 | DS11451 | 103 | 表 50、51：寫入／抹除時間、壽命 |
| 25 | RM0394 | 1607 | 48.1 UID |
| 26 | RM0394 | 388–391、483 | ADC 自我校正因子 CALFACT、寫回、啟用 ADC、ADC_CALFACT 暫存器 |

### 可以不讀

- RM0394 各章後半的暫存器說明（要對照 CubeMX 選項或程式碼時再查）。
- RM0394 的 I2C、USART 章（用到再查）。
- UM1884（HAL 驅動說明）：內容和專案 `Drivers/STM32L4xx_HAL_Driver/Src` 各檔開頭的註解相同。

---

## 11. 待確認

統一記在主文件第 17 節「設計」下的量測與校正項目。

---

## 12. VSCode 開發環境（2026-12-03 起）

CubeIDE 專案已轉成 CMake，可在 VSCode 編譯、燒錄。CubeIDE 仍可開同一個專案（`.cproject` 還在），需要 Build Analyzer 這類圖形工具時再用。CubeMX 仍是獨立工具，只在改腳位、時脈、周邊時開。

### 12.1 轉換時做的修改

| 檔案 | 修改 | 原因 |
|---|---|---|
| `.ioc` | Project Manager → Toolchain/IDE 改為 **CMake**，重新產生 | 產生 `CMakeLists.txt`、`CMakePresets.json`、`cmake/` |
| `cmake/gcc-arm-none-eabi.cmake` | linker script 改回 `STM32L432KCUX_FLASH.ld` | CubeMX 新產生的 `STM32L432xx_FLASH.ld` 把 FLASH 設成 256K，沒有保留 Page 127；程式長大可能被放進校正區，`CALSAVE`／`CALERASE` 會把程式擦掉（第 9.2 節） |
| `CMakeLists.txt` | `target_sources` 加 `Core/Src/calib_store.c` | 自己加的檔案，CubeMX 的 CMake 不會自動編入，否則 link error |
| `CMakePresets.json` | `binaryDir` 改為 `${sourceDir}/build/$env{COMPUTERNAME}/${presetName}` | 家裡、學校各用各的 build 資料夾；CMake 快取記著編譯器絕對路徑，換電腦不必刪 build |
| `.gitignore` | 加 `build/` | 編譯產物不進 Git |

- 重新產生時 `main.c` 沒有變動（`USER CODE` 區塊外沒有自己寫的程式）。
- **之後若再用 CubeMX 重新產生，檢查 `gcc-arm-none-eabi.cmake` 的 `-T` 那行是否被改回 `STM32L432xx_FLASH.ld`**（不確定 CubeMX 會不會覆寫這個檔）。
- 確認 .ld 正確：編譯輸出最後的記憶體表要有 **FLASH 254 KB** 和 **CALIB 2 KB** 兩行。家裡（X1NYE-PC）與學校（DESKTOP-BTEJROH）實測皆為 FLASH 33 KB／254 KB、CALIB 0 B／2 KB、RAM 3000 B。
- 編譯器：ST 套件附的 `arm-none-eabi-gcc` 15.3.1（gnu-tools-for-stm32 15.3.1+st.1），兩台相同。

### 12.2 擴充套件

| 擴充套件 | 發行者 | 用途 |
|---|---|---|
| STM32CubeIDE for Visual Studio Code（完整套件包） | STMicroelectronics | 編譯、燒錄、除錯；CMake Tools 等相依套件會自動裝 |
| Serial Monitor | Microsoft | 看 UART（COM 埠、115200）；和 Python 腳本不能同時開同一個 COM 埠 |
| Claude Code for VS Code | Anthropic（藍色認證） | 選用；名稱相近的第三方套件不要裝 |

### 12.3 第一次開專案會遇到的提示

| 提示 | 選 |
|---|---|
| 受限模式（左下角） | 信任此工作區，否則擴充套件不會啟動、找不到 CMake 指令 |
| 要將 CMake 專案設定為 STM32Cube 專案嗎 | 是（`.vscode/settings.json` 已有設定時不會再問；狀態列 **STM32: ✓** 代表已設定） |
| 掃描 msys64 編譯器 | 否（那是電腦用的編譯器，會選錯） |
| 即將安裝 cube bundle（gnu-tools-for-stm32） | 是；裝完前 Configure 會報「arm-none-eabi-gcc not found in the PATH」，裝完重新設定即可 |
| cpptools 與 stm32-cube-clangd 衝突 | 停用 IntelliSense（clangd 讀 `compile_commands.json`，較準） |
| Configure 輸出的 `cl.exe` 找不到、`CMAKE_COMMAND` unused 警告 | 不影響，忽略 |

- 開資料夾要開 `l432_adc_test` 這層（CMake 根目錄），不是上層 `20261114_l432_adc`。

### 12.4 操作

| 動作 | 方法 |
|---|---|
| 選 preset | Ctrl+Shift+P → `CMake: Select Configure Preset`（中文介面：CMake: 選取設定預設）→ Debug |
| 編譯 | F7，或狀態列 ⚙ 建置（Build） |
| 燒錄＋除錯 | F5，或「執行與偵錯」面板的綠色 ▶ |
| 燒錄後直接執行 | Ctrl+F5（Run Without Debugging） |
| 重新設定 | `CMake: Delete Cache and Reconfigure`（中文：CMake: 刪除快取並重新設定） |
| 鍵盤快速鍵設定 | Ctrl+K Ctrl+S，或 File → Preferences → Keyboard Shortcuts |

- 狀態列「建置」旁的 ▷ 不要按：那是在電腦上執行 `.elf`，對 STM32 無效。
- 「問題」面板的舊錯誤在重新設定成功前不會清掉，判斷結果看「輸出」分頁（CMake/組建）。
- 英文介面的命令面板要用英文指令名稱搜尋。

### 12.5 兩台電腦

- 專案在隨身碟 E:\l432_all_project，家裡與學校路徑相同。
- `l432_adc_test` 用 GitHub 私人 repo 同步：`yanxin200291/l432_adc_test`（2026-12-03 建立，分支 master）。開工前先在 VSCode 原始檔控制按「同步」拉最新版；收工前 commit 後再按「同步」推上去。
- `l432_adc_test` 改用 Git 後，隨身碟同步要排除這個資料夾，兩種同步不可並用。外層的 `calib_files`、`20261125`、`20261130` 不在 Git 裡，仍靠隨身碟同步。
- `build/` 依電腦名稱分開，不需要同步也不需要刪。
- 2026-12-03 在學校電腦 commit「轉換為 CMake 專案以支援 VSCode 編譯燒錄」並推上 GitHub。

### 12.6 給 Claude Code 的說明與 docs/ 副本

- repo 根目錄的 `CLAUDE.md`：Claude Code 每次啟動自動讀，寫硬性規則（USER CODE、linker、CMake、不改 `.ioc`、只在要求時 commit）與 docs/ 的讀法。
- `docs/`：四份 Project 文件的副本（主文件、本筆記、感測電阻校正實作步驟、實驗紀錄；研究日誌、E36731A 操作筆記、指令文件不放）。**正本在 claude.ai**，`docs/` 不在 repo 裡修改。
- 副本＝固定開頭說明＋正本全文，每次整份重新產生；`docs/SYNC.md` 記錄每份對應正本的「最後更新」日期、內容雜湊與同步時間。
- 同步方式：技能 `sync-hil-eps-docs-to-repo` 在 claude.ai 對話中直接 commit 並推送到 GitHub（yanxin200291/l432_adc_test），手機上也能做；`update-hil-eps-docs` 改到這四份之一時自動執行。使用者開工時在 VSCode 按 🔄 即取得最新副本。
- Claude Code 每個對話開始先 `git pull`、讀一次 `docs/SYNC.md`，之後讀 docs 不再逐次檢查。
- 12/4 曾因暫不使用 Claude Code 而移除副本；12/5 決定使用 Claude Code 後恢復，並改為推送到 GitHub 的自動同步。

### 12.7 待完成

- 接板子後第一次 F5 產生 `.vscode/launch.json`：確認找 `.elf` 用的是變數，不是寫死的 `build/Debug/` 路徑；確認燒錄前會自動編譯。
- 燒錄後用 Serial Monitor 確認 UART 輸出與 CubeIDE 燒的結果相同，`CAL?` 讀回的校正值不變。
