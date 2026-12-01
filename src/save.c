#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "save.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
enum { TEMP_PATH_CAPACITY = MAX_PATH };
#else
#include <unistd.h>
enum { TEMP_PATH_CAPACITY = 64 };
#endif

static const char save_path[] = "dnd_save.txt";
static const char profile_path[] = "dnd_profile.txt";

/* ===================== 图鉴（二分查找）与排行榜（有序插入） ===================== */

/*
 * 使用二分查找定位怪物在有序图鉴中的位置：
 * - 若已存在，直接返回 false（不重复记录）
 * - 若不存在，在 low 位置有序插入，保持名称字典序，返回 true
 */
bool bestiary_add(Bestiary *bestiary, const Character *monster)
{
    size_t low = 0;
    size_t high = bestiary->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        int cmp = strcmp(bestiary->entries[mid]->name, monster->name);
        if (cmp == 0) {
            return false;
        }
        if (cmp < 0) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    if (bestiary->count >= BESTIARY_CAPACITY) {
        return false;
    }
    for (size_t i = bestiary->count; i > low; --i) {
        bestiary->entries[i] = bestiary->entries[i - 1];
    }
    bestiary->entries[low] = monster;
    ++bestiary->count;
    return true;
}

void profile_init(Profile *profile)
{
    memset(profile, 0, sizeof(*profile));
}

bool profile_record_floor(Profile *profile, int floor_number)
{
    if (floor_number > profile->best_floor) {
        profile->best_floor = floor_number;
        return true;
    }
    return false;
}

/* 比较两条历史战绩的排名先后：总价值高的在前，同价值通关在前，再按最远层数。 */
static bool record_ranks_higher(const RunRecord *a, const RunRecord *b)
{
    if (a->total_value != b->total_value) {
        return a->total_value > b->total_value;
    }
    if (a->victory != b->victory) {
        return a->victory;
    }
    return a->max_floor > b->max_floor;
}

/*
 * 将本局战绩按插入排序方式插入 Top-5 历史排行榜：
 * 保持 history[0..history_count-1] 始终有序，超出容量时自然淘汰末位。
 */
void profile_record_run(Profile *profile, uint32_t map_seed, bool victory,
                        int max_floor, int total_value)
{
    if (victory) {
        ++profile->victories;
    } else {
        ++profile->defeats;
    }
    if (max_floor > profile->best_floor) {
        profile->best_floor = max_floor;
    }

    RunRecord incoming = {
        .map_seed = map_seed,
        .victory = victory,
        .max_floor = max_floor,
        .total_value = total_value
    };
    size_t pos = profile->history_count;
    for (size_t i = 0; i < profile->history_count; ++i) {
        if (record_ranks_higher(&incoming, &profile->history[i])) {
            pos = i;
            break;
        }
    }
    if (pos >= HISTORY_CAPACITY) {
        return;
    }
    if (profile->history_count < HISTORY_CAPACITY) {
        ++profile->history_count;
    }
    for (size_t i = profile->history_count - 1; i > pos; --i) {
        profile->history[i] = profile->history[i - 1];
    }
    profile->history[pos] = incoming;
}

/* ===================== 原子文件持久化基础工具 ===================== */

static bool file_exists(const char *path)
{
#ifdef _WIN32
    return _access(path, 0) == 0 || errno != ENOENT;
#else
    return access(path, F_OK) == 0 || errno != ENOENT;
#endif
}

/*
 * 原子写入流程：先写到同目录临时文件 -> flush + fsync 落盘 -> rename 原子替换目标文件。
 * 这样即使写入中途进程被强杀或断电，也不会留下写了一半的损坏存档。
 */
