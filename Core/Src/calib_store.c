/*
 * calib_store.c — 校正值存放在 L432 內部 Flash 最後一頁（Page 127）
 *
 * 文件對照：
 *   RM0394 Rev 5 第 82 頁 表 8：Page 127 ＝ 0x0803 F800–0x0803 FFFF
 *   RM0394 第 86 頁 3.3.5：寫入／抹除途中重置或斷電，結果不保證 → 用 CRC 檢查
 *                         寫入／抹除期間讀 Flash 會讓匯流排停住（CPU 暫停）
 *   RM0394 第 87 頁：解鎖（HAL_FLASH_Unlock 內部寫 KEY1、KEY2）；3.3.6 頁抹除
 *   RM0394 第 88–90 頁 3.3.7：只能寫 double word、要 8 bytes 對齊、不可覆寫
 *   DS11451 第 103 頁 表 50：寫一個 double word 約 82–91 µs，抹一頁約 22–24.5 ms
 *   DS11451 第 103 頁 表 51：可抹寫 1 萬次
 *   RM0394 第 1607 頁 48.1：UID 在 0x1FFF 7590（96 位元）
 *   RM0394 第 388–390 頁 16.4.8：ADC 自我校正算出 7 位元校正因子 CALFACT，ADC 斷電即遺失；
 *                              可存起來，在 ADEN = 1、ADSTART = 0 時寫回（re-inject）
 *   RM0394 第 391 頁 16.4.9：啟用 ADC 的步驟（清 ADRDY → 設 ADEN → 等 ADRDY）；
 *                         ADCAL 結束後 4 個 ADC 時脈內不能設 ADEN
 *   RM0394 第 483 頁 16.7.22：ADC_CALFACT，CALFACT_S 在 bit 6:0
 *
 * 版本 2（2026-11-30）：加入 calfact。實測同一顆晶片每次開機自我校正落在 66 或 67，
 *   差 1 讀值就差約 0.58 mV（A0、300 mA），校正值的偏移 b 因此不固定。
 *   改為：校正時記下 CALFACT_S、和 R、b 一起存，開機時寫回。
 */
#include "calib_store.h"
#include "main.h"          /* 帶進 stm32l4xx_hal.h */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef UID_BASE_ADDR
#define UID_BASE_ADDR  0x1FFF7590UL
#endif

calib_t        calib_active;
calib_status_t calib_status = CALIB_EMPTY;
volatile uint8_t calib_flash_touched = 0;
uint32_t       calib_calfact_boot = 0;

static calib_t calib_staged;   /* CALW／CALT 先寫到這裡，CALSAVE 才進 Flash */

/* 預設值：Flash 無效時使用。電流通道填標稱電阻值［Ω］，電壓通道填標稱分壓比。
 * 依第 7 節腳位：A0–A5 ＝ 6 路 R3，D3 ＝ 太陽能分壓 15k/(100k+15k)，D6 ＝ COMM 分壓 1/2。
 * 桌上驗證時 A0 接 1 Ω；之後換 0.1 Ω 的路要改這裡（或直接靠校正值）。 */
static const float nominal_gain[CALIB_N_CH] = {
  1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
  15.0f / 115.0f,
  0.5f
};

/* ---------- CRC-32（多項式 0xEDB88320，和 zlib.crc32 相同） ---------- */
uint32_t calib_crc32(const void *data, size_t len)
{
  const uint8_t *p = (const uint8_t *)data;
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; i++) {
    crc ^= p[i];
    for (int k = 0; k < 8; k++)
      crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
  }
  return ~crc;
}

static void read_uid(uint32_t uid[3])
{
  const volatile uint32_t *u = (const volatile uint32_t *)UID_BASE_ADDR;
  uid[0] = u[0];
  uid[1] = u[1];
  uid[2] = u[2];
}

/* 目前 ADC 使用的單端校正因子 CALFACT_S（RM0394 第 483 頁） */
static uint32_t read_calfact(void)
{
  return ADC1->CALFACT & 0x7FUL;
}

