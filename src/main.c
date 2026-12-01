#include "dungeon.h"
#include "rng.h"
#include "save.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

typedef enum {
    GAME_QUIT,
    GAME_VICTORY,
    GAME_DEFEAT,
    GAME_ERROR
} GameResult;

/* Windows 控制台默认代码页不是 UTF-8，启动时主动切换避免中文乱码。 */
static void console_init(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static size_t console_width(void)
{
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        int width = info.srWindow.Right - info.srWindow.Left + 1;
        if (width > 0) {
            return (size_t)width;
        }
    }
#endif
    return 80;
}

/* 按 UTF-8 首字节估算终端显示宽度（ASCII 占 1 列，中文占 2 列）。 */
static size_t display_width(const char *text)
{
    size_t width = 0;
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        unsigned char byte = *cursor;
        if (byte < 0x80) {
            width += 1;
            cursor += 1;
        } else if ((byte >> 5) == 0x6) {
            width += 1;
            cursor += 2;
        } else if ((byte >> 4) == 0xE) {
            width += 2;
            cursor += 3;
        } else {
            width += 2;
            cursor += 4;
        }
    }
    return width;
}

static void print_centered(const char *text, size_t width)
{
    size_t text_width = display_width(text);
    size_t padding = text_width < width ? (width - text_width) / 2 : 0;
    for (size_t i = 0; i < padding; ++i) {
        putchar(' ');
    }
    puts(text);
}

static void print_right(const char *text, size_t width)
{
    size_t text_width = display_width(text);
    size_t padding = text_width < width ? width - text_width : 0;
    for (size_t i = 0; i < padding; ++i) {
        putchar(' ');
    }
    puts(text);
}

static void print_option(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

static int read_choice(const char *prompt, int minimum, int maximum, int default_choice)
{
    char line[128];
    for (;;) {
        fputs(prompt, stdout);
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            return -1;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int ch;
            do {
                ch = getchar();
            } while (ch != '\n' && ch != EOF);
            puts("输入过长，请重新输入编号。");
            continue;
        }

        char *start = line;
        while (isspace((unsigned char)*start)) {
            ++start;
        }
        if (*start == '\0' && default_choice >= minimum) {
            return default_choice;
        }
        errno = 0;
        char *end;
        long choice = strtol(start, &end, 10);
        if (end != start && errno == 0 && choice >= minimum && choice <= maximum) {
            while (isspace((unsigned char)*end)) {
                ++end;
            }
            if (*end == '\0') {
                return (int)choice;
            }
        }
        puts("请输入有效编号。");
    }
}

/* ===================== 信息展示（属性、图鉴、历史、地图与寻路） ===================== */

static void print_character_stats(const Character *character)
{
    printf("  %s｜攻击类型 %s\n", character->name, damage_type_text(character->damage_type));
    printf("    生命 %d  防御 %d  魔抗 %d\n",
           character->hp, character->defense, character->magic_resist);
    printf("    力量 %d  魔力 %d  速度 %d  幸运 %d\n",
           character->strength, character->magic, character->speed, character->luck);
}

static void show_party_stats(const Party *party)
{
    puts("[人物属性]");
    for (size_t i = 0; i < PARTY_SIZE; ++i) {
        print_character_stats(&party->members[i]);
    }
}

static void show_bestiary(const Bestiary *bestiary)
{
    if (bestiary == NULL || bestiary->count == 0) {
        puts("[怪物图鉴] 还没有遇到过任何怪物。");
        return;
    }
    printf("[怪物图鉴] 已永久记录 %zu 种（按名称有序）\n", bestiary->count);
    for (size_t i = 0; i < bestiary->count; ++i) {
        print_character_stats(bestiary->entries[i]);
    }
}

static void show_history(const Profile *profile)
{
    printf("[历史记录] 通关 %d 次  战败 %d 次  历史最远层数 %d\n",
           profile->victories, profile->defeats, profile->best_floor);
    if (profile->history_count == 0) {
        puts("  暂无已结算的探险记录。");
        return;
    }
    puts("  战利品总价值排行榜（Top 5）：");
    for (size_t i = 0; i < profile->history_count; ++i) {
        const RunRecord *r = &profile->history[i];
        printf("  %zu. 种子 %" PRIu32 "｜%s｜到达第 %d 层｜总价值 %d\n",
               i + 1, r->map_seed, r->victory ? "通关" : "战败",
               r->max_floor, r->total_value);
    }
}

