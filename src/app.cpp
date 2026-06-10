/*
 * STM32CubeIDEのMXを用いて設定を行い、コード生成する (CubeIDEのproject名は、efuse)
 * その後 update_modify.pyのプログラムで必要ファイルをcubemxへコピー
 * さらに、main.cの中のパラメータ変更したい設定値に名前を付け、params.hで定義
 * 
 * 2ch用のコード構成。1ch仕様をもう一つ増やして直列で構成している。
 * 
 */

#include <stdio.h>
#include <string.h>

#include "main.h"
#include "params.h"
#include "utils.h"

extern UART_HandleTypeDef huart1;  // UART handler
extern WWDG_HandleTypeDef hwwdg;   // WWDG handler
extern ADC_HandleTypeDef hadc;	   // ADC handler
extern TIM_HandleTypeDef htim14;   // TIM14 for 100us
extern TIM_HandleTypeDef htim16;   // TIM16 for PWM PA6

// ============================================================================
// NeoPixel (WS2812B) 制御用グローバル変数
// ============================================================================
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} NeoPixelColor;

// NeoPixelバッファ（フレームバッファ的な役割）
static NeoPixelColor neo_pixel_buf[NEO_PIXEL_COUNT] = {0};

// アニメーション用変数
static unsigned long last_neo_anim_ms = 0;
static int neo_flow_pos = 0;
static bool neo_hazard_state = false;
static unsigned long last_neo_hazard_ms = 0;

// NeoPixel制御用モード
typedef enum {
    NEO_MODE_OFF,
    NEO_MODE_LEFT,
    NEO_MODE_RIGHT,
    NEO_MODE_HAZARD,
    NEO_MODE_DRL
} NeoMode;

static NeoMode neo_current_mode = NEO_MODE_OFF;

// ============================================================================
// NeoPixel低レベル制御関数（WS2812B通信）
// ============================================================================

// WS2812B通信用高速遅延（STM32F030F4: 48MHz用）
// 1us = 48cycles（遅延精度が重要）
static inline void neo_delay_cycles(uint32_t cycles)
{
    while (cycles--) {
        __NOP();
    }
}

// GPIO直接アクセス（高速化）
// PA5のビット操作用定数
#define NEO_PIN_SET()    (GPIOA->BSRR = (1 << 5))      // PA5セット
#define NEO_PIN_RESET()  (GPIOA->BSRR = (1 << 21))     // PA5リセット（16+5）

// 1ビット分のWS2812B通信（最適化版）
static inline void neo_send_bit(uint8_t bit)
{
    if (bit) {
        // 1bit: HIGH 約0.7us + LOW 約0.7us (総1.4us)
        NEO_PIN_SET();
        neo_delay_cycles(34);   // ~0.7us
        NEO_PIN_RESET();
        neo_delay_cycles(34);   // ~0.7us
    } else {
        // 0bit: HIGH 約0.35us + LOW 約1.05us (総1.4us)
        NEO_PIN_SET();
        neo_delay_cycles(17);   // ~0.35us
        NEO_PIN_RESET();
        neo_delay_cycles(51);   // ~1.05us
    }
}

// 1バイト分のWS2812B通信（MSB first）
static inline void neo_send_byte(uint8_t byte)
{
    for (int i = 7; i >= 0; i--) {
        neo_send_bit((byte >> i) & 1);
    }
}

// NeoPixelリセット（80us以上LOW保持）
static inline void neo_reset(void)
{
    NEO_PIN_RESET();
    neo_delay_cycles(3840);  // ~80us以上のLOW
}

// すべてのNeoPixelをバッファから送信
static void neo_show(void)
{
    // クリティカルセクション（割り込み禁止）
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    
    for (int i = 0; i < NEO_PIXEL_COUNT; i++) {
        // RGB順序で送信
        neo_send_byte(neo_pixel_buf[i].r);
        neo_send_byte(neo_pixel_buf[i].g);
        neo_send_byte(neo_pixel_buf[i].b);
    }
    
    // 割り込み復帰
    __set_PRIMASK(primask);
    
    // リセット信号送信
    neo_reset();
}

// ============================================================================
// NeoPixel高レベル制御関数
// ============================================================================

static void neo_clear_all(void)
{
    for (int i = 0; i < NEO_PIXEL_COUNT; i++) {
        neo_pixel_buf[i].r = 0;
        neo_pixel_buf[i].g = 0;
        neo_pixel_buf[i].b = 0;
    }
}

static void neo_set_pixel(int idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (idx >= 0 && idx < NEO_PIXEL_COUNT) {
        neo_pixel_buf[idx].r = r;
        neo_pixel_buf[idx].g = g;
        neo_pixel_buf[idx].b = b;
    }
}

// 左側フロー表示（ウインカー左）
static void neo_flow_left(void)
{
    neo_clear_all();
    
    // 左側のみ点灯：START～ (START + flow_pos)
    for (int i = 0; i <= neo_flow_pos && i <= (NEO_PIXEL_LEFT_END - NEO_PIXEL_LEFT_START); i++) {
        int idx = NEO_PIXEL_LEFT_START + i;
        neo_set_pixel(idx, 255, 150, 0);  // オレンジ
    }
}

