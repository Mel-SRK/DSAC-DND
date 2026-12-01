#include "dungeon.h"

#include "rng.h"

#include <string.h>

#define ARRAY_LENGTH(array) (sizeof(array) / sizeof((array)[0]))

/* ===================== 静态怪物与战利品目录 ===================== */

static const Character monster_catalog[] = {
    {
        .name = "哥布林守卫", .damage_type = DAMAGE_BLUNT,
        .hp = 14, .defense = 2, .magic_resist = 2,
        .strength = 4, .speed = 4, .magic = 0, .luck = 10
    },
    {
        .name = "洞穴蝠", .damage_type = DAMAGE_SLASH,
        .hp = 7, .defense = 1, .magic_resist = 1,
        .strength = 3, .speed = 9, .magic = 0, .luck = 25
    },
    {
        .name = "地精斥候", .damage_type = DAMAGE_SLASH,
        .hp = 10, .defense = 2, .magic_resist = 2,
        .strength = 4, .speed = 7, .magic = 0, .luck = 20
    },
    {
        .name = "骷髅哨兵", .damage_type = DAMAGE_SLASH,
        .hp = 18, .defense = 3, .magic_resist = 2,
        .strength = 5, .speed = 3, .magic = 0, .luck = 5
    },
    {
        .name = "石像鬼", .damage_type = DAMAGE_BLUNT,
        .hp = 11, .defense = 5, .magic_resist = 3,
        .strength = 4, .speed = 5, .magic = 0, .luck = 10
    },
    {
        .name = "地牢领主", .damage_type = DAMAGE_BLUNT,
        .hp = 38, .defense = 4, .magic_resist = 5,
        .strength = 11, .speed = 7, .magic = 0, .luck = 20
    },
    {
        .name = "影侍", .damage_type = DAMAGE_SLASH,
        .hp = 11, .defense = 3, .magic_resist = 4,
        .strength = 6, .speed = 11, .magic = 0, .luck = 35
    }
};

/* 第 1 层怪物遭遇模板 */
static const Character floor1_guard_monsters[] = {
    {
        .name = "哥布林守卫", .damage_type = DAMAGE_BLUNT,
        .hp = 14, .defense = 2, .magic_resist = 2,
        .strength = 4, .speed = 4, .magic = 0, .luck = 10
    },
    {
        .name = "洞穴蝠", .damage_type = DAMAGE_SLASH,
        .hp = 7, .defense = 1, .magic_resist = 1,
        .strength = 3, .speed = 9, .magic = 0, .luck = 25
    }
};
static const Character floor1_patrol_monsters[] = {
    {
        .name = "地精斥候", .damage_type = DAMAGE_SLASH,
        .hp = 10, .defense = 2, .magic_resist = 2,
        .strength = 4, .speed = 7, .magic = 0, .luck = 20
    },
    {
        .name = "洞穴蝠", .damage_type = DAMAGE_SLASH,
        .hp = 7, .defense = 1, .magic_resist = 1,
        .strength = 3, .speed = 9, .magic = 0, .luck = 25
    }
};

/* 第 2 层怪物遭遇模板 */
static const Character floor2_hall_monsters[] = {
    {
        .name = "骷髅哨兵", .damage_type = DAMAGE_SLASH,
        .hp = 18, .defense = 3, .magic_resist = 2,
        .strength = 5, .speed = 3, .magic = 0, .luck = 5
    },
    {
        .name = "石像鬼", .damage_type = DAMAGE_BLUNT,
        .hp = 11, .defense = 5, .magic_resist = 3,
        .strength = 4, .speed = 5, .magic = 0, .luck = 10
    }
};
static const Character floor2_crypt_monsters[] = {
    {
        .name = "骷髅哨兵", .damage_type = DAMAGE_SLASH,
        .hp = 18, .defense = 3, .magic_resist = 2,
        .strength = 5, .speed = 3, .magic = 0, .luck = 5
    },
    {
        .name = "影侍", .damage_type = DAMAGE_SLASH,
        .hp = 11, .defense = 3, .magic_resist = 4,
        .strength = 6, .speed = 11, .magic = 0, .luck = 35
    }
};