static void fill_defaults(calib_t *c)
{
  memset(c, 0, sizeof *c);
  c->magic   = CALIB_MAGIC;
  c->version = CALIB_VERSION;
  c->n_ch    = CALIB_N_CH;
  read_uid(c->uid);
  for (int i = 0; i < CALIB_N_CH; i++) {
    c->gain[i]   = nominal_gain[i];
    c->offset[i] = 0.0f;
  }
  c->calfact  = read_calfact();       /* 無效時：沿用這次開機的自我校正 */
  c->reserved = 0;
}

/* 檢查 Flash 上那一頁的內容 */
static calib_status_t check_flash(const calib_t *f)
{
  uint32_t uid[3];
  if (f->magic == 0xFFFFFFFFUL) return CALIB_EMPTY;
  if (f->magic != CALIB_MAGIC || f->version != CALIB_VERSION || f->n_ch != CALIB_N_CH
      || f->calfact > 0x7FUL)
    return CALIB_BADMAGIC;
  if (calib_crc32(f, offsetof(calib_t, crc)) != f->crc) return CALIB_BADCRC;
  read_uid(uid);
  if (memcmp(uid, f->uid, sizeof uid) != 0) return CALIB_BADUID;
  return CALIB_OK;
}

/* 開機時呼叫：用指標直接讀 Flash，和讀 VREFINT_CAL 是同一件事 */
void calib_init(void)
{
  const calib_t *f = (const calib_t *)CALIB_ADDR;
  calib_calfact_boot = read_calfact();      /* 這次開機自我校正的結果 */
  calib_status = check_flash(f);
  if (calib_status == CALIB_OK)
    memcpy(&calib_active, f, sizeof calib_active);
  else
    fill_defaults(&calib_active);
  calib_staged = calib_active;
}

/* Flash 有效時把校正當時的 CALFACT_S 寫回 ADC（RM0394 第 390 頁 re-inject 步驟） */
int calib_apply_calfact(void)
{
  uint32_t t0;
  if (calib_status != CALIB_OK) return 0;

  if (!LL_ADC_IsEnabled(ADC1)) {
    /* ADCAL 結束後 4 個 ADC 時脈內不能設 ADEN（RM0394 第 391 頁）：80 MHz 下 50 ns，稍等即可 */
    for (volatile int i = 0; i < 50; i++) { }
    LL_ADC_ClearFlag_ADRDY(ADC1);
    LL_ADC_Enable(ADC1);
    t0 = HAL_GetTick();
    while (!LL_ADC_IsActiveFlag_ADRDY(ADC1)) {
      if (HAL_GetTick() - t0 > 10U) return -1;
    }
    LL_ADC_ClearFlag_ADRDY(ADC1);
  }
  /* 寫入條件：ADEN = 1、ADSTART = 0、JADSTART = 0（RM0394 第 483 頁）。
   * 此時還沒呼叫 HAL_ADC_Start_DMA，ADSTART 為 0；下一次轉換開始時自動載入。 */
  LL_ADC_SetCalibrationFactor(ADC1, LL_ADC_SINGLE_ENDED, calib_active.calfact);
  return (read_calfact() == calib_active.calfact) ? 1 : -1;
}

int calib_erase(uint32_t *flash_err)
{
  FLASH_EraseInitTypeDef e;
  uint32_t page_err = 0;
  HAL_StatusTypeDef st;

  HAL_FLASH_Unlock();
  /* 先清掉以前留下的錯誤旗標，否則會出 PGSERR（RM0394 第 87 頁步驟 2） */
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);

  e.TypeErase = FLASH_TYPEERASE_PAGES;
  e.Banks     = FLASH_BANK_1;
  e.Page      = CALIB_PAGE;
  e.NbPages   = 1;
  st = HAL_FLASHEx_Erase(&e, &page_err);   /* 約 22 ms，期間 CPU 讀 Flash 會停住 */

  HAL_FLASH_Lock();
  calib_flash_touched = 1;
  *flash_err = HAL_FLASH_GetError();
  return (st == HAL_OK && page_err == 0xFFFFFFFFUL) ? 0 : 1;
}

