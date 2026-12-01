import re
import subprocess
import sys
import time
import unittest
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory

# 种子 0 的标准通关路线：
# 1 层：入口 -> 储藏室（开宝箱）-> 入口 -> 巡逻厅（打怪）-> 下行楼梯间
# 2 层：上行楼梯间 -> 密藏室（开宝箱）-> 上行楼梯间 -> 暗影偏厅（打怪）-> 首领室（打怪）
PATROL_TARGETS = "2 1 1".split()
CRYPT_TARGETS = "2 2 2 1 1 1 1".split()
BOSS_TARGETS = "2 2 2".split() + ["1"] * 9

SEED0_START_TO_PATROL_CLEAR = ["1", "2"] + PATROL_TARGETS
SEED0_FULL_VICTORY = (
    ["1", "1", "3", "2", "2"]
    + PATROL_TARGETS
    + ["2", "2", "1", "3", "1", "3"]
    + CRYPT_TARGETS
    + ["1"]
    + BOSS_TARGETS
)


class GameTests(unittest.TestCase):
    binary: Path

    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name)
        self.save = self.work / "dnd_save.txt"
        self.profile = self.work / "dnd_profile.txt"

    def run_game(self, choices, seed=0, error_pattern=None):
        result = subprocess.run(
            [str(self.binary), "--seed", str(seed)],
            input="".join(f"{choice}\n" for choice in choices),
            capture_output=True,
            encoding="utf-8",
            cwd=self.work,
            timeout=10,
        )
        if error_pattern is None:
            self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
            self.assertEqual(result.stderr, "")
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertRegex(result.stderr, error_pattern)
        return result.stdout

    @contextmanager
    def game_at_prompt(self, choices, marker, prompt, seed=0):
        log_path = self.work / "game.log"
        with log_path.open("wb") as log, subprocess.Popen(
            [str(self.binary), "--seed", str(seed)],
            stdin=subprocess.PIPE,
            stdout=log,
            stderr=subprocess.STDOUT,
            cwd=self.work,
            encoding="utf-8",
        ) as process:
            try:
                process.stdin.write("".join(f"{choice}\n" for choice in choices))
                process.stdin.flush()
                deadline = time.monotonic() + 10
                while True:
                    output = log_path.read_text(encoding="utf-8", errors="replace")
                    if marker in output and output.endswith(prompt):
                        break
                    if process.poll() is not None or time.monotonic() >= deadline:
                        self.fail(f"未到达 {marker!r} 后的提示 {prompt!r}\n{output}")
                    time.sleep(0.01)
                yield process, log_path
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=10)

    def summary_items(self, output):
        return [
            (name, int(value))
            for name, value in re.findall(
                r"^\[结算\] (.+)（价值 (\d+)）$", output, re.MULTILINE
            )
        ]

    def extract_map_block(self, output):
        match = re.search(
            r"\[当前层地图\][\s\S]+?\[BFS 最短路径\][^\n]+", output
        )
        self.assertIsNotNone(match, output)
        return match.group(0)

    def test_title_screen_stats_and_empty_profile(self):
        output = self.run_game(["3", "4", "5", "2", "0"])
        self.assertIn("DND 地下城探险", output)
        self.assertIn("1. 开始", output)
        self.assertIn("2. 继续", output)
        self.assertIn("3. 人物属性", output)
        self.assertIn("4. 怪物图鉴", output)
        self.assertIn("5. 历史记录", output)
        self.assertIn("当前层数：0   历史最远层数：0", output)

        # 精简后的角色属性：战士打击、游侠斩击、法师法术，不含未使用的 SP / 声望
        self.assertIn("战士｜攻击类型 打击", output)
        self.assertIn("游侠｜攻击类型 斩击", output)
        self.assertIn("法师｜攻击类型 法术", output)
        self.assertNotIn("声望", output)
        self.assertNotIn("SP", output)

        self.assertIn("[怪物图鉴] 还没有遇到过任何怪物。", output)
        self.assertIn("[历史记录] 通关 0 次  战败 0 次  历史最远层数 0", output)
        self.assertIn("没有可以继续的存档。", output)

    def test_seed_reproducibility_and_variation(self):
        # 种子 42 入口有 2 个出口，查看地图选项为 3；重复运行应得到完全一致的地图与 BFS 路径
        first = self.run_game(["1", "3"], seed=42)
        self.save.unlink()
        second = self.run_game(["1", "3"], seed=42)
        self.save.unlink()

        map_42_a = self.extract_map_block(first)
        map_42_b = self.extract_map_block(second)
        self.assertEqual(map_42_a, map_42_b)

        # 种子 0 入口有 3 个出口，查看地图选项为 4，生成的拓扑应不同于种子 42
        other = self.run_game(["1", "4"], seed=0)
        map_0 = self.extract_map_block(other)
        self.assertNotEqual(map_42_a, map_0)
        self.assertIn("[BFS 最短路径] 前往下行楼梯间", map_0)

    def test_full_victory_loot_sorting_and_permanent_profile(self):
        output = self.run_game(SEED0_FULL_VICTORY + ["0"], seed=0)
        self.assertIn("[结果] 通关", output)
        self.assertIn("[地图种子] 0", output)
        self.assertIn("法师对地精斥候造成了6点伤害（法术）", output)
        self.assertIn(
            "[先攻] 游侠(速度 12) 法师(速度 9) 洞穴蝠(速度 9) 地精斥候(速度 7) 战士(速度 6)",
            output,
        )

        # 战利品按插入排序降序结算
        items = self.summary_items(output)
        self.assertEqual(
            [value for _, value in items],
            [40, 27, 25, 23, 21, 19, 14, 11, 10, 8, 7],
        )
        self.assertIn("[总价值] 205", output)
        self.assertFalse(self.save.exists())
        self.assertTrue(self.profile.exists())

        # 重启新进程后，图鉴、历史最远层数与 Top-5 战绩均已永久保留
        reopened = self.run_game(["4", "5", "0"], seed=999)
        self.assertIn("当前层数：0   历史最远层数：2", reopened)
        self.assertIn("[怪物图鉴] 已永久记录 5 种（按名称有序）", reopened)
        self.assertIn("地牢领主｜攻击类型 打击", reopened)
        self.assertIn("骷髅哨兵｜攻击类型 斩击", reopened)
        self.assertIn("[历史记录] 通关 1 次  战败 0 次  历史最远层数 2", reopened)
        self.assertIn("1. 种子 0｜通关｜到达第 2 层｜总价值 205", reopened)

    def test_defeat_keeps_prior_rewards_and_updates_profile(self):
        # 构造一个全队残血且停在首领室外的合法检查点，进入首领室触发全员倒地
        self.save.write_text(
            "DNDSAVE 3\n"
            "seed 0\n"
            "progress 7 2 2\n"
            "random 0\n"
            "member 0 2\nmember 1 1\nmember 2 1\n"
            "room 0 1 0 0\nroom 1 1 0 0\nroom 2 0 0 0\nroom 3 0 0 0\nroom 4 1 1 0\n"
            "room 5 1 0 0\nroom 6 0 0 0\nroom 7 1 1 0\nroom 8 0 0 0\nroom 9 0 0 0\n"
            "loot 蓝晶石 23\n"
            "loot 雕花银杯 14\n"
            "end\n",
            encoding="utf-8",
        )
        # 继续 -> 前往首领室(1) -> 攻击地牢领主(1) -> 全员被首领与影侍击败
        output = self.run_game(["2", "1", "1", "1", "1", "0"])
        self.assertIn("[结果] 全员倒地", output)
        self.assertIn("[结算] 蓝晶石（价值 23）", output)
        self.assertIn("[结算] 雕花银杯（价值 14）", output)
        self.assertIn("[总价值] 37", output)
        self.assertFalse(self.save.exists())

        reopened = self.run_game(["5", "0"])
        self.assertIn("[历史记录] 通关 0 次  战败 1 次  历史最远层数 2", reopened)
        self.assertIn("1. 种子 0｜战败｜到达第 2 层｜总价值 37", reopened)

    def test_continue_reconstructs_map_from_saved_seed(self):
        # 种子 0 推进到第 2 层上行楼梯间后退出
        self.run_game(SEED0_START_TO_PATROL_CLEAR + ["2", "2", "6", "4", "0"], seed=0)
        self.assertTrue(self.save.exists())

        # 用不同的命令行种子启动并选择“继续”，必须按存档内 map_seed=0 重建同一张图
        resumed = self.run_game(["2", "5", "6", "4", "0"], seed=9999)
        self.assertIn("当前层数：2   历史最远层数：2", resumed)
        self.assertIn("[继续探险] 地图种子 0", resumed)
        self.assertIn("[地点] 第 2 层 · 上行楼梯间", resumed)
        self.assertIn("小队生命  战士 34  游侠 28  法师 22", resumed)
        self.assertIn("[当前层地图] 第 2 层（地图种子 0）", resumed)
        self.assertIn("[BFS 最短路径] 前往首领室（2 步）：上行楼梯间 -> 暗影偏厅 -> 首领室", resumed)

    def test_new_game_only_replaces_save_after_confirmation(self):
        self.run_game(SEED0_START_TO_PATROL_CLEAR, seed=0)
        original = self.save.read_bytes()

        for choices in (["1"], ["1", "", "0"], ["1", "0", "0"]):
            with self.subTest(choices=choices):
                cancelled = self.run_game(choices, seed=42)
                self.assertIn("开始新探险会覆盖现有存档。", cancelled)
                self.assertNotIn("[地点]", cancelled)
                self.assertEqual(self.save.read_bytes(), original)

        restarted = self.run_game(["1", "1"], seed=42)
        self.assertIn("[新探险] 地图种子 42", restarted)
        self.assertIn("[地点] 第 1 层 · 入口", restarted)
        self.assertIn(b"seed 42\n", self.save.read_bytes())

    def test_new_game_requires_confirmation_for_unreadable_save(self):
        original = b"DNDSAVE 99\n"
        self.save.write_bytes(original)

        cancelled = self.run_game(["1", "0", "0"])
        self.assertIn("开始新探险会覆盖现有存档。", cancelled)
        self.assertEqual(self.save.read_bytes(), original)

    def test_attack_target_invalid_input_retries(self):
        output = self.run_game(["1", "2", "99", "x" * 300, "2", "2"], seed=0)
        self.assertIn("[开战] 巡逻通道", output)
        self.assertIn("请输入有效编号。", output)
        self.assertIn("输入过长，请重新输入编号。", output)
        self.assertIn("该目标已经倒地，请重新选择。", output)
        self.assertIn("游侠对洞穴蝠造成了7点伤害（斩击），洞穴蝠当前剩余血量：0。", output)
        self.assertIn("[结果] 已退出探险", output)

    def test_eof_during_battle_restores_prebattle_checkpoint(self):
        output = self.run_game(["1", "2", "2", "1"], seed=0)
        self.assertIn("[开战] 巡逻通道", output)
        self.assertIn("洞穴蝠当前剩余血量：0", output)
        self.assertIn("法师当前剩余血量：22", output)
        self.assertIn("[结果] 已退出探险", output)
        self.assertNotIn("[战利品结算]", output)

        resumed = self.run_game(["2"], seed=0)
        self.assertIn("[开战] 巡逻通道", resumed)
        self.assertIn("小队生命  战士 34  游侠 28  法师 24", resumed)
        self.assertIn("洞穴蝠（生命 7）", resumed)
        self.assertIn("地精斥候（生命 10）", resumed)

    def test_battle_victory_and_downstairs_saved_before_next_input(self):
        with self.game_at_prompt(
            SEED0_START_TO_PATROL_CLEAR, "[清理] 巡逻厅", "探索操作 > ", seed=0
        ):
            pass

        resumed = self.run_game(["2", "2", "2"], seed=0)
        self.assertIn("[地点] 第 1 层 · 巡逻厅", resumed)
        self.assertNotIn("[开战] 巡逻通道", resumed)
        self.assertIn("[地点] 第 2 层 · 上行楼梯间", resumed)

        with self.game_at_prompt(
            ["2"], "[地点] 第 2 层 · 上行楼梯间", "探索操作 > ", seed=0
        ):
            pass

        reopened = self.run_game(["2"], seed=0)
        title, _, _ = reopened.partition("[继续探险]")
        self.assertIn("当前层数：2   历史最远层数：2", title)

    def test_unwritable_save_reports_error(self):
        self.save.mkdir()
        error = r"(保存|存档).*dnd_save\.txt|dnd_save\.txt.*(保存|存档)"
        self.run_game(["1", "1"], error_pattern=error)
        self.assertTrue(self.save.is_dir())

    def test_failed_battle_checkpoint_does_not_report_rewards(self):
        with self.game_at_prompt(
            ["1", "2"], "[开战] 巡逻通道", "攻击目标 > ", seed=0
        ) as (process, log):
            self.save.rename(self.work / "previous_save.txt")
            self.save.mkdir()
            process.communicate(
                "".join(f"{target}\n" for target in PATROL_TARGETS), timeout=10
            )

            output = log.read_text(encoding="utf-8")
            self.assertNotEqual(process.returncode, 0, output)
            self.assertIn("无法保存存档 dnd_save.txt。", output)
            self.assertNotIn("[清理]", output)
            self.assertNotIn("[获得]", output)

    def test_crlf_truncated_and_trailing_dos_eof_saves(self):
        self.run_game(["1"], seed=0)
        raw = self.save.read_bytes()

        # CRLF 换行应可正常恢复
        lines = raw.splitlines()
        self.save.write_bytes(b"\r\n".join(lines) + b"\r\n")
        resumed = self.run_game(["2"], seed=0)
        self.assertIn("[地点] 第 1 层 · 入口", resumed)

        # 截断存档应被拒绝
        kept = raw.splitlines(keepends=True)
        self.save.write_bytes(b"".join(kept[:-1]))
        bad_trunc = self.run_game(["2", "0"], seed=0)
        self.assertIn("无法读取存档 dnd_save.txt。", bad_trunc)
        self.assertNotIn("[地点]", bad_trunc)

        # end 后附带 DOS EOF 脏数据应被拒绝
        self.save.write_bytes(raw + b"\x1aextra data\n")
        bad_tail = self.run_game(["2", "0"], seed=0)
        self.assertIn("无法读取存档 dnd_save.txt。", bad_tail)
        self.assertNotIn("[地点]", bad_tail)

    def test_history_top5_ranking_and_cap(self):
        # 写入 5 条历史记录后，再通关一局总价值 205 的新记录，应插入第 1 位并淘汰末位
        self.profile.write_text(
            "DNDPROFILE 1\n"
            "stats 2 5 0\n"
            "monster 洞穴蝠\n"
            "run 10 1 2 180\n"
            "run 11 1 2 160\n"
            "run 12 1 2 140\n"
            "run 13 1 2 120\n"
            "run 14 1 2 100\n"
            "end\n",
            encoding="utf-8",
        )
        self.run_game(SEED0_FULL_VICTORY + ["0"], seed=0)
        history_out = self.run_game(["5", "0"], seed=0)
        self.assertIn("[历史记录] 通关 6 次  战败 0 次  历史最远层数 2", history_out)
        self.assertIn("1. 种子 0｜通关｜到达第 2 层｜总价值 205", history_out)
        self.assertIn("5. 种子 13｜通关｜到达第 2 层｜总价值 120", history_out)
        self.assertNotIn("种子 14", history_out)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("用法：python3 tests/test_game.py <dnd 可执行文件>")
    GameTests.binary = Path(sys.argv.pop(1)).resolve()
    unittest.main()