/* 首领房固定遭遇 */
static const Character boss_monsters[] = {
    {
        .name = "地牢领主", .damage_type = DAMAGE_BLUNT,
        .hp = 38, .defense = 4, .magic_resist = 5,
        .strength = 11, .speed = 7, .magic = 0, .luck = 20
    },
    {
        .name = "影侍", .damage_type = DAMAGE_SLASH,
        .hp = 11, .defense = 3, .magic_resist = 4,
        .strength = 6, .speed = 11, .magic = 0, .luck = 35
    }
};

_Static_assert(ARRAY_LENGTH(floor1_guard_monsters) <= MAX_MONSTERS, "too many monsters");
_Static_assert(ARRAY_LENGTH(floor1_patrol_monsters) <= MAX_MONSTERS, "too many monsters");
_Static_assert(ARRAY_LENGTH(floor2_hall_monsters) <= MAX_MONSTERS, "too many monsters");
_Static_assert(ARRAY_LENGTH(floor2_crypt_monsters) <= MAX_MONSTERS, "too many monsters");
_Static_assert(ARRAY_LENGTH(boss_monsters) <= MAX_MONSTERS, "too many monsters");

static const LootItem loot_catalog[] = {
    {"守卫徽章", 9},
    {"秘银碎片", 18},
    {"旧铜币", 4},
    {"斥候短刃", 11},
    {"萤石矿", 7},
    {"雕花银杯", 14},
    {"蓝晶石", 23},
    {"石像之心", 12},
    {"古银币", 16},
    {"暗影护符", 19},
    {"精铁钥匙", 10},
    {"紫水晶", 25},
    {"翡翠指环", 21},
    {"领主印戒", 40},
    {"黑曜石", 27},
    {"纹章残片", 8}
};

static const LootItem floor1_guard_loot[] = {{"守卫徽章", 9}, {"秘银碎片", 18}, {"旧铜币", 4}};
static const LootItem floor1_patrol_loot[] = {{"斥候短刃", 11}, {"萤石矿", 7}};
static const LootItem floor1_chest_loot[] = {{"雕花银杯", 14}, {"蓝晶石", 23}};

static const LootItem floor2_hall_loot[] = {{"石像之心", 12}, {"古银币", 16}};
static const LootItem floor2_crypt_loot[] = {{"暗影护符", 19}, {"精铁钥匙", 10}};
static const LootItem floor2_chest_loot[] = {{"紫水晶", 25}, {"翡翠指环", 21}};
static const LootItem boss_loot[] = {{"领主印戒", 40}, {"黑曜石", 27}, {"纹章残片", 8}};

typedef struct {
    const char *room_name;
    const char *area_name;
    Encounter encounter;
    const LootItem *loot;
    size_t loot_count;
} RoomTemplate;

static const RoomTemplate floor1_encounters[] = {
    {
        "守卫室", "守卫哨岗",
        {floor1_guard_monsters, ARRAY_LENGTH(floor1_guard_monsters)},
        floor1_guard_loot, ARRAY_LENGTH(floor1_guard_loot)
    },
    {
        "巡逻厅", "巡逻通道",
        {floor1_patrol_monsters, ARRAY_LENGTH(floor1_patrol_monsters)},
        floor1_patrol_loot, ARRAY_LENGTH(floor1_patrol_loot)
    }
};

static const RoomTemplate floor2_encounters[] = {
    {
        "石像长廊", "长廊哨位",
        {floor2_hall_monsters, ARRAY_LENGTH(floor2_hall_monsters)},
        floor2_hall_loot, ARRAY_LENGTH(floor2_hall_loot)
    },
    {
        "暗影偏厅", "偏厅祭坛",
        {floor2_crypt_monsters, ARRAY_LENGTH(floor2_crypt_monsters)},
        floor2_crypt_loot, ARRAY_LENGTH(floor2_crypt_loot)
    }
};