/* 抹除 → 以 double word 寫入 → 上鎖 → 讀回比對。回傳 0 ＝ 成功 */
int calib_save(calib_t *c, uint32_t *flash_err)
{
  HAL_StatusTypeDef st = HAL_OK;
  const uint8_t *src = (const uint8_t *)c;

  c->crc = calib_crc32(c, offsetof(calib_t, crc));

  if (calib_erase(flash_err) != 0) return 1;

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
  for (uint32_t off = 0; off < sizeof(calib_t); off += 8) {
    uint64_t dw;
    memcpy(&dw, src + off, 8);             /* 一次 8 bytes（RM0394 第 88 頁） */
    st = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, CALIB_ADDR + off, dw);
    if (st != HAL_OK) break;
  }
  HAL_FLASH_Lock();
  *flash_err = HAL_FLASH_GetError();
  calib_flash_touched = 1;
  if (st != HAL_OK) return 2;

  /* 資料快取可能還留著抹除前讀到的內容，重置後再讀回比對（RM0394 3.3.4） */
  __HAL_FLASH_DATA_CACHE_DISABLE();
  __HAL_FLASH_DATA_CACHE_RESET();
  __HAL_FLASH_DATA_CACHE_ENABLE();

  if (memcmp((const void *)CALIB_ADDR, c, sizeof(calib_t)) != 0) return 3;
  if (check_flash((const calib_t *)CALIB_ADDR) != CALIB_OK) return 4;
  return 0;
}

/* ---------- 指令 ---------- */

static const char *status_name(calib_status_t s)
{
  switch (s) {
    case CALIB_OK:       return "OK";
    case CALIB_EMPTY:    return "EMPTY";
    case CALIB_BADMAGIC: return "BADMAGIC";
    case CALIB_BADCRC:   return "BADCRC";
    case CALIB_BADUID:   return "BADUID";
  }
  return "?";
}

static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float    u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

/*
 * 指令一覽（每行一個，結尾 \n）：
 *   INFO?                    → INFO,<UID0>,<UID1>,<UID2>,<VREFINT_CAL>,<狀態>
 *   CAL?                     → CAL,<狀態>,<seq>,<timestamp>,<crc>,<g0>,<o0>,…,<g7>,<o7>,<calfact>
 *   CALF?                    → OK,CALF,<目前 CALFACT_S>,<這次開機自我校正值>,<使用中校正值的 calfact>
 *   CALC,<0–127>             → OK,CALC,<值>        （要和 R、b 一起存的 CALFACT_S，十進位）
 *   CALW,<ch>,<g>,<o>        → OK,CALW,<ch>        （g、o 為 float 的 8 位 16 進位位元樣式）
 *   CALT,<unix秒>            → OK,CALT
 *   CALSAVE                  → OK,CALSAVE,<seq>,<crc>  或  ERR,CALSAVE,<步驟>,<Flash錯誤碼>
 *   CALERASE                 → OK,CALERASE         或  ERR,CALERASE,<Flash錯誤碼>
 * float 用 16 進位傳，是為了不失真（也避開 newlib-nano 的 printf 不支援 %f）。
 */
