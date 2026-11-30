/*
 * calib_store.h — 感測電阻／分壓校正值：存在 L432 內部 Flash 最後一頁
 *
 * 位置：Flash Page 127（0x0803 F800–0x0803 FFFF，2 KB）
 *   RM0394 Rev 5 第 82 頁 表 8；DS11451 第 15 頁 3.4（128 頁 × 2 KB）
 * 寫入規則：先整頁抹除，再以 64 位元（double word、8 bytes 對齊）寫入
 *   RM0394 第 87 頁 3.3.6；第 88–90 頁 3.3.7
 *
 * 每一路存一組 gain、offset，意義是：
 *   V_adc = gain × 物理量 + offset
 *   電流通道：gain ＝ 感測電阻 R［Ω］，offset ＝ ADC 偏移 b［V］
 *   電壓通道：gain ＝ 分壓比［V/V］，offset ＝ b［V］
 * V_adc 是經 VREFINT 修正後的電壓（電腦端換算）。
 */
#ifndef CALIB_STORE_H
#define CALIB_STORE_H

#include <stdint.h>
#include <stddef.h>

#define CALIB_N_CH     8
#define CALIB_MAGIC    0x314C4143UL      /* 'C','A','L','1'（little-endian） */
#define CALIB_VERSION  2                 /* 11/30：加入 ADC 校正因子 calfact（版本 1 的資料會被判為 BADMAGIC） */
#ifndef CALIB_ADDR
#define CALIB_ADDR     0x0803F800UL      /* Page 127 起點 */
#endif
#define CALIB_PAGE     127U

/* 共 104 bytes ＝ 13 個 double word（Flash 一次寫 8 bytes） */
typedef struct {
  uint32_t magic;               /* 有效標記 */
  uint16_t version;             /* 資料格式版本 */
  uint16_t n_ch;                /* 通道數 */
  uint32_t uid[3];              /* 寫入時這顆晶片的 UID（RM0394 第 1607 頁 48.1） */
  uint32_t timestamp;           /* 校正時間（Unix 秒，由電腦送來） */
  float    gain[CALIB_N_CH];
  float    offset[CALIB_N_CH];
  uint32_t seq;                 /* 第幾次寫入（觀察抹寫次數；壽命 1 萬次，DS11451 表 51） */
  uint32_t calfact;             /* 校正時使用的 ADC 單端校正因子 CALFACT_S（0–127）。
                                   開機時寫回 ADC，讓偏移和校正當時相同（RM0394 第 389–390 頁 16.4.8） */
  uint32_t reserved;            /* 補到 8 的倍數，固定為 0 */
  uint32_t crc;                 /* 前面所有 bytes 的 CRC-32（和 Python zlib.crc32 相同） */
} calib_t;

/* Flash 一次寫 8 bytes，結構大小必須是 8 的倍數 */
_Static_assert(sizeof(calib_t) % 8 == 0, "calib_t 大小必須是 8 的倍數");
_Static_assert(sizeof(calib_t) <= 2048, "calib_t 超過一頁");

/* calib_init() 讀 Flash 後的狀態 */
typedef enum {
  CALIB_OK = 0,     /* 有效 */
  CALIB_EMPTY,      /* 這頁是空的（全 0xFF），從沒寫過 */
  CALIB_BADMAGIC,   /* 有資料但不是校正值格式 */
  CALIB_BADCRC,     /* 檢查碼不符（例如寫入途中斷電） */
  CALIB_BADUID      /* UID 不是這顆晶片（整顆 Flash 被複製到別塊板子） */
} calib_status_t;

extern calib_t        calib_active;   /* 目前使用的值（無效時為預設值） */
extern calib_status_t calib_status;   /* 開機讀取結果 */
extern volatile uint8_t calib_flash_touched;  /* 剛做過抹除／寫入（主程式用來丟掉那一段平均） */
extern uint32_t       calib_calfact_boot;   /* 這次開機自我校正算出的 CALFACT_S（寫回前的值，觀察用） */

void calib_init(void);          /* 要在 HAL_ADCEx_Calibration_Start 之後呼叫 */

/* Flash 有效時：啟用 ADC、把校正時的 CALFACT_S 寫回。
 * 要在 calib_init() 之後、HAL_ADC_Start_DMA() 之前呼叫。
 * 回傳 1 ＝ 已寫回；0 ＝ Flash 無效，沿用這次開機的自我校正；-1 ＝ ADC 啟用逾時 */
int  calib_apply_calfact(void);

/* 處理一行指令（不含換行），回覆寫進 reply，回傳長度；不是校正指令回傳 0 */
int  calib_command(const char *line, char *reply, size_t reply_size);

/* 可單獨測試的函式 */
uint32_t calib_crc32(const void *data, size_t len);
int      calib_save(calib_t *c, uint32_t *flash_err);   /* 0 ＝ 成功 */
int      calib_erase(uint32_t *flash_err);

#endif
