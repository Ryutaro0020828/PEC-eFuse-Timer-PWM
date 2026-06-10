// ifndef PARAMS_Hとなぜつけるのか？
#ifndef PARAMS_H
#define PARAMS_H

// 両方とも0はあり。両方とも1は禁止だが、もし1/1設定でも破綻が無いように保険
#define WDG_INTERNAL \
	0  // 1:内部のWDGを使う (INHはWDG_EXTERNALの設定に任せる)
	   // 0:内部のWDGを使わない(INHはWDG_EXTERNALの設定に任せる)
#define WDG_EXTERNAL \
	1  // 1:外部のWDGを使う（INHをLOWにする）
	   // 0:外部のWDGを使わない(INHをHIGHにする)

#define N_100A_CHECK 2	 // 100A超の連続評価回数 (最大10)

#define UART_INTERVAL_MS 100	   // UART通信周期 (50ms)
#define HEARTBEAT_INTERVAL_MS 500  // heartbeat LEDの トグル周期 500msec
#define TIM4_PERIOD 1000		   // us単位

// ADC : 12bit (0V=0, 1.65V=2047 3.3V=4095)
#define ADC_CURR_ON_MIN 450	   // この値以上ならTON (110mV)
#define ADC_CURR_OFF_MAX 82	   // この値未満ならTOFF (20mV)
#define VC_DENOMINATOR 14	   // VC値を割る数(分母) Vc/2とするため7x2
#define TOFF_COEF 12		   // Toff時の引き算用に掛ける係数
#define TON_TOFF_THRESHOLD 60  // Sigma(Ton - Toff)の比較値

#define MA_CURR_N 16  // ← 1/2/4/8/16/32/64/128 ...（2のべき乗のみ）
#define MA_TEMP_N 16  // ← 1/2/4/8/16/32/64/128 ...（2のべき乗のみ）

// log2(N) をコンパイル時に求める（GCC/Clang）
#define MA_CURR_SHIFT (__builtin_ctz(MA_CURR_N))  // MA_N=16→4, 32→5
#define MA_TEMP_SHIFT (__builtin_ctz(MA_TEMP_N))
// headのラップ用マスク
#define MA_CURR_MASK (MA_CURR_N - 1)
#define MA_TEMP_MASK (MA_TEMP_N - 1)

#define ADC_CURR_100A_THRESHOLD 4080  // 100A以上判定閾値(4080/4095)

#define CELSIUS_THRESHOLD_CELCIUS 450  // 起動時に評価してSTOPモードキープかどうか判定(10倍値)
#define CELSIUS_THRESHOLD_TJMAX 15000  // 計算式で得たTjMAXがこの値を超えたらFET OFF(100倍値)

/////////////////////////////////////////////////////////////////////////////////////////////////
//
// ここから下は、変更しないこと
//
/////////////////////////////////////////////////////////////////////////////////////////////////

//  ---- スイッチ窓判定（2のべき乗）----
#define SW_MA_N        16u          // 窓幅（2のべき乗推奨：8/16/32...）
#define SW_MA_SHIFT     4u          // log2(N)  (N=16なら4)
#define SW_MA_MASK     (SW_MA_N-1u)

// 窓内High個数の閾値（ヒステリシス推奨）
#define SW_ON_SUM_TH    10u         // 例：16窓中10以上HighでON
#define SW_OFF_SUM_TH    6u         // 例：16窓中6以下HighでOFF

// 連続条件（“且つ連続して” の部分）
#define SW_ON_CONSEC     2u         // 直近2連続High以上でON遷移許可
#define SW_OFF_CONSEC    2u         // 直近2連続Low以上でOFF遷移許可

// 連続カウンタ飽和
#define SW_CNT_SAT       255u

#define N_PER_SEC (1000000 / TIM4_PERIOD)  // 1秒あたりのton等評価回数