/*
 * 展示当前层地图的邻接表结构，并用 BFS 给出到本层目标房间的最短路径。
 * 直观体现：伪随机图连通性 + 邻接表 + BFS 最短路径算法。
 */
static void show_map_and_hint(const GameState *game)
{
    const Dungeon *dungeon = &game->dungeon;
    const DungeonRoom *current = dungeon_room(dungeon, game->room_id);
    const DungeonFloor *floor = &dungeon->floors[current->floor_number - 1];

    printf("[当前层地图] 第 %d 层（地图种子 %" PRIu32 "）\n",
           floor->floor_number, game->map_seed);
    for (size_t i = 0; i < floor->room_count; ++i) {
        size_t id = floor->first_room_id + i;
        const DungeonRoom *room = &dungeon->rooms[id];
        const DungeonLinks *adj = &dungeon->links[id];
        const char *mark = (id == game->room_id)
                               ? "当前"
                               : (game->rooms[id].visited ? "已探索" : "未探索");
        printf("  #%zu %s（%s） -> 连通：", id, room->name, mark);
        for (size_t j = 0; j < adj->count; ++j) {
            const DungeonRoom *nb = dungeon_room(dungeon, adj->neighbors[j]);
            printf("%s%s", j == 0 ? "" : "、", nb->name);
            if (nb->floor_number != room->floor_number) {
                printf("(第%d层)", nb->floor_number);
            }
        }
        putchar('\n');
    }

    size_t path[DUNGEON_ROOM_COUNT];
    size_t len = dungeon_shortest_path(dungeon, game->room_id, floor->target_room_id, path);
    if (len > 0) {
        const DungeonRoom *goal = dungeon_room(dungeon, floor->target_room_id);
        printf("[BFS 最短路径] 前往%s（%zu 步）：", goal->name, len - 1);
        for (size_t i = 0; i < len; ++i) {
            printf("%s%s", i == 0 ? "" : " -> ",
                   dungeon_room(dungeon, path[i])->name);
        }
        putchar('\n');
    }
}

static void print_loot_entry(const char *label, const LootItem *item)
{
    printf("[%s] %s（价值 %d）\n", label, item->name, item->value);
}

static bool collect_reward(LootLedger *ledger, const DungeonArea *area)
{
    if (loot_collect(ledger, area->loot, area->loot_count)) {
        return true;
    }
    fputs("战利品记录容量不足。\n", stderr);
    return false;
}

static void show_new_rewards(const LootLedger *ledger, size_t first)
{
    for (size_t i = first; i < ledger->count; ++i) {
        print_loot_entry("获得", &ledger->items[i]);
    }
}

static void show_room(const DungeonRoom *room, const Party *party)
{
    printf("\n[地点] 第 %d 层 · %s\n", room->floor_number, room->name);
    fputs("小队生命", stdout);
    for (size_t i = 0; i < PARTY_SIZE; ++i) {
        printf("  %s %d", party->members[i].name, party->members[i].hp);
    }
    putchar('\n');
    for (size_t i = 0; i < room->area_count; ++i) {
        printf("  区域：%s\n", room->areas[i].name);
    }
}

/* ===================== 存档落盘封装 ===================== */

static bool write_checkpoint(const GameState *game)
{
    if (save_write(game)) {
        return true;
    }
    fputs("无法保存存档 dnd_save.txt。\n", stderr);
    return false;
}

static bool write_profile(const Profile *profile)
{
    if (profile_write(profile)) {
        return true;
    }
    fputs("无法保存永久档案 dnd_profile.txt。\n", stderr);
    return false;
}

/* ===================== 战斗与探索主循环 ===================== */

static int choose_attack_target(const Combat *combat)
{
    puts("可攻击的目标");
    for (size_t i = 0; i < combat->monster_count; ++i) {
        const Character *monster = &combat->monsters[i];
        if (monster->hp > 0) {
            print_option("  %zu. %s（生命 %d）\n", i + 1, monster->name, monster->hp);
        }
    }
    putchar('\n');
    for (;;) {
        int choice = read_choice("攻击目标 > ", 1, (int)combat->monster_count, -1);
        if (choice < 0 || combat->monsters[choice - 1].hp > 0) {
            return choice;
        }
        puts("该目标已经倒地，请重新选择。");
    }
}