// 右側フロー表示（ウインカー右）
static void neo_flow_right(void)
{
    neo_clear_all();
    
    // 右側のみ点灯：END～ (END - flow_pos)
    for (int i = 0; i <= neo_flow_pos && i <= (NEO_PIXEL_RIGHT_END - NEO_PIXEL_RIGHT_START); i++) {
        int idx = NEO_PIXEL_RIGHT_END - i;
        neo_set_pixel(idx, 255, 150, 0);  // オレンジ
    }
}

// ハザード点滅表示
static void neo_hazard_blink(void)
{
    unsigned long now_ms = HAL_GetTick();
    
    if (now_ms - last_neo_hazard_ms >= NEO_HAZARD_BLINK_MS) {
        last_neo_hazard_ms = now_ms;
        neo_hazard_state = !neo_hazard_state;
    }
    
    neo_clear_all();
    
    if (neo_hazard_state) {
        // 左側
        for (int i = NEO_PIXEL_LEFT_START; i <= NEO_PIXEL_LEFT_END; i++) {
            neo_set_pixel(i, 255, 0, 0);  // 赤
        }
        // 右側
        for (int i = NEO_PIXEL_RIGHT_START; i <= NEO_PIXEL_RIGHT_END; i++) {
            neo_set_pixel(i, 255, 0, 0);  // 赤
        }
    }
}

// DRL表示（常灯）- バッファのみ設定
static void neo_set_drl_buf(void)
{
    neo_clear_all();
    
    for (int i = 0; i < NEO_PIXEL_COUNT; i++) {
        neo_set_pixel(i, 150, 150, 150);  // 白（少し暗め）
    }
}

// 初期化用DRL表示
static void neo_set_drl(void)
{
    neo_set_drl_buf();
    neo_show();
}

// ============================================================================
// NeoPixel制御統合関数
// ============================================================================

static void neo_update_mode(bool sw1_on, bool sw2_on)
{
    // モード判定
    if (sw1_on && sw2_on) {
        neo_current_mode = NEO_MODE_HAZARD;
    } else if (sw1_on && !sw2_on) {
        neo_current_mode = NEO_MODE_LEFT;
    } else if (!sw1_on && sw2_on) {
        neo_current_mode = NEO_MODE_RIGHT;
    } else {
        neo_current_mode = NEO_MODE_DRL;
    }
}

static void neo_update_display(void)
{
    unsigned long now_ms = HAL_GetTick();
    
    switch (neo_current_mode) {
        case NEO_MODE_LEFT:
            if (now_ms - last_neo_anim_ms >= NEO_ANIM_INTERVAL_MS) {
                last_neo_anim_ms = now_ms;
                neo_flow_pos++;
                if (neo_flow_pos > 3) neo_flow_pos = 0;
            }
            neo_flow_left();
            break;
        
        case NEO_MODE_RIGHT:
            if (now_ms - last_neo_anim_ms >= NEO_ANIM_INTERVAL_MS) {
                last_neo_anim_ms = now_ms;
                neo_flow_pos++;
                if (neo_flow_pos > 3) neo_flow_pos = 0;
            }
            neo_flow_right();
            break;
        
        case NEO_MODE_HAZARD:
            neo_hazard_blink();
            break;
        
        case NEO_MODE_DRL:
        case NEO_MODE_OFF:
        default:
            neo_set_drl_buf();  // バッファのみ設定
            break;
    }
    
    neo_show();  // 毎フレーム必ず実行
}


typedef enum { OVER_100A = 1, TON_TOFF, TJMAX } ShutdownReason;

// ADCから読み取った値を格納する変数 (12bit値)
uint16_t adc_value_temp = 0;	// 温度 ADC値(12bit, 3.3V=4095)
uint16_t adc_average_temp = 0;	// 温度 ADC値の移動平均(12bit)

// 1ch用のグローバル変数
uint16_t adc_value_curr_1ch = 0;	// 電流 ADC値(12bit, 3.3V=4095)
uint16_t adc_average_curr_1ch = 0;	// 電流 ADC値の移動平均(12bit)

uint64_t sigma_ton_toff_1ch = 0;  // 加算値 (TON時-TOFF時)(64bit)

int16_t average_temp_celcius = 0;  // 温度平均の摂氏変換値(直線補完後-33～120°C)
int64_t tjmax_1ch = 0;
bool fet_on_1ch = false;		  // 初期値はFET OFF
bool shutdown_1ch = false;		  // 何等かの条件で強制OFFしたときにTrueにする
uint8_t shutdown_reason_1ch = 0;  // 1: 100A, 2: ton-toff, 3: tjmax, 4: unknown

// 2ch用のグローバル変数
uint16_t adc_value_curr_2ch = 0;	// 電流 ADC値(12bit, 3.3V=4095)
uint16_t adc_average_curr_2ch = 0;	// 電流 ADC値の移動平均(12bit)

uint64_t sigma_ton_toff_2ch = 0;  // 加算値 (TON時-TOFF時)(64bit)

int16_t average_temp_celcius_2ch = 0;  // 温度平均の摂氏変換値(直線補完後-33～120°C)
int64_t tjmax_2ch = 0;
bool fet_on_2ch = false;		  // 初期値はFET OFF
bool shutdown_2ch = false;		  // 何等かの条件で強制OFFしたときにTrueにする
uint8_t shutdown_reason_2ch = 0;  // 1: 100A, 2: ton-toff, 3: tjmax, 4: unknown