/* ===================== 图与并查集辅助函数 ===================== */

typedef struct {
    size_t u;
    size_t v;
} Edge;

/* 向无向图邻接表添加一条双向边（检查重边和度数上限）。 */
static void add_link(Dungeon *dungeon, size_t a, size_t b)
{
    DungeonLinks *la = &dungeon->links[a];
    DungeonLinks *lb = &dungeon->links[b];
    for (size_t i = 0; i < la->count; ++i) {
        if (la->neighbors[i] == b) {
            return;
        }
    }
    if (la->count < MAX_ROOM_LINKS && lb->count < MAX_ROOM_LINKS) {
        la->neighbors[la->count++] = b;
        lb->neighbors[lb->count++] = a;
    }
}

/* 并查集查找（带路径压缩）：用于 Kruskal 随机生成树判定两点是否已连通。 */
static size_t dsu_find(size_t parent[ROOMS_PER_FLOOR], size_t x)
{
    while (parent[x] != x) {
        parent[x] = parent[parent[x]];
        x = parent[x];
    }
    return x;
}

/* 并查集合并：若原本不连通则合并并返回 true，否则返回 false。 */
static bool dsu_unite(size_t parent[ROOMS_PER_FLOOR], size_t a, size_t b)
{
    size_t ra = dsu_find(parent, a);
    size_t rb = dsu_find(parent, b);
    if (ra == rb) {
        return false;
    }
    parent[rb] = ra;
    return true;
}

/* Fisher-Yates 洗牌算法：用地图随机数将候选边集等概率打乱，时间复杂度 O(E)。 */
static void shuffle_edges(Edge *edges, size_t count, uint32_t *rng)
{
    for (size_t i = count; i > 1; --i) {
        size_t j = rng_range(rng, i);
        Edge temp = edges[i - 1];
        edges[i - 1] = edges[j];
        edges[j] = temp;
    }
}

/*
 * 同层 BFS：计算本层内每个房间到入口 room_start 的最短跳数。
 * 作用：把距离最远的房间选为下行楼梯或首领室，从算法上保证探索深度与可达性。
 */
static void floor_bfs_distances(const Dungeon *dungeon, size_t base,
                                size_t start_local, int dist[ROOMS_PER_FLOOR])
{
    for (size_t i = 0; i < ROOMS_PER_FLOOR; ++i) {
        dist[i] = -1;
    }
    size_t queue[ROOMS_PER_FLOOR];
    size_t head = 0;
    size_t tail = 0;
    dist[start_local] = 0;
    queue[tail++] = start_local;

    while (head < tail) {
        size_t current = queue[head++];
        const DungeonLinks *adj = &dungeon->links[base + current];
        for (size_t i = 0; i < adj->count; ++i) {
            size_t neighbor_id = adj->neighbors[i];
            if (neighbor_id < base || neighbor_id >= base + ROOMS_PER_FLOOR) {
                continue;
            }
            size_t next_local = neighbor_id - base;
            if (dist[next_local] == -1) {
                dist[next_local] = dist[current] + 1;
                queue[tail++] = next_local;
            }
        }
    }
}

/* 给房间设置遭遇战内容。 */
static void assign_encounter_room(DungeonRoom *room, const RoomTemplate *tpl)
{
    room->name = tpl->room_name;
    room->area_count = 1;
    room->areas[0] = (DungeonArea){
        .name = tpl->area_name,
        .kind = AREA_ENCOUNTER,
        .encounter = tpl->encounter,
        .loot = tpl->loot,
        .loot_count = tpl->loot_count
    };
}

/* 给房间设置宝箱内容。 */
static void assign_chest_room(DungeonRoom *room, const char *name,
                              const LootItem *loot, size_t loot_count)
{
    room->name = name;
    room->area_count = 2;
    room->areas[0] = (DungeonArea){.name = "堆放区", .kind = AREA_SCENERY};
    room->areas[1] = (DungeonArea){
        .name = "宝箱区",
        .kind = AREA_CHEST,
        .loot = loot,
        .loot_count = loot_count
    };
}

