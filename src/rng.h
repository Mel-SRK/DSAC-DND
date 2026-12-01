#ifndef DND_RNG_H
#define DND_RNG_H

#include <stddef.h>
#include <stdint.h>

/*
 * 确定性伪随机数模块（线性同余法 LCG）。
 * 同一个初始种子在 Linux / Windows 上都会产生完全相同的序列，
 * 既用于伪随机生成地下城地图，也用于战斗中的先攻掷骰。
 */
uint32_t rng_next(uint32_t *state);

/* 返回 [0, bound - 1] 范围内的伪随机整数；bound 为 0 时返回 0。 */
size_t rng_range(uint32_t *state, size_t bound);

/* 返回 [1, 100] 范围内的伪随机整数，用于百分比判定。 */
int rng_percent(uint32_t *state);

#endif