MovingAverageCurr ma_curr_1ch, ma_curr_2ch;	// 電流用ADC移動平均実体 (volatileにせず高速化)
MovingAverageTemp ma_temp;	// 温度用ADC移動平均実体 (volatileにせず高速化)


char tx_buffer1[128];  // 1ch 用バッファ
char tx_buffer2[128];  // 2ch 用バッファ

// helper to select buffer by channel
static inline char* tx_buf_for_ch(int ch) {
    return (ch == 2) ? tx_buffer2 : tx_buffer1;
}

typedef struct {
    uint8_t on_cnt;     // 連続High数
    uint8_t off_cnt;    // 連続Low数
    bool    sw_on;      // 確定状態
    MovingAverageBit ma; // 窓内High数カウント用
} SwState2;


static SwState2 sw1;
static SwState2 sw2;

// ---- デバウンス時間（ms） ----
// 車載/機械スイッチなら 2～10ms が一般的。まずは1ms推奨。
// #define SW_DEBOUNCE_MS  1


// ---- デバウンス用内部状態 ----
// typedef struct {
//     GPIO_PinState last_raw;       // 直近の生入力
//     GPIO_PinState stable;         // 安定確定した入力
//     uint32_t      last_change_ms; // 生入力が変わった時刻
// } DebounceState;

// static DebounceState sw1_db = {GPIO_PIN_RESET, GPIO_PIN_RESET, 0};
// static DebounceState sw2_db = {GPIO_PIN_RESET, GPIO_PIN_RESET, 0};


typedef struct {
    TIM_HandleTypeDef *htim;
    uint32_t channel;
    uint16_t duty;        // 0..ARR
    bool pwm_running;
} FetPwmCtrl;


static FetPwmCtrl fet_pwm_1ch = {
    .htim = &htim16,
    .channel = TIM_CHANNEL_1,
    .duty = 0,
    .pwm_running = false,
};


// 64bitで計算することで overflowを防ぎ、最後の結果は32bitで格納する。定数で3042になる。
// 精度を保つために、ADCの結果を100倍した値で計算（二乗するから 10000倍の値で比較すべき）
// 1秒に換算した値
uint32_t k_curr32 =
	// (uint32_t)((uint64_t)100000 * 100000 * 1000 / ADC_INTERVAL_MS / 4095 / 4095 / VC_DENOMINATOR / VC_DENOMINATOR);
	(uint32_t)((uint64_t)100000 * 100000 * 1000 / ( 1000 / TIM4_PERIOD ) / 4095 / 4095 / VC_DENOMINATOR / VC_DENOMINATOR);
// WatchDogtimerのFeed関数。 外部WDT、内部WDGの処理を統合した
// 両方とも使わない、両方とも使うという選択肢も可能
void WDG_Feed(void) {
#if WDG_INTERNAL == 1
	// 内部WDG有効の時
	// WWDGの timeout : 4096/48MHz = 85.3us, 85.3x(127-64) = 5.37ms
	HAL_WWDG_Refresh(&hwwdg);  // window値=127(max)なので、100us refreshでOK
#endif
#if WDG_EXTERNAL == 1
	// 外部WDG有効の時
	// 外部WDG feed 割り込み周期でtoggle
	// INH端子の制御は app_setup()内でリセット時のみ実行
	HAL_GPIO_TogglePin(WDG_PIN);
#endif
}

static volatile uint32_t tick_us = 0;  // 100us～1000us 設定次第
// 割り込み処理は、tickのみ変更してすぐ抜ける事
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef* htim) {
	if (htim->Instance == TIM14) {
		tick_us++;	// 設定したusごとに +1
	}
}

#ifdef DEBUG  // DEBUG時以外は何も出力しない

// 1行に 1ch + 2ch の情報をまとめて出力する
void format_and_send_both(void)
{
    // 共通バッファとして tx_buffer1 を使用
    char* ptr = tx_buffer1;

    // ===== 1ch 側 =====
    ptr += str_add(ptr, "1ch Vt:");
    ptr += itoa_add(ptr, adc_average_temp, 0);

    ptr += str_add(ptr, ",degC:");
    ptr += itoa_add(ptr, average_temp_celcius, 1);

    ptr += str_add(ptr, ",Tjmax:");
    ptr += itoa_add(ptr, tjmax_1ch, 2);

    ptr += str_add(ptr, ",Vc:");
    ptr += itoa_add(ptr, adc_average_curr_1ch, 0);

    ptr += str_add(ptr, ",ton-toff:");
    ptr += itoa_add(ptr, sigma_ton_toff_1ch, 3);

    ptr += str_add(ptr, ",FET:");
    ptr += itoa_add(ptr, fet_on_1ch * 100, 0);   // 0 or 100

    // ===== 区切り =====
    ptr += str_add(ptr, " , ");

    // ===== 2ch 側 =====
    ptr += str_add(ptr, "2ch Vt:");
    ptr += itoa_add(ptr, adc_average_temp, 0);

    ptr += str_add(ptr, ",degC:");
    ptr += itoa_add(ptr, average_temp_celcius, 1);

    ptr += str_add(ptr, ",Tjmax:");
    ptr += itoa_add(ptr, tjmax_2ch, 2);

    ptr += str_add(ptr, ",Vc:");
    ptr += itoa_add(ptr, adc_average_curr_2ch, 0);

    ptr += str_add(ptr, ",ton-toff:");
    ptr += itoa_add(ptr, sigma_ton_toff_2ch, 3);

    ptr += str_add(ptr, ",FET:");
    ptr += itoa_add(ptr, fet_on_2ch * 100, 0);   // 0 or 100

    // 行終端（TeraTermなら "\r\n" 推奨）
    ptr += str_add(ptr, "\r\n");

    // DMA送信を開始する関数（1回だけ）
    HAL_UART_Transmit_DMA(&huart1, (uint8_t*)tx_buffer1, strlen(tx_buffer1));
}