static CombatResult run_battle(GameState *game, Profile *profile, const DungeonArea *area)
{
    Combat combat;
    bool bestiary_changed = false;
    for (size_t i = 0; i < area->encounter.count; ++i) {
        const Character *catalog_entry = dungeon_find_monster(area->encounter.monsters[i].name);
        if (catalog_entry != NULL && bestiary_add(&profile->bestiary, catalog_entry)) {
            bestiary_changed = true;
        }
    }
    if (bestiary_changed) {
        (void)write_profile(profile);
    }

    combat_start(&combat, &game->party, &area->encounter, &game->random_state);
    printf("[开战] %s\n", area->name);
    fputs("[先攻]", stdout);
    for (size_t i = 0; i < combat.turn_count; ++i) {
        const Character *actor = combat_actor(&combat, combat.turn_order[i]);
        printf(" %s(速度 %d)", actor->name, actor->speed);
    }
    putchar('\n');

    CombatResult result;
    while ((result = combat_result(&combat)) == COMBAT_ACTIVE) {
        size_t actor_id = combat.turn_order[combat.turn_index];
        const Character *actor = combat_actor(&combat, actor_id);
        size_t target_id;
        if (actor_id < PARTY_SIZE) {
            printf("轮到%s行动。\n", actor->name);
            int choice = choose_attack_target(&combat);
            if (choice < 0) {
                return COMBAT_ACTIVE;
            }
            target_id = PARTY_SIZE + (size_t)(choice - 1);
        } else {
            target_id = combat_monster_target(&combat);
        }
        Character *target = combat_actor(&combat, target_id);
        AttackResult attack = combat_attack(&combat, target_id);
        printf("\n%s对%s造成了%d点伤害（%s），%s当前剩余血量：%d。\n",
               actor->name, target->name, attack.damage,
               damage_type_text(attack.type), target->name, target->hp);
        if (attack.recoil > 0) {
            printf("%s被%s的防御反噬，受到%d点伤害，%s当前剩余血量：%d。\n",
                   actor->name, target->name, attack.recoil, actor->name, actor->hp);
        }
        if (attack.reflected > 0) {
            printf("%s被%s的魔抗反弹，受到%d点法术伤害，%s当前剩余血量：%d。\n",
                   actor->name, target->name, attack.reflected, actor->name, actor->hp);
        }
        putchar('\n');
    }
    return result;
}

static bool run_settings(const GameState *game, const Profile *profile)
{
    for (;;) {
        puts("\n[设置]");
        print_option("  1. 人物属性\n");
        print_option("  2. 怪物图鉴\n");
        print_option("  3. 历史记录\n");
        print_option("  4. 退出探险\n");
        print_option("  0. 返回\n");
        putchar('\n');
        int choice = read_choice("设置 > ", 0, 4, -1);
        if (choice < 0 || choice == 4) {
            return true;
        }
        if (choice == 0) {
            return false;
        }
        if (choice == 1) {
            show_party_stats(&game->party);
        } else if (choice == 2) {
            show_bestiary(&profile->bestiary);
        } else {
            show_history(profile);
        }
    }
}

static bool enter_room(GameState *game, Profile *profile, const DungeonRoom *room)
{
    game->room_id = room->id;
    game->floor_number = room->floor_number;
    game->rooms[room->id].visited = true;
    if (room->floor_number > game->max_floor) {
        game->max_floor = room->floor_number;
    }
    if (profile_record_floor(profile, room->floor_number)) {
        return write_profile(profile);
    }
    return true;
}

