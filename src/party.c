#include "party.h"

#include <stdbool.h>

/*
 * 冒险小队初始配置：
 * - 战士：高血高防，打击物理攻击
 * - 游侠：高速度高机动，斩击物理攻击
 * - 法师：法术攻击（使用魔力对抗目标魔抗），保留清晰的职业差异
 */
static const Character party_members[PARTY_SIZE] = {
    {
        .name = "战士", .damage_type = DAMAGE_BLUNT,
        .hp = 34, .defense = 6, .magic_resist = 4,
        .strength = 9, .speed = 6, .magic = 0, .luck = 30
    },
    {
        .name = "游侠", .damage_type = DAMAGE_SLASH,
        .hp = 28, .defense = 4, .magic_resist = 3,
        .strength = 8, .speed = 12, .magic = 0, .luck = 45
    },
    {
        .name = "法师", .damage_type = DAMAGE_SPELL,
        .hp = 24, .defense = 2, .magic_resist = 6,
        .strength = 0, .speed = 9, .magic = 12, .luck = 60
    }
};

static bool stat_in_range(int value)
{
    return value >= 0 && value <= 99;
}

bool character_stats_valid(const Character *character)
{
    if (character->name == NULL) {
        return false;
    }
    return stat_in_range(character->hp) &&
           stat_in_range(character->defense) &&
           stat_in_range(character->magic_resist) &&
           stat_in_range(character->strength) &&
           stat_in_range(character->speed) &&
           stat_in_range(character->magic) &&
           stat_in_range(character->luck);
}

bool party_init(Party *party)
{
    for (size_t index = 0; index < PARTY_SIZE; ++index) {
        if (!character_stats_valid(&party_members[index])) {
            return false;
        }
        party->members[index] = party_members[index];
    }
    return true;
}

const char *damage_type_text(DamageType type)
{
    switch (type) {
    case DAMAGE_SLASH:
        return "斩击";
    case DAMAGE_BLUNT:
        return "打击";
    case DAMAGE_SPELL:
        return "法术";
    }
    return "未知";
}