// 浮動小数点演算を使わないため、整数での精度確保用に拡大100x100
// 精度確保用に拡大100x100(整数計算制約)
// #define MULTI 10000
// Toff時の引き算用係数 12x100x100??
// #define TOFF_COEF_MULTI (TOFF_COEF * MULTI)
#define TOFF_COEF_MULTI (TOFF_COEF * 1000)

// ton_toff 結果と比較する値は 60x100x100??
// #define TON_TOFF_THRESHOLD_MULTI (TON_TOFF_THRESHOLD * MULTI * N_PER_SEC)
#define TON_TOFF_THRESHOLD_MULTI (TON_TOFF_THRESHOLD * N_PER_SEC)

// GPIOの定義：GPIO名文字列にPort名、bit番号を組み合わせて定義するとHAL関数で便利
#define WDG_PIN GPIOA, GPIO_PIN_0  // PA0 Watch Dog Feed (pulse) out
#define WDG_PIN_PORT GPIOA
#define WDG_PIN_BIT GPIO_PIN_0

#define WDG_INH_PIN GPIOA, GPIO_PIN_2  // PA2 External WDG Inhibit (H:Inhibit, L:enable)
#define WDG_INH_PIN_PORT GPIOA
#define WDG_INH_PIN_BIT GPIO_PIN_2

// #define DEBUG1_PIN GPIOA, GPIO_PIN_4  // PA4 Debug (H/L) out
#define FET_PIN_1ch GPIOA, GPIO_PIN_6	  // PA6 FET On (H:On) out
#define FET_PIN_2ch GPIOA, GPIO_PIN_5    // PA5 FET On (H:On) out)

// 1ch スイッチ（PA1）
#define SW1_GPIO_Port GPIOA
#define SW1_Pin       GPIO_PIN_1   // 例：PA1

// 2ch スイッチ（PA14）
#define SW2_GPIO_Port GPIOA
#define SW2_Pin       GPIO_PIN_14   // 例：PA14

#define LED_PIN GPIOA, GPIO_PIN_7	  // PA7 LED (H:On) out

#define ADC_TIMEOUT 1  // ADCのタイムアウトは1msecとする
// #define TIM3_PERIOD_USER (ADC_INTERVAL_US - 1)	// 499 --> 500us割り込み, 249 ->250us

// ============================================================================
// NeoPixel制御パラメータ
// ============================================================================
#define NEO_PIXEL_PIN GPIOA, GPIO_PIN_5  // PA5 NeoPixel (WS2812B) output
#define NEO_PIXEL_COUNT 8                // LED数
#define NEO_PIXEL_LEFT_START  0          // 左側LED開始インデックス
#define NEO_PIXEL_LEFT_END    3          // 左側LED終了インデックス
#define NEO_PIXEL_RIGHT_START 4          // 右側LED開始インデックス
#define NEO_PIXEL_RIGHT_END   7          // 右側LED終了インデックス

// NeoPixel アニメーション周期 (ms)
#define NEO_ANIM_INTERVAL_MS  120        // フロー速度
#define NEO_HAZARD_BLINK_MS   500        // ハザード点滅周期
// #define UART_INTERVAL_COUNT (UART_INTERVAL_MS * 1000 / ADC_INTERVAL_US)
#define HEARTBEAT_INTERVAL_COUNT (HEARTBEAT_INTERVAL_MS * 1000 / ADC_INTERVAL_US)

// STM32CubeMxで自動生成されたコードの値を上書きするため(pythonでの変数名置き換え必要)
// #define IWDG_RELOAD_USER 19			  // WDG TimeOut設定((この数値+1)/10 ms), 19-->2msec
// #define IWDG_RELOAD_USER 4000		  // WDG TimeOut設定((この数値+1)/10 ms), 19-->2msec
// #define TIM3_PRESCALER_USER 47		  // TIM3割り込み用基準CLOCK (48MHz / (この数値+1)=1MHz
#define UART1_BAUDRATE_USER 921600		  // UARTのbaudrate
#define TIM4_PERIOD_USER TIM4_PERIOD - 1  // us単位(設定値は周期-1)

#endif	// PARAMS_H