// 既存の format_and_send() を互換用エイリアスにする
#define format_and_send() format_and_send_both()


// シャットダウン理由を ch ごとに出力する
void send_shutdown_reason_ch(int ch)
{
    // ch に応じてバッファを選択（tx_buffer1 or tx_buffer2）
    char* buf = tx_buf_for_ch(ch);
    char* ptr = buf;

    // チャネル番号を先頭に付ける
    ptr += str_add(ptr, "ch");
    ptr += itoa_add(ptr, ch, 0);
    ptr += str_add(ptr, " shutdown reason: ");

    // 理由コード選択
    uint8_t reason = (ch == 2) ? shutdown_reason_2ch : shutdown_reason_1ch;

    switch (reason) {
        case OVER_100A:
            ptr += str_add(ptr, "over 100A : ADC value=");
            ptr += itoa_add(ptr,
                            (ch == 2) ? adc_value_curr_2ch : adc_value_curr_1ch,
                            0);
            break;
        case TON_TOFF:
            ptr += str_add(ptr, "ton-toff exceed : sigma=");
            ptr += itoa_add(ptr,
                            (ch == 2) ? sigma_ton_toff_2ch : sigma_ton_toff_1ch,
                            3);
            break;
        case TJMAX:
            ptr += str_add(ptr, "TjMax exceed : Tjmax=");
            ptr += itoa_add(ptr,
                            (ch == 2) ? tjmax_2ch : tjmax_1ch,
                            2);
            break;
        default:
            ptr += str_add(ptr, "unknown");
            break;
    }

    ptr += str_add(ptr, "\r\n");

    HAL_UART_Transmit_DMA(&huart1, (uint8_t*)buf, strlen(buf));
}

// 既存呼び出し用マクロ（引数でチャネル指定可能）
// do_shutdown_1ch / 2ch からは send_shutdown_reason(1 or 2) と呼べる
#define send_shutdown_reason(ch) send_shutdown_reason_ch(ch)
#endif	// DEBUG

static inline bool ton_toff_judge_1ch(void) {
	/*
	 * 電流平均値を用いた ton-toff溶断特性処理 (1ms周期なので1000倍評価)
	 * 閾値を超えたら即時　shutdown処理へ
	 */
	// この計算は約2.5secで終わる
	if (adc_average_curr_1ch >= ADC_CURR_ON_MIN) {	// ton時
		uint32_t x = adc_average_curr_1ch;			// 次の計算用に32bitでコピー
		uint32_t term = (x * x) / k_curr32;		// 32bitで計算 (64bit除算は劇遅なので)
		sigma_ton_toff_1ch += (uint64_t)term;		// 結果だけ64bitで加算

		// 電流累積判定において SHUTDOWNの閾値超えたら、即時shutdown処理へ
		if (sigma_ton_toff_1ch > TON_TOFF_THRESHOLD_MULTI) {
			shutdown_reason_1ch = TON_TOFF;
			return true;
		}

	} else if (adc_average_curr_1ch < ADC_CURR_OFF_MAX) {  // toff時(zero含む)
		if (sigma_ton_toff_1ch >= TOFF_COEF_MULTI) {
			sigma_ton_toff_1ch -= TOFF_COEF_MULTI;	// 12 x MULTI
		} else {
			sigma_ton_toff_1ch = 0;
		}
	}
	return false;
}

static inline bool ton_toff_judge_2ch(void) {
	/*
	 * 電流平均値を用いた ton-toff溶断特性処理 (1ms周期なので1000倍評価)
	 * 閾値を超えたら即時　shutdown処理へ
	 */
	// この計算は約2.5secで終わる
	if (adc_average_curr_2ch >= ADC_CURR_ON_MIN) {	// ton時
		uint32_t x = adc_average_curr_2ch;			// 次の計算用に32bitでコピー
		uint32_t term = (x * x) / k_curr32;		// 32bitで計算 (64bit除算は劇遅なので)
		sigma_ton_toff_2ch += (uint64_t)term;		// 結果だけ64bitで加算

		// 電流累積判定において SHUTDOWNの閾値超えたら、即時shutdown処理へ
		if (sigma_ton_toff_2ch > TON_TOFF_THRESHOLD_MULTI) {
			shutdown_reason_2ch = TON_TOFF;
			return true;
		}

	} else if (adc_average_curr_2ch < ADC_CURR_OFF_MAX) {  // toff時(zero含む)
		if (sigma_ton_toff_2ch >= TOFF_COEF_MULTI) {
			sigma_ton_toff_2ch -= TOFF_COEF_MULTI;	// 12 x MULTI
		} else {
			sigma_ton_toff_2ch = 0;
		}
	}
	return false;
}