/*
 * 生成单层随机图并分配房间功能：
 * 1. 枚举完全图候选边 -> Fisher-Yates 洗牌 -> 并查集选出生成树（保证全层连通）
 * 2. 追加 1 条非树边形成环路，使地下城具有多条探索路线与捷径
 * 3. 从入口跑 BFS，将距离最远的节点设为本层终点（楼梯/首领室）
 * 4. 在其余节点中优先选度数最小的支路作为宝箱房，剩下房间分配怪物遭遇
 */
static void generate_floor(Dungeon *dungeon, size_t floor_index, uint32_t *rng)
{
    size_t base = floor_index * ROOMS_PER_FLOOR;
    int floor_number = (int)floor_index + 1;

    for (size_t i = 0; i < ROOMS_PER_FLOOR; ++i) {
        dungeon->rooms[base + i].id = base + i;
        dungeon->rooms[base + i].floor_number = floor_number;
    }

    /* 1. 构造本层所有候选无向边并洗牌 */
    Edge candidates[ROOMS_PER_FLOOR * (ROOMS_PER_FLOOR - 1) / 2];
    size_t edge_count = 0;
    for (size_t u = 0; u < ROOMS_PER_FLOOR; ++u) {
        for (size_t v = u + 1; v < ROOMS_PER_FLOOR; ++v) {
            candidates[edge_count++] = (Edge){u, v};
        }
    }
    shuffle_edges(candidates, edge_count, rng);

    /* 2. 并查集构造随机生成树（限制同层度数 <= 3，为跨层楼梯预留槽位） */
    size_t parent[ROOMS_PER_FLOOR];
    for (size_t i = 0; i < ROOMS_PER_FLOOR; ++i) {
        parent[i] = i;
    }
    bool used[ROOMS_PER_FLOOR * (ROOMS_PER_FLOOR - 1) / 2] = {false};
    for (size_t i = 0; i < edge_count; ++i) {
        size_t u = base + candidates[i].u;
        size_t v = base + candidates[i].v;
        if (dungeon->links[u].count < 3 && dungeon->links[v].count < 3 &&
            dsu_unite(parent, candidates[i].u, candidates[i].v)) {
            add_link(dungeon, u, v);
            used[i] = true;
        }
    }

    /* 3. 额外加入 1 条非树边形成环路（体现无向图结构而非纯树） */
    for (size_t i = 0; i < edge_count; ++i) {
        if (used[i]) {
            continue;
        }
        size_t u = base + candidates[i].u;
        size_t v = base + candidates[i].v;
        if (dungeon->links[u].count < 3 && dungeon->links[v].count < 3) {
            add_link(dungeon, u, v);
            break;
        }
    }

    /* 4. BFS 计算各房间到本层入口的最短距离，选取最远节点为本层终点 */
    size_t start_local = 0;
    int dist[ROOMS_PER_FLOOR];
    floor_bfs_distances(dungeon, base, start_local, dist);

    size_t target_local = 1;
    for (size_t i = 2; i < ROOMS_PER_FLOOR; ++i) {
        if (dist[i] > dist[target_local]) {
            target_local = i;
        }
    }

    dungeon->floors[floor_index] = (DungeonFloor){
        .floor_number = floor_number,
        .first_room_id = base,
        .room_count = ROOMS_PER_FLOOR,
        .start_room_id = base + start_local,
        .target_room_id = base + target_local
    };

    /* 5. 填充入口与终点房间 */
    DungeonRoom *start_room = &dungeon->rooms[base + start_local];
    DungeonRoom *target_room = &dungeon->rooms[base + target_local];
    if (floor_index == 0) {
        start_room->name = "入口";
        start_room->area_count = 1;
        start_room->areas[0] = (DungeonArea){.name = "入口营地", .kind = AREA_SCENERY};

        target_room->name = "下行楼梯间";
        target_room->area_count = 1;
        target_room->areas[0] = (DungeonArea){.name = "下行楼梯", .kind = AREA_STAIRS};
    } else {
        start_room->name = "上行楼梯间";
        start_room->area_count = 1;
        start_room->areas[0] = (DungeonArea){.name = "上行楼梯", .kind = AREA_STAIRS};

        target_room->name = "首领室";
        target_room->area_count = 1;
        target_room->areas[0] = (DungeonArea){
            .name = "领主王座",
            .kind = AREA_ENCOUNTER,
            .encounter = {boss_monsters, ARRAY_LENGTH(boss_monsters)},
            .loot = boss_loot,
            .loot_count = ARRAY_LENGTH(boss_loot)
        };
    }

    /* 6. 在剩余 3 个房间中：优先将度数最小的支路房设为宝箱房，其余 2 间设为怪物房 */
    size_t others[ROOMS_PER_FLOOR];
    size_t other_count = 0;
    for (size_t i = 0; i < ROOMS_PER_FLOOR; ++i) {
        if (i != start_local && i != target_local) {
            others[other_count++] = i;
        }
    }

    size_t chest_pos = 0;
    for (size_t i = 1; i < other_count; ++i) {
        size_t current_deg = dungeon->links[base + others[i]].count;
        size_t best_deg = dungeon->links[base + others[chest_pos]].count;
        if (current_deg < best_deg) {
            chest_pos = i;
        }
    }

    size_t chest_local = others[chest_pos];
    if (floor_index == 0) {
        assign_chest_room(&dungeon->rooms[base + chest_local], "储藏室",
                          floor1_chest_loot, ARRAY_LENGTH(floor1_chest_loot));
    } else {
        assign_chest_room(&dungeon->rooms[base + chest_local], "密藏室",
                          floor2_chest_loot, ARRAY_LENGTH(floor2_chest_loot));
    }

    /* 随机决定两个怪物遭遇模板的分配顺序，避免同层房间千篇一律 */
    const RoomTemplate *pool = floor_index == 0 ? floor1_encounters : floor2_encounters;
    size_t first_tpl = rng_range(rng, 2);
    size_t assigned = 0;
    for (size_t i = 0; i < other_count; ++i) {
        if (i == chest_pos) {
            continue;
        }
        size_t tpl_index = (first_tpl + assigned) % 2;
        assign_encounter_room(&dungeon->rooms[base + others[i]], &pool[tpl_index]);
        ++assigned;
    }
}