int calib_command(const char *line, char *reply, size_t n)
{
  int len = 0;

  if (strcmp(line, "INFO?") == 0) {
    uint32_t uid[3];
    read_uid(uid);
    len = snprintf(reply, n, "INFO,%08lX,%08lX,%08lX,%u,%s\r\n",
                   (unsigned long)uid[0], (unsigned long)uid[1], (unsigned long)uid[2],
                   (unsigned)(*VREFINT_CAL_ADDR), status_name(calib_status));
  }
  else if (strcmp(line, "CAL?") == 0) {
    const calib_t *c = &calib_active;
    len = snprintf(reply, n, "CAL,%s,%lu,%lu,%08lX", status_name(calib_status),
                   (unsigned long)c->seq, (unsigned long)c->timestamp, (unsigned long)c->crc);
    for (int i = 0; i < CALIB_N_CH && len < (int)n; i++)
      len += snprintf(reply + len, n - len, ",%08lX,%08lX",
                      (unsigned long)f2u(c->gain[i]), (unsigned long)f2u(c->offset[i]));
    if (len < (int)n) len += snprintf(reply + len, n - len, ",%lu\r\n", (unsigned long)c->calfact);
  }
  else if (strncmp(line, "CALW,", 5) == 0) {
    char *p;
    unsigned long ch = strtoul(line + 5, &p, 10);
    unsigned long g = 0, o = 0;
    int ok = (*p == ',' && ch < CALIB_N_CH);
    if (ok) { g = strtoul(p + 1, &p, 16); ok = (*p == ','); }
    if (ok) { o = strtoul(p + 1, &p, 16); ok = (*p == '\0'); }
    if (ok) {
      calib_staged.gain[ch]   = u2f((uint32_t)g);
      calib_staged.offset[ch] = u2f((uint32_t)o);
      len = snprintf(reply, n, "OK,CALW,%lu\r\n", ch);
    } else {
      len = snprintf(reply, n, "ERR,CALW,FORMAT\r\n");
    }
  }
  else if (strcmp(line, "CALF?") == 0) {
    len = snprintf(reply, n, "OK,CALF,%lu,%lu,%lu\r\n", (unsigned long)read_calfact(),
                   (unsigned long)calib_calfact_boot, (unsigned long)calib_active.calfact);
  }
  else if (strncmp(line, "CALC,", 5) == 0) {
    char *p;
    unsigned long v = strtoul(line + 5, &p, 10);
    if (p != line + 5 && *p == '\0' && v <= 0x7FUL) {
      calib_staged.calfact = (uint32_t)v;
      len = snprintf(reply, n, "OK,CALC,%lu\r\n", v);
    } else {
      len = snprintf(reply, n, "ERR,CALC,FORMAT\r\n");
    }
  }
  else if (strncmp(line, "CALT,", 5) == 0) {
    calib_staged.timestamp = (uint32_t)strtoul(line + 5, NULL, 10);
    len = snprintf(reply, n, "OK,CALT\r\n");
  }
  else if (strcmp(line, "CALSAVE") == 0) {
    uint32_t ferr = 0;
    int r;
    calib_staged.magic   = CALIB_MAGIC;
    calib_staged.version = CALIB_VERSION;
    calib_staged.n_ch    = CALIB_N_CH;
    calib_staged.reserved = 0;
    read_uid(calib_staged.uid);
    calib_staged.seq = (calib_status == CALIB_OK) ? calib_active.seq + 1 : 1;
    r = calib_save(&calib_staged, &ferr);
    if (r == 0) {
      calib_active = calib_staged;
      calib_status = CALIB_OK;
      len = snprintf(reply, n, "OK,CALSAVE,%lu,%08lX\r\n",
                     (unsigned long)calib_active.seq, (unsigned long)calib_active.crc);
    } else {
      len = snprintf(reply, n, "ERR,CALSAVE,%d,%08lX\r\n", r, (unsigned long)ferr);
    }
  }
  else if (strcmp(line, "CALERASE") == 0) {
    uint32_t ferr = 0;
    if (calib_erase(&ferr) == 0) {
      fill_defaults(&calib_active);
      calib_staged = calib_active;
      calib_status = CALIB_EMPTY;
      len = snprintf(reply, n, "OK,CALERASE\r\n");
    } else {
      len = snprintf(reply, n, "ERR,CALERASE,%08lX\r\n", (unsigned long)ferr);
    }
  }
  else {
    len = snprintf(reply, n, "ERR,UNKNOWN\r\n");
  }

  if (len >= (int)n) len = (int)n - 1;   /* snprintf 截斷時的保護 */
  return len;
}