// 高速化前の処理はこれ。
// if (adc_average_temp > 1505) {	// V >= 1.213V (-20 °C ～ 40°C)
// 	average_temp_celcius = map(adc_average_temp, 1505, 4095, 400, -330);
// y = 400 - (x-1505)*(730/2590); 大きいほうの計算式
// } else {  // V< 1.213 (40°C ～ 100°C)
// y = 1200 - x * (800/1505);  小さい方の計算式
// 	average_temp_celcius = map(adc_average_temp, 0, 1505, 1200, 400);
// }
static inline int16_t temp_adc_to_c10_fast(uint16_t x) {
	// 係数は以下を Q16 (65536倍) して floor したもの (16bitシフト用)
	// 800/1505 * 65536 = 34836.41... → 34836 // 小さい方
	// 730/2590 * 65536 = 18471.53... → 18471 // 大きい方
	const uint32_t M_LOW = 34836u;	 // ≈ 800/1505  in Q16 (floor)
	const uint32_t M_HIGH = 18471u;	 // ≈ 730/2590  in Q16 (floor)

	if (x > 1505u) {
		// y = 400 - (x-1505) * (730/2590)
		uint32_t dx = (uint32_t)(x - 1505u);	// 0..2590
		uint32_t term = (dx * M_HIGH) >> 16;	// floor
		return (int16_t)(400 - (int32_t)term);	// 32bit計算してから16bitへ
	} else {
		// y = 1200 - x * (800/1505)
		uint32_t term = ((uint32_t)x * M_LOW) >> 16;  // floor
		return (int16_t)(1200 - (int32_t)term);
	}
}

// tj = ceil( (I^2 * 125000) / 4096 / 4096 )
// 4096=2^12 なので /4096/4096 == /2^24 == >>24
// さらに「高め（安全側）」にするため切り上げ：ceil(x/2^24) = (x + 2^24 - 1) >> 24
// tj from current:
// - ADC assumed 12bit (0..4095)
// - normalized by 4096 (=2^12) for speed
// - ceil division to keep safety margin (never underestimate)
static inline uint32_t tj_from_curr_4096_ceil(uint16_t adc_average_curr) {
	uint32_t I = (uint32_t)adc_average_curr;  // 0..4095
	uint32_t I2 = I * I;					  // 0..16,769,025 (32bit OK)

	uint64_t prod = (uint64_t)I2 * 125000u;	 // 125000 = 100*50*25

	// return (uint32_t)((prod + ((1ull << 24) - 1ull)) >> 24);
	return (uint32_t)((prod + (UINT64_C(1) << 24) - UINT64_C(1)) >> 24);
}

/***************************************
 * 温度による判定
 * サーミスタのAD値から温度を換算する(一次関数map)
 * 換算値が一定温度を超えたらカウントする
 * adc_average_tempから 温度をmapで換算する(直線補完)
 ***************************************/
static inline bool tjmax_judge_1ch(void) {
	average_temp_celcius = temp_adc_to_c10_fast(adc_average_temp);
	/**************************
	 * ジャンクション温度による制御
	 * 100倍値で計算
	 ***************************/
	tjmax_1ch = tj_from_curr_4096_ceil(adc_average_curr_1ch);
	tjmax_1ch += (int32_t)average_temp_celcius * 10;  // *100/10 → *10

	// tjmax = (uint64_t)adc_average_curr * (uint64_t)adc_average_curr * 100 * 50 * 25 / 4095 / 4095;
	// tjmax = tjmax + average_temp_celcius * 100 / 10;


	if (tjmax_1ch >= CELSIUS_THRESHOLD_TJMAX) {
		shutdown_reason_1ch = TJMAX;
		return true;  // TjMax判定 = 遮断条件満たした
	} else
		return false;
}

static inline bool tjmax_judge_2ch(void) {
	average_temp_celcius = temp_adc_to_c10_fast(adc_average_temp);
	/**************************
	 * ジャンクション温度による制御
	 * 100倍値で計算
	 ***************************/
	tjmax_2ch = tj_from_curr_4096_ceil(adc_average_curr_2ch);
	tjmax_2ch += (int32_t)average_temp_celcius * 10;  // *100/10 → *10

	// tjmax = (uint64_t)adc_average_curr * (uint64_t)adc_average_curr * 100 * 50 * 25 / 4095 / 4095;
	// tjmax = tjmax + average_temp_celcius * 100 / 10;

	if (tjmax_2ch >= CELSIUS_THRESHOLD_TJMAX) {
		shutdown_reason_2ch = TJMAX;
		return true;  // TjMax判定 = 遮断条件満たした
	} else
		return false;
}


// CH指定をしてADCを1CHだけ読む関数。inlineにしてやや高速化
// ADC_Start()を除きレジスタ直接アクセスで高速化。
// HALを使うなら下記二つだが遅い。
// HAL_ADC_PollForConversion(&hadc, 1);
// return (uint16_t)HAL_ADC_GetValue(&hadc);
static inline uint16_t adc_read_chsel(uint32_t chsel_bit) {
	ADC1->CHSELR = chsel_bit;
	HAL_ADC_Start(&hadc);
	while ((ADC1->ISR & ADC_ISR_EOC) == 0);	 // AD変換終了待ち
	return (uint16_t)ADC1->DR;				 // データ読み出し
}


