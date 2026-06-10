#include "utils.h"

#include <stdint.h>
#include <string.h>

#include "params.h"
#include "main.h"

// 移動平均の計算を初期化する関数
// 2のべき乗に限定した初期化
void MovingAverageCurr_Init(MovingAverageCurr* ma) {
	ma->head = 0;
	ma->count = 0;
	ma->sum = 0;
}
void MovingAverageTemp_Init(MovingAverageTemp* ma) {
	ma->head = 0;
	ma->count = 0;
	ma->sum = 0;
}
void MovingAverageBit_Init(MovingAverageBit* ma)
{
    ma->head  = 0;
    ma->count = 0;
    ma->sum   = 0;
    // dataはcount==0の間参照しないので memset不要（必要ならしてもOK）
}


// 2のべき乗に限定した高速版
uint16_t MovingAverageCurr_Update(MovingAverageCurr* ma, uint16_t newData) {
	if (ma->count < MA_CURR_N) {
		// 立ち上がり
		ma->data[ma->head] = newData;
		ma->sum += (uint32_t)newData;
		ma->count++;
	} else {
		// 満杯後（差分更新）
		uint16_t old = ma->data[ma->head];
		ma->data[ma->head] = newData;
		ma->sum = ma->sum - (uint32_t)old + (uint32_t)newData;
	}

	// head更新（& マスクで最速）
	ma->head = (uint8_t)((ma->head + 1) & MA_CURR_MASK);

	// 出力
	if (ma->count >= MA_CURR_N) {
		// 満杯後はシフト（除算なし）
		return (uint16_t)(ma->sum >> MA_CURR_SHIFT);
	} else {
		// 立ち上がりのみ除算
		return (uint16_t)(ma->sum / (uint32_t)ma->count);
	}
}

// 2のべき乗に限定した高速版
uint16_t MovingAverageTemp_Update(MovingAverageTemp* ma, uint16_t newData) {
	if (ma->count < MA_TEMP_N) {
		// 立ち上がり
		ma->data[ma->head] = newData;
		ma->sum += (uint32_t)newData;
		ma->count++;
	} else {
		// 満杯後（差分更新）
		uint16_t old = ma->data[ma->head];
		ma->data[ma->head] = newData;
		ma->sum = ma->sum - (uint32_t)old + (uint32_t)newData;
	}

	// head更新（& マスクで最速）
	ma->head = (uint8_t)((ma->head + 1) & MA_TEMP_MASK);

	// 出力
	if (ma->count >= MA_TEMP_N) {
		// 満杯後はシフト（除算なし）
		return (uint16_t)(ma->sum >> MA_TEMP_SHIFT);
	} else {
		// 立ち上がりのみ除算
		return (uint16_t)(ma->sum / (uint32_t)ma->count);
	}
}

// newBit: 0 or 1 を入れる
uint16_t MovingAverageBit_Update(MovingAverageBit* ma, uint8_t newBit)
{
    newBit = (newBit != 0u) ? 1u : 0u;

    if (ma->count < SW_MA_N) {
        // 立ち上がり
        ma->data[ma->head] = newBit;
        ma->sum += (uint16_t)newBit;
        ma->count++;
    } else {
        // 満杯後（差分更新）
        uint8_t old = ma->data[ma->head];
        ma->data[ma->head] = newBit;
        ma->sum = (uint16_t)(ma->sum - (uint16_t)old + (uint16_t)newBit);
    }

    ma->head = (uint8_t)((ma->head + 1u) & SW_MA_MASK);

    // 戻り値は「窓内High数」（平均値が欲しければ別途 shift/div）
    return ma->sum;
}

#ifdef DEBUG
// 整数値を文字列に変換してコピー。小数点以下の桁数を指定できる (64bit値)
uint32_t itoa_add(char* s, int64_t n, uint8_t decimal_places) {
	// uint32_t itoa_add(char* s, int32_t n, uint8_t decimal_places) {
	// decimal_places = 0;
	uint32_t i = 0;
	uint32_t start, end;
	char temp;
	int64_t sign = n;

	// 入力値が負の場合の処理
	if (n < 0) {
		n = -n;
	}

	// ゼロの場合の特殊処理
	if (n == 0) {
		s[i++] = '0';
		if (decimal_places > 0) {
			s[i++] = '.';
			for (uint8_t j = 0; j < decimal_places; j++) {
				s[i++] = '0';
			}
		}
		s[i] = '\0';
		return i;
	}

	// 小数点以下の桁数が入力値の桁数より多い場合のゼロ埋め
	while (n > 0 && i < decimal_places) {
		s[i++] = (n % 10) + '0';
		n /= 10;
	}

	// 小数点以下の桁数が指定されている場合に小数点文字を挿入
	if (decimal_places > 0) {
		s[i++] = '.';
	}

	// 小数点以上の桁数を変換
	if (n == 0) {
		s[i++] = '0';
	} else {
		while (n > 0) {
			s[i++] = (n % 10) + '0';
			n /= 10;
		}
	}

	// 負の数だった場合はマイナス記号を追加
	if (sign < 0) {
		s[i++] = '-';
	}

	s[i] = '\0';

	// 文字列を反転
	for (start = 0, end = i - 1; start < end; start++, end--) {
		temp = s[start];
		s[start] = s[end];
		s[end] = temp;
	}

	return i;
}

// 固定文字列をコピー(最後はNULL)、コピーした文字数を返す
uint32_t str_add(char* ptr, const char* s) {
	strcpy(ptr, s);
	return (strlen(s));
}
#endif	// DEBUG

// map関数
int32_t map(int32_t x, int32_t in_min, int32_t in_max, int32_t out_min, int32_t out_max) {
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// limit付 map関数
int32_t map_limit(int32_t x, int32_t in_min, int32_t in_max, int32_t out_min, int32_t out_max) {
	if (x <= in_min) return out_min;  // 下限以下なら out_min
	if (x >= in_max) return out_max;  // 上限以上なら out_max

	// 範囲内なら線形変換
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// カスタムなError Handler関数 (main.cのError_Handlerから呼ばれる）
// ここに来るのは致命的なHAL系のErrorなので、この中でHAL関数がうまく動作するかは保証されない。
// HAL関数でまたError_Handlerが呼ばれたら、またここに来てしまうので無限ループになる。
// したがって、何もせず、即刻resetを掛けるのが最適と考える
void app_Error_Handler(void) {
	__disable_irq();					  // 割り込みを無効化
	for (uint32_t i = 0; i < 100; i++) {  // 5秒間チカチカ
		// HAL_IWDG_Refresh(&hiwdg);
		HAL_GPIO_TogglePin(LED_PIN);
		HAL_Delay(50);
	}
	NVIC_SystemReset();	 // 全体リセット
}