static GameResult explore(GameState *game, Profile *profile)
{
    for (;;) {
        const DungeonRoom *room = dungeon_room(&game->dungeon, game->room_id);
        RoomState *state = &game->rooms[room->id];

        const DungeonArea *chest = NULL;
        show_room(room, &game->party);
        for (size_t i = 0; i < room->area_count; ++i) {
            const DungeonArea *area = &room->areas[i];
            if (area->kind == AREA_ENCOUNTER && !state->cleared) {
                CombatResult result = run_battle(game, profile, area);
                if (result == COMBAT_ACTIVE) {
                    /* 保留战前检查点，下次“继续”将从战前恢复。 */
                    return GAME_QUIT;
                }
                if (result == COMBAT_DEFEAT) {
                    return GAME_DEFEAT;
                }
                size_t previous_loot_count = game->ledger.count;
                if (!collect_reward(&game->ledger, area)) {
                    return GAME_ERROR;
                }
                state->cleared = true;
                bool boss_defeated = room->id == game->dungeon.boss_room_id;
                if (!boss_defeated && !write_checkpoint(game)) {
                    return GAME_ERROR;
                }
                printf("[清理] %s\n", room->name);
                show_new_rewards(&game->ledger, previous_loot_count);
                if (boss_defeated) {
                    return GAME_VICTORY;
                }
            }
            if (area->kind == AREA_CHEST && !state->chest_opened) {
                chest = area;
            }
        }

        const DungeonLinks *exits = dungeon_links(&game->dungeon, room->id);
        putchar('\n');
        for (size_t i = 0; i < exits->count; ++i) {
            const DungeonRoom *dest = dungeon_room(&game->dungeon, exits->neighbors[i]);
            const char *tag = game->rooms[dest->id].visited ? "（已探索）" : "";
            print_option("  %zu. 前往第 %d 层 · %s%s\n",
                         i + 1, dest->floor_number, dest->name, tag);
        }
        int choice_count = (int)exits->count;
        int chest_choice = 0;
        if (chest != NULL) {
            chest_choice = ++choice_count;
            print_option("  %d. 打开宝箱\n", chest_choice);
        }
        int map_choice = ++choice_count;
        print_option("  %d. 查看地图与寻路\n", map_choice);
        int settings_choice = ++choice_count;
        print_option("  %d. 设置\n", settings_choice);
        putchar('\n');

        int choice = read_choice("探索操作 > ", 1, choice_count, -1);
        if (choice < 0) {
            return GAME_QUIT;
        }
        putchar('\n');
        size_t previous_loot_count = game->ledger.count;
        if (chest != NULL && choice == chest_choice) {
            if (!collect_reward(&game->ledger, chest)) {
                return GAME_ERROR;
            }
            state->chest_opened = true;
        } else if (choice == map_choice) {
            show_map_and_hint(game);
            continue;
        } else if (choice == settings_choice) {
            if (run_settings(game, profile)) {
                return GAME_QUIT;
            }
            continue;
        } else {
            const DungeonRoom *dest = dungeon_room(&game->dungeon, exits->neighbors[choice - 1]);
            if (!enter_room(game, profile, dest)) {
                return GAME_ERROR;
            }
        }
        if (!write_checkpoint(game)) {
            return GAME_ERROR;
        }
        show_new_rewards(&game->ledger, previous_loot_count);
    }
}

static void show_summary(GameState *game, GameResult result)
{
    puts(result == GAME_VICTORY ? "\n[结果] 通关" : "\n[结果] 全员倒地");
    printf("[地图种子] %" PRIu32 "\n", game->map_seed);
    puts("[战利品结算]");
    loot_sort_for_summary(&game->ledger);
    for (size_t i = 0; i < game->ledger.count; ++i) {
        print_loot_entry("结算", &game->ledger.items[i]);
    }
    printf("[总价值] %d\n", game->ledger.total);
}

static bool new_game(GameState *game, Profile *profile, uint32_t map_seed)
{
    memset(game, 0, sizeof(*game));
    game->map_seed = map_seed;
    dungeon_generate(&game->dungeon, map_seed);
    if (!dungeon_validate(&game->dungeon) ||
        !party_init(&game->party) ||
        !loot_init(&game->ledger, dungeon_loot_capacity(&game->dungeon))) {
        fputs("无法初始化探险。\n", stderr);
        return false;
    }
    /* 战斗随机流与地图种子隔离，避免地图构造影响战斗掷骰序列。 */
    game->random_state = map_seed;
    if (!enter_room(game, profile, dungeon_room(&game->dungeon, game->dungeon.entry_room_id))) {
        return false;
    }
    printf("\n[新探险] 地图种子 %" PRIu32 "\n", game->map_seed);
    return write_checkpoint(game);
}

static void draw_title(bool has_save, int floor_number, int best_floor)
{
    size_t width = console_width();
    putchar('\n');
    print_centered("DND 地下城探险", width);
    print_centered("数据结构与算法课设", width);
    putchar('\n');
    static const char *const items[] = {
        "1. 开始", "2. 继续", "3. 人物属性", "4. 怪物图鉴", "5. 历史记录", "0. 退出"
    };
    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); ++i) {
        print_centered(items[i], width);
    }
    putchar('\n');
    char status[128];
    snprintf(status, sizeof(status), "当前层数：%d   历史最远层数：%d",
             has_save ? floor_number : 0, best_floor);
    print_right(status, width);
}