// ---- デバウンス付き入力読み取り ----
// static inline GPIO_PinState debounce_read(GPIO_TypeDef* port, uint16_t pin,
//                                           uint32_t now_ms, DebounceState* st)
// {
//     GPIO_PinState raw = HAL_GPIO_ReadPin(port, pin);

//     if (raw != st->last_raw) {
//         st->last_raw = raw;
//         st->last_change_ms = now_ms;
//     }

//     if ((now_ms - st->last_change_ms) >= SW_DEBOUNCE_MS) {
//         st->stable = st->last_raw;
//     }

//     return st->stable;
// }

static inline bool update_switch_state_ma(
        GPIO_TypeDef* port,
        uint16_t pin,
        SwState2* st)
{
    uint8_t bit = (HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET) ? 1u : 0u;

    // 1) 連続カウント
    if (bit) {
        if (st->on_cnt < SW_CNT_SAT) st->on_cnt++;
        st->off_cnt = 0;
    } else {
        if (st->off_cnt < SW_CNT_SAT) st->off_cnt++;
        st->on_cnt = 0;
    }

    // 2) 窓内High数を更新（移動平均の“sum”だけ持つ）
    // uint16_t sum_high = MovingAverageBit_Update(&st->ma, bit);
	(void)MovingAverageBit_Update(&st->ma, bit);
	uint16_t sum_high = st->ma.sum;   // ← 窓内High個数(0..SW_MA_N)を確実に使う

    // 3) 確定判定（ヒステリシス + 連続条件）
    //    立ち上がり中はcountが小さいので、必要なら条件を調整
    if (st->ma.count >= SW_MA_N) {
        if (!st->sw_on) {
            // OFF→ON: 窓内Highが十分多い AND 直近連続Highも満たす
            if ((sum_high >= SW_ON_SUM_TH) && (st->on_cnt >= SW_ON_CONSEC)) {
                st->sw_on = true;
            }
        } else {
            // ON→OFF: 窓内Highが少ない(=Lowが多い) AND 直近連続Lowも満たす
            if ((sum_high <= SW_OFF_SUM_TH) && (st->off_cnt >= SW_OFF_CONSEC)) {
                st->sw_on = false;
            }
        }
    }

    return st->sw_on;
}


static inline void SwState2_InitWithRaw(SwState2* st, bool initHigh)
{
    memset(st, 0, sizeof(*st));
    MovingAverageBit_Init(&st->ma);

    uint8_t bit = initHigh ? 1u : 0u;

    // 起動時点の生値で窓を満杯にしてスタート（初期の揺れ低減）
    for (uint16_t i = 0; i < SW_MA_N; i++) {
        (void)MovingAverageBit_Update(&st->ma, bit);
    }

    st->sw_on = initHigh;

    // 連続条件も起動時点で矛盾しない値に（お好みで）
    if (initHigh) {
        st->on_cnt  = SW_ON_CONSEC;
        st->off_cnt = 0;
    } else {
        st->off_cnt = SW_OFF_CONSEC;
        st->on_cnt  = 0;
    }
}

