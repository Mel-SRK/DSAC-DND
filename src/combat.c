#include "combat.h"

#include "rng.h"

#include <stdbool.h>

static bool is_party(size_t actor_id)
{
    return actor_id < PARTY_SIZE;
}

Character *combat_actor(Combat *combat, size_t actor_id)
{
    if (is_party(actor_id)) {
        return &combat->party->members[actor_id];
    }
    return &combat->monsters[actor_id - PARTY_SIZE];
}

static void apply_damage(Character *target, int amount)
{
    if (amount <= 0) {
        return;
    }
    target->hp -= amount;
    if (target->hp < 0) {
        target->hp = 0;
    }
}

/*
 * 物理伤害（斩击 / 打击）：
 * - 攻击 > 防御：扣血 = 攻击 - 防御
 * - 防御高出攻击 51~70：反噬差值的一半；高出 >= 71：反噬 70%
 */
static int physical_damage(int power, int defense, int *recoil)
{
    if (power > defense) {
        return power - defense;
    }
    int gap = defense - power;
    if (gap >= 71) {
        *recoil = gap * 7 / 10;
    } else if (gap >= 51) {
        *recoil = gap / 2;
    }
    return 0;
}

/*
 * 法术伤害：
 * - 魔抗 0：全额伤害
 * - 魔抗 1~98：伤害 / 魔抗（向下取整）
 * - 魔抗 99：免疫，并由调用方计算反弹
 */
static int spell_damage(int power, int magic_resist)
{
    if (magic_resist >= 99) {
        return 0;
    }
    if (magic_resist <= 0) {
        return power;
    }
    return power / magic_resist;
}

/* 魔抗 99 的反弹伤害（反弹原法术伤害的 30%，只反弹一次）。 */
static int reflected_damage(int power, int actor_magic_resist)
{
    int reflected = power * 3 / 10;
    if (actor_magic_resist >= 99) {
        return 1;
    }
    if (actor_magic_resist <= 0) {
        return reflected;
    }
    return reflected / actor_magic_resist;
}

/* ===================== 数组二叉大顶堆：行动顺序调度 ===================== */

typedef struct {
    size_t ids[MAX_COMBATANTS];
    size_t count;
} OrderHeap;

/*
 * 大顶堆优先级比较：
 * 第一关键字：速度降序；第二关键字：幸运降序；第三关键字：编号升序（保证同队顺序稳定）。
 */
static bool acts_before(Combat *combat, size_t first, size_t second)
{
    const Character *left = combat_actor(combat, first);
    const Character *right = combat_actor(combat, second);
    if (left->speed != right->speed) {
        return left->speed > right->speed;
    }
    if (left->luck != right->luck) {
        return left->luck > right->luck;
    }
    return first < second;
}

/* 入堆（上浮 sift-up），单次时间复杂度 O(log n)。 */
static void heap_push(Combat *combat, OrderHeap *heap, size_t actor_id)
{
    size_t index = heap->count++;
    while (index > 0) {
        size_t parent = (index - 1) / 2;
        if (!acts_before(combat, actor_id, heap->ids[parent])) {
            break;
        }
        heap->ids[index] = heap->ids[parent];
        index = parent;
    }
    heap->ids[index] = actor_id;
}

/* 弹出堆顶（下沉 sift-down），单次时间复杂度 O(log n)。 */
static size_t heap_pop(Combat *combat, OrderHeap *heap)
{
    size_t first = heap->ids[0];
    size_t last = heap->ids[--heap->count];
    size_t index = 0;
    while (2 * index + 1 < heap->count) {
        size_t child = 2 * index + 1;
        size_t right = child + 1;
        if (right < heap->count &&
            acts_before(combat, heap->ids[right], heap->ids[child])) {
            child = right;
        }
        if (!acts_before(combat, heap->ids[child], last)) {
            break;
        }
        heap->ids[index] = heap->ids[child];
        index = child;
    }
    heap->ids[index] = last;
    return first;
}

/* 幸运值 n 表示 n% 概率先手，99 视为必先。 */
static bool luck_wins(Combat *combat, size_t actor_id)
{
    int luck = combat_actor(combat, actor_id)->luck;
    if (luck >= 99) {
        return true;
    }
    return rng_percent(combat->random_state) <= luck;
}

/*
 * 对“同速度且同幸运”的一段区间做跨队先攻裁决：
 * 大顶堆弹出后队员编号小于怪物，因此队员全在前半段；
 * 逐个为队员掷骰，未掷中的队员移到本组怪物之后。
 */
