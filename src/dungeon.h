#ifndef DND_DUNGEON_H
#define DND_DUNGEON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "combat.h"
#include "loot.h"

enum {
    DUNGEON_FLOOR_COUNT = 2,
    ROOMS_PER_FLOOR = 5,
    DUNGEON_ROOM_COUNT = DUNGEON_FLOOR_COUNT * ROOMS_PER_FLOOR,
    MAX_ROOM_LINKS = 4, /* 单房间最多 3 条同层边 + 1 条跨层楼梯边 */
    MAX_ROOM_AREAS = 2
};

typedef enum {
    AREA_SCENERY,
    AREA_ENCOUNTER,
    AREA_CHEST,
    AREA_STAIRS
} DungeonAreaKind;

typedef struct {
    const char *name;
    DungeonAreaKind kind;
    Encounter encounter;
    const LootItem *loot;
    size_t loot_count;
} DungeonArea;

typedef struct {
    size_t id;
    const char *name;
    int floor_number;
    DungeonArea areas[MAX_ROOM_AREAS];
    size_t area_count;
} DungeonRoom;

/* 邻接表节点：记录与当前房间直接连通的所有相邻房间编号。 */
typedef struct {
    size_t count;
    size_t neighbors[MAX_ROOM_LINKS];
} DungeonLinks;

/* 地下城树的“层”节点：记录本层房间区间以及入口/目标房间编号。 */
typedef struct {
    int floor_number;
    size_t first_room_id;
    size_t room_count;
    size_t start_room_id;
    size_t target_room_id; /* 第 1 层为下行楼梯间，第 2 层为首领室 */
} DungeonFloor;

/*
 * 地下城复合数据结构：
 * 1. 层级树：Dungeon -> DungeonFloor -> DungeonRoom -> DungeonArea
 * 2. 无向图：rooms[] 按编号 O(1) 寻址，links[] 邻接表保存双向通道与楼梯
 */
typedef struct {
    uint32_t seed;
    DungeonRoom rooms[DUNGEON_ROOM_COUNT];
    DungeonLinks links[DUNGEON_ROOM_COUNT];
    DungeonFloor floors[DUNGEON_FLOOR_COUNT];
    size_t room_count;
    size_t floor_count;
    size_t entry_room_id;
    size_t boss_room_id;
} Dungeon;

/* 按给定种子伪随机生成整座地下城（并查集生成树 + 环路边 + BFS 布局）。 */
void dungeon_generate(Dungeon *dungeon, uint32_t map_seed);

const DungeonRoom *dungeon_room(const Dungeon *dungeon, size_t room_id);
const DungeonLinks *dungeon_links(const Dungeon *dungeon, size_t room_id);

/* 使用 BFS 计算 from_id 到 to_id 的最短路径，返回路径节点数（不可达返回 0）。 */
size_t dungeon_shortest_path(const Dungeon *dungeon, size_t from_id, size_t to_id,
                             size_t out_path[DUNGEON_ROOM_COUNT]);

/* 在静态图鉴/物品目录中查找定义（供读档与永久图鉴使用，与具体地图种子无关）。 */
const LootItem *dungeon_find_loot(const char *name);
const Character *dungeon_find_monster(const char *name);

/* 遍历地下城树，统计总战利品上限并校验所有怪物属性在 [0, 99]。 */
size_t dungeon_loot_capacity(const Dungeon *dungeon);
bool dungeon_validate(const Dungeon *dungeon);
bool dungeon_validate_catalog(void);

#endif