static bool parse_seed(const char *text, uint32_t *seed)
{
    if (!isdigit((unsigned char)text[0])) {
        return false;
    }
    errno = 0;
    char *end;
    uintmax_t value = strtoumax(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > UINT32_MAX) {
        return false;
    }
    *seed = (uint32_t)value;
    return true;
}

int main(int argc, char *argv[])
{
    console_init();
    uint32_t next_seed = (uint32_t)time(NULL);
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("用法：dnd [--seed 0-4294967295]");
        return EXIT_SUCCESS;
    }
    if (argc != 1 &&
        (argc != 3 || strcmp(argv[1], "--seed") != 0 || !parse_seed(argv[2], &next_seed))) {
        fputs("用法：dnd [--seed 0-4294967295]\n", stderr);
        return EXIT_FAILURE;
    }

    Party party;
    if (!party_init(&party)) {
        fputs("角色属性超出 0-99 的范围。\n", stderr);
        return EXIT_FAILURE;
    }
    if (!dungeon_validate_catalog()) {
        fputs("怪物目录属性超出 0-99 的范围。\n", stderr);
        return EXIT_FAILURE;
    }

    /* 启动时加载永久档案（若尚不存在则从空档案开始）。 */
    Profile profile;
    if (profile_exists()) {
        if (!profile_read(&profile)) {
            fputs("警告：永久档案 dnd_profile.txt 已损坏，将按空档案启动。\n", stderr);
            profile_init(&profile);
        }
    } else {
        profile_init(&profile);
    }

    for (;;) {
        GameState saved;
        bool has_save = save_read(&saved);
        int display_best = profile.best_floor;
        if (has_save && saved.max_floor > display_best) {
            display_best = saved.max_floor;
        }
        draw_title(has_save, has_save ? saved.floor_number : 0, display_best);

        int choice = read_choice("请选择 > ", 0, 5, -1);
        if (choice <= 0) {
            if (has_save) {
                loot_destroy(&saved.ledger);
            }
            break;
        }
        if (choice == 3) {
            show_party_stats(&party);
            if (has_save) {
                loot_destroy(&saved.ledger);
            }
            continue;
        }
        if (choice == 4) {
            show_bestiary(&profile.bestiary);
            if (has_save) {
                loot_destroy(&saved.ledger);
            }
            continue;
        }
        if (choice == 5) {
            show_history(&profile);
            if (has_save) {
                loot_destroy(&saved.ledger);
            }
            continue;
        }
        if (choice == 2 && !has_save) {
            puts(save_exists() ? "无法读取存档 dnd_save.txt。" : "没有可以继续的存档。");
            continue;
        }

        GameState game;
        if (choice == 2) {
            game = saved;
            printf("\n[继续探险] 地图种子 %" PRIu32 "\n", game.map_seed);
        } else {
            if (has_save) {
                loot_destroy(&saved.ledger);
            }
            if (has_save || save_exists()) {
                puts("\n开始新探险会覆盖现有存档。");
                print_option("  1. 确认开始\n");
                print_option("  0. 返回标题（默认）\n");
                putchar('\n');
                int confirmation = read_choice("覆盖存档 > ", 0, 1, 0);
                if (confirmation < 0) {
                    break;
                }
                if (confirmation == 0) {
                    continue;
                }
            }
            if (!new_game(&game, &profile, next_seed)) {
                loot_destroy(&game.ledger);
                return EXIT_FAILURE;
            }
            /* 下一次再开新局时推进种子，避免连续两局生成完全相同的地图。 */
            (void)rng_next(&next_seed);
        }

        GameResult result = explore(&game, &profile);
        if (result == GAME_VICTORY || result == GAME_DEFEAT) {
            profile_record_run(&profile, game.map_seed,
                               result == GAME_VICTORY,
                               game.max_floor, game.ledger.total);
            bool profile_saved = write_profile(&profile);
            bool cleared = save_clear();
            show_summary(&game, result);
            if (!profile_saved) {
                result = GAME_ERROR;
            }
            if (!cleared) {
                fputs("无法清除存档 dnd_save.txt。\n", stderr);
                result = GAME_ERROR;
            }
        } else if (result == GAME_QUIT) {
            puts("\n[结果] 已退出探险");
        }
        loot_destroy(&game.ledger);
        if (result == GAME_ERROR) {
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