static FILE *open_temp_file(const char *target_path, char temp_path[TEMP_PATH_CAPACITY])
{
#ifdef _WIN32
    (void)target_path;
    if (GetTempFileNameA(".", "dnd", 0, temp_path) == 0) {
        return NULL;
    }
    FILE *file = fopen(temp_path, "wb");
#else
    int written = snprintf(temp_path, TEMP_PATH_CAPACITY, "%s.tmp.XXXXXX", target_path);
    if (written < 0 || (size_t)written >= TEMP_PATH_CAPACITY) {
        return NULL;
    }
    int descriptor = mkstemp(temp_path);
    if (descriptor < 0) {
        return NULL;
    }
    FILE *file = fdopen(descriptor, "wb");
    if (file == NULL) {
        close(descriptor);
    }
#endif
    if (file == NULL) {
        remove(temp_path);
    }
    return file;
}

static bool sync_file(FILE *file)
{
    if (ferror(file) || fflush(file) != 0) {
        return false;
    }
#ifdef _WIN32
    return _commit(_fileno(file)) == 0;
#else
    return fsync(fileno(file)) == 0;
#endif
}

static bool replace_file(const char *temp_path, const char *target_path)
{
#ifdef _WIN32
    return MoveFileExA(temp_path, target_path,
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return rename(temp_path, target_path) == 0;
#endif
}

static bool finish_atomic_write(FILE *file, const char *temp_path, const char *target_path)
{
    bool ok = sync_file(file);
    if (fclose(file) != 0) {
        ok = false;
    }
    if (ok && replace_file(temp_path, target_path)) {
        return true;
    }
    remove(temp_path);
    return false;
}

/* ===================== 严格文本行解析工具 ===================== */

enum { SAVE_LINE_CAPACITY = 256 };

typedef enum { LINE_OK, LINE_END, LINE_ERROR } LineStatus;

static LineStatus read_line(FILE *file, char line[SAVE_LINE_CAPACITY])
{
    if (fgets(line, SAVE_LINE_CAPACITY, file) == NULL) {
        return ferror(file) ? LINE_ERROR : LINE_END;
    }
    char *newline = strchr(line, '\n');
    if (newline == NULL) {
        return LINE_ERROR;
    }
    /* 兼容 Windows CRLF 换行 */
    if (newline > line && newline[-1] == '\r') {
        --newline;
    }
    *newline = '\0';
    return LINE_OK;
}

static bool parse_numbers(const char *line, const char *label,
                          uintmax_t *numbers, size_t count)
{
    size_t length = strlen(label);
    if (strncmp(line, label, length) != 0) {
        return false;
    }
    const char *cursor = line + length;
    for (size_t i = 0; i < count; ++i) {
        if (*cursor != ' ' || cursor[1] < '0' || cursor[1] > '9') {
            return false;
        }
        errno = 0;
        char *end;
        numbers[i] = strtoumax(cursor + 1, &end, 10);
        if (errno == ERANGE) {
            return false;
        }
        cursor = end;
    }
    return *cursor == '\0';
}

static bool read_numbers(FILE *file, const char *label,
                         uintmax_t *numbers, size_t count)
{
    char line[SAVE_LINE_CAPACITY];
    return read_line(file, line) == LINE_OK && parse_numbers(line, label, numbers, count);
}

/* ===================== 单局进度存档（dnd_save.txt） ===================== */

bool save_exists(void)
{
    return file_exists(save_path);
}

bool save_write(const GameState *game)
{
    char temp_path[TEMP_PATH_CAPACITY];
    FILE *file = open_temp_file(save_path, temp_path);
    if (file == NULL) {
        return false;
    }

    fprintf(file, "DNDSAVE 3\n");
    fprintf(file, "seed %" PRIu32 "\n", game->map_seed);
    fprintf(file, "progress %zu %d %d\n",
            game->room_id, game->floor_number, game->max_floor);
    fprintf(file, "random %" PRIu32 "\n", game->random_state);
    for (size_t i = 0; i < PARTY_SIZE; ++i) {
        fprintf(file, "member %zu %d\n", i, game->party.members[i].hp);
    }
    for (size_t i = 0; i < game->dungeon.room_count; ++i) {
        fprintf(file, "room %zu %d %d %d\n", i,
                game->rooms[i].visited ? 1 : 0,
                game->rooms[i].cleared ? 1 : 0,
                game->rooms[i].chest_opened ? 1 : 0);
    }
    for (size_t i = 0; i < game->ledger.count; ++i) {
        fprintf(file, "loot %s %d\n",
                game->ledger.items[i].name, game->ledger.items[i].value);
    }
    fputs("end\n", file);

    return finish_atomic_write(file, temp_path, save_path);
}

static bool read_loot_line(char *text, LootLedger *ledger)
{
    char *last_space = strrchr(text, ' ');
    uintmax_t value;
    if (last_space == NULL || !parse_numbers(last_space, "", &value, 1) ||
        value > (uintmax_t)(INT_MAX - ledger->total)) {
        return false;
    }
    *last_space = '\0';
    const LootItem *definition = dungeon_find_loot(text);
    if (definition == NULL) {
        return false;
    }
    LootItem item = {definition->name, (int)value};
    return loot_collect(ledger, &item, 1);
}

static bool read_save_body(FILE *file, GameState *game)
{
    uintmax_t fields[4];
    /* 1. 读取地图种子并重建整座地下城 */
    if (!read_numbers(file, "seed", fields, 1) || fields[0] > UINT32_MAX) {
        return false;
    }
    game->map_seed = (uint32_t)fields[0];
    dungeon_generate(&game->dungeon, game->map_seed);

    if (!party_init(&game->party) ||
        !loot_init(&game->ledger, dungeon_loot_capacity(&game->dungeon))) {
        return false;
    }

    /* 2. 读取当前房间与层数进度，并校验与重建地图一致 */
    if (!read_numbers(file, "progress", fields, 3) ||
        fields[0] >= game->dungeon.room_count ||
        fields[1] == 0 || fields[1] > game->dungeon.floor_count ||
        fields[2] == 0 || fields[2] > game->dungeon.floor_count) {
        return false;
    }
    game->room_id = (size_t)fields[0];
    game->floor_number = dungeon_room(&game->dungeon, game->room_id)->floor_number;
    game->max_floor = (int)fields[2];
    if (fields[1] != (uintmax_t)game->floor_number || game->max_floor < game->floor_number) {
        return false;
    }

    /* 3. 读取战斗随机状态 */
    if (!read_numbers(file, "random", fields, 1) || fields[0] > UINT32_MAX) {
        return false;
    }
    game->random_state = (uint32_t)fields[0];

    /* 4. 读取队员当前生命值 */
    for (size_t i = 0; i < PARTY_SIZE; ++i) {
        if (!read_numbers(file, "member", fields, 2) ||
            fields[0] != i || fields[1] > 99) {
            return false;
        }
        game->party.members[i].hp = (int)fields[1];
    }

    /* 5. 读取各房间访问、清理、宝箱状态 */
    for (size_t i = 0; i < game->dungeon.room_count; ++i) {
        if (!read_numbers(file, "room", fields, 4) ||
            fields[0] != i || fields[1] > 1 || fields[2] > 1 || fields[3] > 1) {
            return false;
        }
        game->rooms[i].visited = fields[1] != 0;
        game->rooms[i].cleared = fields[2] != 0;
        game->rooms[i].chest_opened = fields[3] != 0;
    }

    /* 6. 读取已收集战利品并校验 end 结尾与 EOF（防止截断或尾随脏数据） */
    char line[SAVE_LINE_CAPACITY];
    while (read_line(file, line) == LINE_OK) {
        if (strcmp(line, "end") == 0) {
            return fgetc(file) == EOF && !ferror(file);
        }
        if (strncmp(line, "loot ", 5) == 0) {
            if (!read_loot_line(line + 5, &game->ledger)) {
                return false;
            }
        } else {
            return false;
        }
    }
    return false;
}

bool save_read(GameState *game)
{
    FILE *file = fopen(save_path, "rb");
    if (file == NULL) {
        return false;
    }
    memset(game, 0, sizeof(*game));
    char header[SAVE_LINE_CAPACITY];
    bool success = read_line(file, header) == LINE_OK &&
                   strcmp(header, "DNDSAVE 3") == 0 &&
                   read_save_body(file, game);
    if (fclose(file) != 0) {
        success = false;
    }
    if (!success) {
        loot_destroy(&game->ledger);
    }
    return success;
}

bool save_clear(void)
{
#ifdef _WIN32
    return _unlink(save_path) == 0 || errno == ENOENT;
#else
    return unlink(save_path) == 0 || errno == ENOENT;
#endif
}

/* ===================== 永久档案（dnd_profile.txt） ===================== */

bool profile_exists(void)
{
    return file_exists(profile_path);
}

bool profile_write(const Profile *profile)
{
    char temp_path[TEMP_PATH_CAPACITY];
    FILE *file = open_temp_file(profile_path, temp_path);
    if (file == NULL) {
        return false;
    }

    fprintf(file, "DNDPROFILE 1\n");
    fprintf(file, "stats %d %d %d\n",
            profile->best_floor, profile->victories, profile->defeats);
    for (size_t i = 0; i < profile->bestiary.count; ++i) {
        fprintf(file, "monster %s\n", profile->bestiary.entries[i]->name);
    }
    for (size_t i = 0; i < profile->history_count; ++i) {
        const RunRecord *r = &profile->history[i];
        fprintf(file, "run %" PRIu32 " %d %d %d\n",
                r->map_seed, r->victory ? 1 : 0, r->max_floor, r->total_value);
    }
    fputs("end\n", file);

    return finish_atomic_write(file, temp_path, profile_path);
}

static bool read_profile_body(FILE *file, Profile *profile)
{
    uintmax_t fields[4];
    if (!read_numbers(file, "stats", fields, 3) ||
        fields[0] > DUNGEON_FLOOR_COUNT ||
        fields[1] > INT_MAX || fields[2] > INT_MAX) {
        return false;
    }
    profile->best_floor = (int)fields[0];
    profile->victories = (int)fields[1];
    profile->defeats = (int)fields[2];

    char line[SAVE_LINE_CAPACITY];
    while (read_line(file, line) == LINE_OK) {
        if (strcmp(line, "end") == 0) {
            return fgetc(file) == EOF && !ferror(file);
        }
        if (strncmp(line, "monster ", 8) == 0) {
            const Character *monster = dungeon_find_monster(line + 8);
            if (monster == NULL) {
                return false;
            }
            bestiary_add(&profile->bestiary, monster);
        } else if (strncmp(line, "run ", 4) == 0) {
            if (!parse_numbers(line, "run", fields, 4) ||
                fields[0] > UINT32_MAX || fields[1] > 1 ||
                fields[2] == 0 || fields[2] > DUNGEON_FLOOR_COUNT ||
                fields[3] > INT_MAX) {
                return false;
            }
            if (profile->history_count >= HISTORY_CAPACITY) {
                return false;
            }
            profile->history[profile->history_count++] = (RunRecord){
                .map_seed = (uint32_t)fields[0],
                .victory = fields[1] != 0,
                .max_floor = (int)fields[2],
                .total_value = (int)fields[3]
            };
        } else {
            return false;
        }
    }
    return false;
}

bool profile_read(Profile *profile)
{
    profile_init(profile);
    FILE *file = fopen(profile_path, "rb");
    if (file == NULL) {
        return false;
    }
    char header[SAVE_LINE_CAPACITY];
    bool success = read_line(file, header) == LINE_OK &&
                   strcmp(header, "DNDPROFILE 1") == 0 &&
                   read_profile_body(file, profile);
    if (fclose(file) != 0) {
        success = false;
    }
    if (!success) {
        profile_init(profile);
    }
    return success;
}
