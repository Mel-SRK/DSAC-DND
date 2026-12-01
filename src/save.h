#ifndef DND_SAVE_H
#define DND_SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dungeon.h"

enum {
    BESTIARY_CAPACITY = 32,
    HISTORY_CAPACITY = 5 /* 永久档案保存价值最高的 Top-5 历史探险记录 */
};

/*
 * 永久怪物图鉴（有序顺序表）：
 * 按怪物名称字典序保存指针，插入与去重使用二分查找，查找复杂度 O(log k)。
 */
typedef struct {
    const Character *entries[BESTIARY_CAPACITY];
    size_t count;
} Bestiary;

/* 单次通关或阵亡的历史结算记录，用于跨局持久化展示与种子复玩。 */
typedef struct {
    uint32_t map_seed;
    bool victory;
    int max_floor;
    int total_value;
} RunRecord;

/* 永久档案（保存在 dnd_profile.txt，不随单局结束而清除）。 */
typedef struct {
    int best_floor;
    int victories;
    int defeats;
    Bestiary bestiary;
    RunRecord history[HISTORY_CAPACITY];
    size_t history_count;
} Profile;

/* 单个房间的探索状态（与房间编号一一对应）。 */
typedef struct {
    bool visited;
    bool cleared;
    bool chest_opened;
} RoomState;

/*
 * 单局探险检查点（保存在 dnd_save.txt）：
 * 只保存 map_seed 而不保存整张图的边和区域，读档时用 map_seed 确定性重建地图。
 */
typedef struct {
    uint32_t map_seed;
    Dungeon dungeon;
    Party party;
    RoomState rooms[DUNGEON_ROOM_COUNT];
    size_t room_id;
    int floor_number;
    int max_floor;
    uint32_t random_state;
    LootLedger ledger;
} GameState;

/* 图鉴与永久档案操作 */
bool bestiary_add(Bestiary *bestiary, const Character *monster);
void profile_init(Profile *profile);
bool profile_record_floor(Profile *profile, int floor_number);
void profile_record_run(Profile *profile, uint32_t map_seed, bool victory,
                        int max_floor, int total_value);

/* 永久档案文件（dnd_profile.txt）读写 */
bool profile_exists(void);
bool profile_read(Profile *profile);
bool profile_write(const Profile *profile);

/* 单局进度存档（dnd_save.txt）读写与清除 */
bool save_exists(void);
bool save_write(const GameState *game);
bool save_read(GameState *game);
bool save_clear(void);

#endif
