#ifndef DND_PARTY_H
#define DND_PARTY_H

#include <stdbool.h>
#include <stddef.h>

enum { PARTY_SIZE = 3 };

/*
 * 简化后的伤害类型：
 * - 斩击 / 打击：物理伤害，受目标防御影响
 * - 法术：魔法伤害，受目标魔抗影响
 */
typedef enum {
    DAMAGE_SLASH,
    DAMAGE_BLUNT,
    DAMAGE_SPELL
} DamageType;

/*
 * 角色核心数值（已移除未使用的技能表、SP 与声望字段，保留的每一项都参与战斗计算）。
 * 所有数值均须落在 [0, 99]，由 character_stats_valid() 在初始化时校验。
 */
typedef struct {
    const char *name;
    DamageType damage_type; /* 攻击时的伤害类型 */
    int hp;                 /* 生命值 */
    int defense;            /* 防御：物理减伤，高出过多时触发反噬 */
    int magic_resist;       /* 魔抗：法术伤害除数，99 时免疫并反弹 */
    int strength;           /* 力量：物理攻击基础伤害 */
    int speed;              /* 速度：大顶堆先攻排序的第一关键字 */
    int magic;              /* 魔力：法术攻击基础伤害 */
    int luck;               /* 幸运：同速时的第二关键字与跨队掷骰概率 */
} Character;

typedef struct {
    Character members[PARTY_SIZE];
} Party;

bool character_stats_valid(const Character *character);
bool party_init(Party *party);
const char *damage_type_text(DamageType type);

#endif