// ---- FET出力（出力は必ずこの関数経由：一本化） ----
static inline void apply_fet_1ch(bool on)
{
    fet_on_1ch = on;
    HAL_GPIO_WritePin(FET_PIN_1ch, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

// static inline void apply_fet_2ch(bool on)
// {
//     fet_on_2ch = on;
//     HAL_GPIO_WritePin(FET_PIN_2ch, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
// }


static inline void pwm_start(FetPwmCtrl *p)
{
    if (!p->pwm_running) {
        HAL_TIM_PWM_Start(p->htim, p->channel);
        p->pwm_running = true;
    }
}

static inline void pwm_stop(FetPwmCtrl *p)
{
    if (p->pwm_running) {
        HAL_TIM_PWM_Stop(p->htim, p->channel);
        p->pwm_running = false;
    }
}

static inline void pwm_set_duty(FetPwmCtrl *p, uint16_t duty)
{
    __HAL_TIM_SET_COMPARE(p->htim, p->channel, duty);
    p->duty = duty;
}


static inline void fet_pwm_apply_1ch(bool enable, uint16_t duty)
{
    if (!enable) {
        pwm_stop(&fet_pwm_1ch);
        apply_fet_1ch(false);   // GPIO Low（保険）
        return;
    }

    // enable == true
    apply_fet_1ch(true);        // ゲート有効
    pwm_set_duty(&fet_pwm_1ch, duty);
    pwm_start(&fet_pwm_1ch);
}

// shutdown処理を関数化して、goto をやめる
static inline void do_shutdown_1ch(uint8_t reason)
{
    shutdown_1ch = true;
    shutdown_reason_1ch = reason;

    pwm_stop(&fet_pwm_1ch);
    apply_fet_1ch(false);

#ifdef DEBUG
    send_shutdown_reason(1);
#endif
}


static inline void do_shutdown_2ch(uint8_t reason)
{
    shutdown_2ch      = true;
    shutdown_reason_2ch = reason;
    fet_on_2ch        = false;
    HAL_GPIO_WritePin(FET_PIN_2ch, GPIO_PIN_RESET);
#ifdef DEBUG
    send_shutdown_reason(2);
#endif
}

// 各種初期化
void app_setup() {
	// 外部WDGを使う? 1:使う, 0:使わない
#if WDG_EXTERNAL == 1
	HAL_GPIO_WritePin(WDG_INH_PIN, GPIO_PIN_RESET);	 // WINH --> LOW
#else
	HAL_GPIO_WritePin(WDG_INH_PIN, GPIO_PIN_SET);  // WINH --> HIGH
#endif

	// 移動平均構造体の初期化(zero クリア) 構造が異なるので関数を分けた
	MovingAverageTemp_Init(&ma_temp);  // 2のべき乗版
	MovingAverageCurr_Init(&ma_curr_1ch);  // 2のべき乗版
	
	MovingAverageCurr_Init(&ma_curr_2ch);  // 2のべき乗版

	// ADCキャリブレーションも各chで分けてあげる
	HAL_ADCEx_Calibration_Start(&hadc);
	HAL_TIM_Base_Start_IT(&htim14);


    // 起動直後は必ずFET OFF（最重要：勝手ON防止）
	
    pwm_stop(&fet_pwm_1ch);
    fet_pwm_1ch.duty = 0;

    apply_fet_1ch(false);
    // apply_fet_2ch(false);

    // ============================================================================
    // NeoPixel初期化
    // ============================================================================
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    
    // NeoPixelピン設定
    GPIO_InitStruct.Pin = GPIO_PIN_5;          // PA5
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    
    // GPIOA クロック有効化（必須）
    __HAL_RCC_GPIOA_CLK_ENABLE();
    
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
    
    // PA5を初期状態（LOW）にセット
    NEO_PIN_RESET();
    HAL_Delay(1);  // 安定化待ち
    
    // NeoPixル全クリア＆初期表示
    neo_clear_all();
    neo_set_drl();  // 起動時はDRL点灯

	GPIO_PinState raw1 = HAL_GPIO_ReadPin(SW1_GPIO_Port, SW1_Pin);
	SwState2_InitWithRaw(&sw1, (raw1 == GPIO_PIN_SET));

	GPIO_PinState raw2 = HAL_GPIO_ReadPin(SW2_GPIO_Port, SW2_Pin);
	SwState2_InitWithRaw(&sw2, (raw2 == GPIO_PIN_SET));
    // 起動直後のスイッチ状態でデバウンス状態を初期化
    // （起動直後の誤判定を減らす）
    // uint32_t now_ms = HAL_GetTick();
    // sw1_db.last_raw = sw1_db.stable = HAL_GPIO_ReadPin(SW1_GPIO_Port, SW1_Pin);
    // sw2_db.last_raw = sw2_db.stable = HAL_GPIO_ReadPin(SW2_GPIO_Port, SW2_Pin);
    // sw1_db.last_change_ms = now_ms;
    // sw2_db.last_change_ms = now_ms;

}

/* メインループ
 * あとは、演算結果の判定をできるだけ早くするために優先度をつける
 * labelとgoto文で構成したが、ループ途中で条件抜けして共通処理したり、
 * それ以外の共通処理を記述するにはこの方式が見やすい。gotoで後ろへの戻りは厳禁
 */
void app_loop() {
    static uint32_t last_us = 0;
    uint32_t now_us = tick_us;
    uint32_t now_ms = HAL_GetTick();

	GPIOF->BSRR = GPIO_PIN_0;  // メインループdebug用 (PA0, DEBUG1)

    // スイッチ状態（デバウンス後）
    // High=ON / Low=OFF（仕様どおり）
    // bool sw1_on = (debounce_read(SW1_GPIO_Port, SW1_Pin, now_ms, &sw1_db) == GPIO_PIN_SET);
    // bool sw2_on = (debounce_read(SW2_GPIO_Port, SW2_Pin, now_ms, &sw2_db) == GPIO_PIN_SET);

	bool sw1_on = update_switch_state_ma(SW1_GPIO_Port, SW1_Pin, &sw1);
	// bool sw2_on = update_switch_state_ma(SW2_GPIO_Port, SW2_Pin, &sw2);
    // 最小仕様：SW=ONならFET ON / SW=OFFならFET OFF（各ch独立）
	// スイッチがONしていて、かつ、安全なときだけ（shutdownしていない）ONしてよいという意味のコード

    // ============================================================================
    // NeoPixel制御（スイッチ状態に基づき更新）
    // ============================================================================
    bool sw2_on = update_switch_state_ma(SW2_GPIO_Port, SW2_Pin, &sw2);
    neo_update_mode(sw1_on, sw2_on);
    neo_update_display();

	bool fet_enable_1ch = (sw1_on && !shutdown_1ch);
	fet_pwm_apply_1ch(fet_enable_1ch, 4800);

	// ADC読み取り・100A判定・平均化は、SW状態に関係なく常に行う（sw移動平均化のため）
	// 意図的にADC_CHSELR_CHSEL4を直接指定している。shutdown判定をパっと見たいため
		adc_value_curr_1ch = adc_read_chsel(ADC_CHSELR_CHSEL4);

		// 1chがshutdownでも2chは動かしたいので、ここでreturnしない

		if (adc_value_curr_1ch >= ADC_CURR_100A_THRESHOLD) {

			bool over100 = true;

			// 2回目～N回目を追加で確認
			for (uint8_t i = 1; i < N_100A_CHECK; i++) {

				uint16_t v = adc_read_chsel(ADC_CHSELR_CHSEL4);

				if (v < ADC_CURR_100A_THRESHOLD) {
					over100 = false;
					break;   // 途中で下回ったら即中断
				}
			}

			if (over100) {
				do_shutdown_1ch(OVER_100A);
				// shutdown後なので、このループ内でこれ以上処理しないのが安全
			}

		}

		// ここで移動平均
		adc_average_curr_1ch = MovingAverageCurr_Update(&ma_curr_1ch, adc_value_curr_1ch);
	
	//2chのメインループ開始	
	// if (fet_enable_2ch) {

	// 	//2chの強制シャットダウンロジック
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);					// 電流値 PA4
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;	// 1回目
	// 	#if N_100A_CHECK >= 10
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 9
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 8
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 7
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 6
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 5
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 4
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 3
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif
	// 	#if N_100A_CHECK >= 2
	// 	adc_value_curr_2ch = adc_read_chsel(ADC_CHSELR_CHSEL4);
	// 	if (adc_value_curr_2ch <= ADC_CURR_100A_THRESHOLD) goto NOT_OVER_100A_2ch;
	// 		#endif

	// 		// ここに来たら「N回連続で100A超え」＝即時シャット条件成立
	// 		do_shutdown_2ch(OVER_100A);   // ← goto ではなく shutdown処理関数を呼ぶ

	// 	NOT_OVER_100A_2ch:
	// 		// ノーマルモード
	// 		// 電流はなるべく高速で平均計算する(2のべき乗版)
	// 		adc_average_curr_2ch = MovingAverageCurr_Update(&ma_curr_2ch, adc_value_curr_2ch);
	// 		}

		GPIOF->BRR = GPIO_PIN_0;  // メインループdebug用 (PA0, DEBUG1)

		
	// ここからTIMの処理（1ms周期）
if (now_us != last_us) {
    last_us = now_us;

    WDG_Feed();

    // ===== 温度更新 =====
    adc_value_temp = adc_read_chsel(ADC_CHSELR_CHSEL3);
    adc_average_temp = MovingAverageTemp_Update(&ma_temp, adc_value_temp);

    // ==================================================
    // ton-toff / tjmax 判定 → 即遮断
    // ==================================================

    // ---- 1ch ----
	if (!shutdown_1ch) {

	// 	// スイッチOFFの時に進む。
		if (!sw1_on) {
			// 電流0と更新し、ton-toffの減衰処理だけ行う。
			adc_average_curr_1ch = 0;

			// ton-toff は OFF側減衰のみ
			ton_toff_judge_1ch();

			// 温度は実測どおり更新（0にしない）
			tjmax_judge_1ch();   // 判定しない
    } else
	// SW ON時だけ遮断判定
     if (ton_toff_judge_1ch()) {
            shutdown_1ch = true;
            shutdown_reason_1ch = TON_TOFF;
            apply_fet_1ch(false);
        }
        else if (tjmax_judge_1ch()) {
            shutdown_1ch = true;
            shutdown_reason_1ch = TJMAX;
            apply_fet_1ch(false);
        }	
    }


    // ---- 2ch ----
    // if (!shutdown_2ch) {
    
	// 	if (!sw2_on) {
	// 		adc_average_curr_2ch = 0;
	// 		ton_toff_judge_2ch();
	// 		tjmax_judge_2ch();
    // } else
    // if (ton_toff_judge_2ch()) {
    //         shutdown_2ch = true;
    //         shutdown_reason_2ch = TON_TOFF;
    //         apply_fet_2ch(false);   // ★即遮断
    //     }
    //     else if (tjmax_judge_2ch()) {
    //         shutdown_2ch = true;
    //         shutdown_reason_2ch = TJMAX;
    //         apply_fet_2ch(false);   // ★即遮断
    //     }
    // }


	//  UART出力周期制御
	#ifdef DEBUG
		static uint32_t uart_timer_ms = 0;
		if (now_ms - uart_timer_ms >= UART_INTERVAL_MS) {
			uart_timer_ms = now_ms;
			format_and_send();	// 転送はDMAのためCPUは使わない。データ準備はCPU使う
		}
	#endif

		// LED点滅処理
		static uint32_t heartbeat_timer_ms = 0;
		if (now_ms - heartbeat_timer_ms >= HEARTBEAT_INTERVAL_MS) {
			heartbeat_timer_ms = now_ms;
			GPIOA->ODR ^= GPIO_PIN_7;  // PA7 (LED) のtoggle (高速版)
									// HAL_GPIO_TogglePin(LED_PIN);
		}
		return;	 // main loop終了

	// 	どれかの条件が成立したときに共通してshutdown処理を行う
	//  こういう処理は gotoとlabelの構造で制御するのがベスト
		// SHUTDOWN_1ch:
		// 	shutdown_1ch = true;
		// 	fet_on_1ch = false;
		// 	HAL_GPIO_WritePin(FET_PIN_1ch, GPIO_PIN_RESET);
		// #ifdef DEBUG
		// 	send_shutdown_reason();
		// #endif
		// 	goto END;

		// SHUTDOWN_2ch:
		// 	shutdown_2ch = true;
		// 	fet_on_2ch = false;
		// 	HAL_GPIO_WritePin(FET_PIN_2ch, GPIO_PIN_RESET);
		// #ifdef DEBUG
		// 	send_shutdown_reason();
		// #endif
		// 	goto END;

		// END:
		// 	return;
	}
}
