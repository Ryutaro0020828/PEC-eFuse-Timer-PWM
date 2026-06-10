#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>
#include <string.h>

#include "params.h"
#include "main.h"

// 移動平均の計算に必要なデータを保持する構造体
// sumのみは32bit必要だが、他は必要最低限としてRAM節約 & 高速化
// 移動平均の窓サイズは2のべき乗に固定
// 電流用と温度用で別の窓サイズにするために構造体から別定義とする
typedef struct {
	uint16_t data[MA_CURR_N];
	uint8_t head;	// 0 .. MA_CURR_N-1
	uint8_t count;	// 0 .. MA_CURR_N
	uint32_t sum;
} MovingAverageCurr;

typedef struct {
	uint16_t data[MA_TEMP_N];
	uint8_t head;	// 0 .. MA_TEMP_N-1
	uint8_t count;	// 0 .. MA_TEMP_N
	uint32_t sum;
} MovingAverageTemp;

// スイッチ(0/1)専用の移動平均：2のべき乗N限定
typedef struct {
    uint8_t  head;     // 次に書く位置
    uint8_t  count;    // 立ち上がり用（0..N）
    uint16_t sum;      // 窓内High数（0..N）
    uint8_t  data[SW_MA_N]; // 0/1履歴（N個）
} MovingAverageBit;

// 移動平均の計算を初期化する関数
void MovingAverageCurr_Init(MovingAverageCurr* ma);	 // 2のべき乗版
void MovingAverageTemp_Init(MovingAverageTemp* ma);	 // 2のべき乗版
void MovingAverageBit_Init(MovingAverageBit* ma);	 // 2のべき乗版

// 新しいデータを追加し、移動平均を計算する関数
uint16_t MovingAverageCurr_Update(MovingAverageCurr* ma, uint16_t newData);
uint16_t MovingAverageTemp_Update(MovingAverageTemp* ma, uint16_t newData);
uint16_t MovingAverageBit_Update(MovingAverageBit* ma, uint8_t newData);

// 直線補完関数 (すべて整数演算)　負の計算も可能
int32_t map(int32_t x, int32_t in_min, int32_t in_max, int32_t out_min, int32_t out_max);
int32_t map_limit(int32_t x, int32_t in_min, int32_t in_max, int32_t out_min, int32_t out_max);

#ifdef DEBUG
// 整数値を文字列に変換してコピー。コピーした文字数を返す // 正負対応、小数点表示付き
uint32_t itoa_add(char* s, int64_t n, uint8_t decimal_places);
// uint32_t itoa_add(char* s, int32_t n, uint8_t decimal_places);
// 固定文字列をコピー(最後はNULL)、コピーした文字数を返す
uint32_t str_add(char* ptr, const char* s);
#endif	// DEBUG

#endif	// UTILS_H