static void order_equal_luck(Combat *combat, size_t *ids, size_t count)
{
    if (!is_party(ids[0]) || is_party(ids[count - 1])) {
        return;
    }

    size_t losers[PARTY_SIZE];
    size_t loser_count = 0;
    size_t read_index = 0;
    size_t write_index = 0;
    while (read_index < count && is_party(ids[read_index])) {
        size_t actor_id = ids[read_index++];
        if (luck_wins(combat, actor_id)) {
            ids[write_index++] = actor_id;
        } else {
            losers[loser_count++] = actor_id;
        }
    }
    while (read_index < count) {
        ids[write_index++] = ids[read_index++];
    }
    for (size_t i = 0; i < loser_count; ++i) {
        ids[write_index++] = losers[i];
    }
}

/* 构造本场战斗的完整先攻队列：建堆 + 逐个弹出 O(n log n)，随后线性扫同速同幸运组 O(n)。 */
static void build_turn_order(Combat *combat)
{
    OrderHeap heap = {0};
    size_t actor_total = PARTY_SIZE + combat->monster_count;
    for (size_t actor_id = 0; actor_id < actor_total; ++actor_id) {
        if (combat_actor(combat, actor_id)->hp > 0) {
            heap_push(combat, &heap, actor_id);
        }
    }

    size_t *ids = combat->turn_order;
    size_t count = 0;
    while (heap.count > 0) {
        ids[count++] = heap_pop(combat, &heap);
    }

    size_t start = 0;
    while (start < count) {
        size_t end = start + 1;
        const Character *first = combat_actor(combat, ids[start]);
        while (end < count) {
            const Character *next = combat_actor(combat, ids[end]);
            if (next->speed != first->speed || next->luck != first->luck) {
                break;
            }
            ++end;
        }
        order_equal_luck(combat, ids + start, end - start);
        start = end;
    }

    combat->turn_count = count;
    combat->turn_index = 0;
}

void combat_start(Combat *combat, Party *party, const Encounter *encounter,
                  uint32_t *random_state)
{
    *combat = (Combat){
        .party = party,
        .monster_count = encounter->count,
        .random_state = random_state
    };
    for (size_t i = 0; i < encounter->count; ++i) {
        combat->monsters[i] = encounter->monsters[i];
    }
    build_turn_order(combat);
}

/* 怪物目标选择（贪心策略）：始终攻击当前生命值最低的存活队员，同血量按队员编号。 */
size_t combat_monster_target(const Combat *combat)
{
    size_t target = PARTY_SIZE;
    for (size_t i = 0; i < PARTY_SIZE; ++i) {
        int hp = combat->party->members[i].hp;
        if (hp > 0 && (target == PARTY_SIZE || hp < combat->party->members[target].hp)) {
            target = i;
        }
    }
    return target;
}

CombatResult combat_result(const Combat *combat)
{
    if (combat_monster_target(combat) == PARTY_SIZE) {
        return COMBAT_DEFEAT;
    }
    for (size_t i = 0; i < combat->monster_count; ++i) {
        if (combat->monsters[i].hp > 0) {
            return COMBAT_ACTIVE;
        }
    }
    return COMBAT_VICTORY;
}

/* 循环推进到下一个存活的行动者，跳过已倒地单位。 */
static void advance_turn(Combat *combat)
{
    for (size_t step = 0; step < combat->turn_count; ++step) {
        combat->turn_index = (combat->turn_index + 1) % combat->turn_count;
        if (combat_actor(combat, combat->turn_order[combat->turn_index])->hp > 0) {
            return;
        }
    }
}

AttackResult combat_attack(Combat *combat, size_t target_id)
{
    size_t actor_id = combat->turn_order[combat->turn_index];
    Character *actor = combat_actor(combat, actor_id);
    Character *target = combat_actor(combat, target_id);
    AttackResult result = {.type = actor->damage_type};

    if (result.type == DAMAGE_SPELL) {
        int power = actor->magic;
        result.damage = spell_damage(power, target->magic_resist);
        if (target->magic_resist >= 99) {
            result.reflected = reflected_damage(power, actor->magic_resist);
        }
    } else {
        result.damage = physical_damage(actor->strength, target->defense, &result.recoil);
    }

    apply_damage(target, result.damage);
    apply_damage(actor, result.recoil);
    apply_damage(actor, result.reflected);
    advance_turn(combat);
    return result;
}