void dungeon_generate(Dungeon *dungeon, uint32_t map_seed)
{
    memset(dungeon, 0, sizeof(*dungeon));
    dungeon->seed = map_seed;
    dungeon->floor_count = DUNGEON_FLOOR_COUNT;
    dungeon->room_count = DUNGEON_ROOM_COUNT;

    /* 独立的地图随机流：保证同一 map_seed 在任意时间/读档后都能重建一模一样的地图。 */
    uint32_t map_rng = map_seed;
    for (size_t f = 0; f < DUNGEON_FLOOR_COUNT; ++f) {
        generate_floor(dungeon, f, &map_rng);
    }

    /* 用双向楼梯边连接相邻楼层（1 层下行楼梯间 <-> 2 层上行楼梯间）。 */
    for (size_t f = 0; f + 1 < DUNGEON_FLOOR_COUNT; ++f) {
        add_link(dungeon,
                 dungeon->floors[f].target_room_id,
                 dungeon->floors[f + 1].start_room_id);
    }

    dungeon->entry_room_id = dungeon->floors[0].start_room_id;
    dungeon->boss_room_id = dungeon->floors[DUNGEON_FLOOR_COUNT - 1].target_room_id;
}

const DungeonRoom *dungeon_room(const Dungeon *dungeon, size_t room_id)
{
    if (room_id >= dungeon->room_count) {
        room_id = dungeon->entry_room_id;
    }
    return &dungeon->rooms[room_id];
}

const DungeonLinks *dungeon_links(const Dungeon *dungeon, size_t room_id)
{
    if (room_id >= dungeon->room_count) {
        room_id = dungeon->entry_room_id;
    }
    return &dungeon->links[room_id];
}

/*
 * 全图 BFS 最短路径搜索，时间复杂度 O(V + E)。
 * 使用循环队列依次扩展邻居，并通过 prev[] 记录前驱节点，最后回溯翻转得到路径。
 */
size_t dungeon_shortest_path(const Dungeon *dungeon, size_t from_id, size_t to_id,
                             size_t out_path[DUNGEON_ROOM_COUNT])
{
    if (from_id >= dungeon->room_count || to_id >= dungeon->room_count) {
        return 0;
    }
    bool visited[DUNGEON_ROOM_COUNT] = {false};
    size_t prev[DUNGEON_ROOM_COUNT];
    size_t queue[DUNGEON_ROOM_COUNT];
    size_t head = 0;
    size_t tail = 0;

    visited[from_id] = true;
    prev[from_id] = from_id;
    queue[tail++] = from_id;

    while (head < tail) {
        size_t current = queue[head++];
        if (current == to_id) {
            break;
        }
        const DungeonLinks *adj = &dungeon->links[current];
        for (size_t i = 0; i < adj->count; ++i) {
            size_t next = adj->neighbors[i];
            if (!visited[next]) {
                visited[next] = true;
                prev[next] = current;
                queue[tail++] = next;
            }
        }
    }

    if (!visited[to_id]) {
        return 0;
    }

    /* 从终点沿 prev[] 回溯到起点，再原地翻转得到正序路径。 */
    size_t length = 0;
    size_t cursor = to_id;
    while (true) {
        out_path[length++] = cursor;
        if (cursor == from_id) {
            break;
        }
        cursor = prev[cursor];
    }
    for (size_t i = 0; i < length / 2; ++i) {
        size_t temp = out_path[i];
        out_path[i] = out_path[length - 1 - i];
        out_path[length - 1 - i] = temp;
    }
    return length;
}

const LootItem *dungeon_find_loot(const char *name)
{
    for (size_t i = 0; i < ARRAY_LENGTH(loot_catalog); ++i) {
        if (strcmp(loot_catalog[i].name, name) == 0) {
            return &loot_catalog[i];
        }
    }
    return NULL;
}

const Character *dungeon_find_monster(const char *name)
{
    for (size_t i = 0; i < ARRAY_LENGTH(monster_catalog); ++i) {
        if (strcmp(monster_catalog[i].name, name) == 0) {
            return &monster_catalog[i];
        }
    }
    return NULL;
}

bool dungeon_validate_catalog(void)
{
    for (size_t i = 0; i < ARRAY_LENGTH(monster_catalog); ++i) {
        if (!character_stats_valid(&monster_catalog[i])) {
            return false;
        }
    }
    return true;
}

bool dungeon_validate(const Dungeon *dungeon)
{
    for (size_t f = 0; f < dungeon->floor_count; ++f) {
        const DungeonFloor *floor = &dungeon->floors[f];
        for (size_t r = 0; r < floor->room_count; ++r) {
            const DungeonRoom *room = &dungeon->rooms[floor->first_room_id + r];
            for (size_t a = 0; a < room->area_count; ++a) {
                const DungeonArea *area = &room->areas[a];
                for (size_t m = 0; m < area->encounter.count; ++m) {
                    if (!character_stats_valid(&area->encounter.monsters[m])) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

size_t dungeon_loot_capacity(const Dungeon *dungeon)
{
    size_t capacity = 0;
    for (size_t f = 0; f < dungeon->floor_count; ++f) {
        const DungeonFloor *floor = &dungeon->floors[f];
        for (size_t r = 0; r < floor->room_count; ++r) {
            const DungeonRoom *room = &dungeon->rooms[floor->first_room_id + r];
            for (size_t a = 0; a < room->area_count; ++a) {
                capacity += room->areas[a].loot_count;
            }
        }
    }
    return capacity;
}
