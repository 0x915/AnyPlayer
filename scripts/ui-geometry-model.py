#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""侧板栏 / 主窗体几何模型（权威规格 + 自检）。

在实装到 QML 之前先把「输入 → 输出」定死：
   输入 = 用户动作（拖哪一侧的中缝/开关哪个面板/最大化…）
   输出 = (窗口 x, 窗口 width, 左板栏宽, 右板栏宽)

同时窗口内部组件的布局由这两个宽度唯一决定：
   video = window - left - right           （视频 + 控制条那一列）
   video 的屏幕左边缘 = windowX + left

不变量（每次转换后都断言）：
  I1  窗口高度不变（所有施加侧板栏动作都不改高度）
  I2  窗口不越出工作区：workLeft <= x，x + w <= workRight —— 中缝拖动例外（见 I3）
  I3  中缝拖动只改「面板宽度 + 窗口的一条边」：画面/控制条宽度一点不变，
      贴住工作区后那条边继续往外走（窗口可以伸出屏幕），绝不用压缩画面代替平移
  I4  开关面板不改 video 的屏幕位置与宽度
  I5  幂等：同样的目标重复应用不产生变化
  I6  可逆：+d 再 -d 回到原状态（空间允许时）
  I7  固定边永不被推动：左缝拖动时左边缘不动，右缝拖动时右边缘不动
"""

from dataclasses import dataclass, replace

MIN_LEFT = 160
MIN_RIGHT = 200
MIN_WINDOW = 640
MIN_VIDEO = 160


@dataclass(frozen=True)
class Work:
    x: int = 0
    y: int = 0
    w: int = 2275
    h: int = 1251

    @property
    def right(self) -> int:
        return self.x + self.w


@dataclass(frozen=True)
class Geom:
    """唯一状态源。QML 里的布局必须全部从这里读，不能再各自推导。"""

    x: int
    y: int
    w: int
    h: int
    left: int          # 已生效的左板栏宽度（0 = 未显示）
    right: int         # 已生效的右板栏宽度（0 = 未显示）
    dock_left: int     # 期望宽度（持久化用；开关面板时不清零）
    dock_right: int
    work: Work

    # ---- 派生量：UI 只许用这些 ----
    @property
    def video(self) -> int:
        return self.w - self.left - self.right

    @property
    def video_x(self) -> int:
        return self.x + self.left

    def replaced(self, **kw) -> "Geom":
        return replace(self, **kw)


def make(work: Work, video_w: int, video_x: int, dock_left: int, dock_right: int,
         left_on: bool, right_on: bool, h: int) -> Geom:
    """按「video 宽度 + 屏幕左边缘 + 面板期望宽度」构造初始状态。"""
    left = dock_left if left_on else 0
    right = dock_right if right_on else 0
    w = video_w + left + right
    x = video_x - left
    # 放不下就整体右移（保持 video 位置的前提下尽量满足）
    x = min(x, work.right - w)
    x = max(x, work.x)
    w = min(w, work.right - x)
    return Geom(x=x, y=work.y, w=w, h=h, left=left, right=right,
                dock_left=dock_left, dock_right=dock_right, work=work)


# ---------------------------------------------------------------- 转场

def set_left_visible(g: Geom, on: bool) -> Geom:
    """开关左板栏：video 屏幕位置与宽度不变（I4）。"""
    target = g.dock_left if on else 0
    d = target - g.left
    if d == 0:
        return g
    shift = d
    if d > 0:                                    # 向左外扩，受工作区左边界限制
        shift = min(d, max(0, g.x - g.work.x))
    return g.replaced(x=g.x - shift, w=g.w + d, left=target)


def set_right_visible(g: Geom, on: bool) -> Geom:
    """开关右板栏：ideo 位置与宽度不变，只改窗口宽度（受右边界限制）。"""
    target = g.dock_right if on else 0
    d = target - g.right
    if d == 0:
        return g
    if d > 0:                                    # 右边缘撞边界就到此为止
        d = min(d, max(0, g.work.right - (g.x + g.w)))
        target = g.right + d
    return g.replaced(w=g.w + d, right=target)


def resize_left_to(g: Geom, target: int) -> Geom:
    """拖左板栏中缝：左边缘（固定边）永不动，右边缘等距移动。

    加宽时窗口整条向右长出去：画面/控制条/右板栏整体右移，宽度一点不变（规则 1）。
    窗口允许越过工作区右边界 —— 这是「中缝拖到屏幕边上之后还能继续加宽」的唯一办法，
    否则只能压缩画面（旧实现就是这样：贴边后向右拖只会把画面压小、右侧组件原地不动，
    看起来像「拖不动」）。收窄时右边缘左移，画面宽度同样不变；窗口不小于 MIN_WINDOW。
    """
    d = max(MIN_LEFT, target) - g.left
    if d == 0:
        return g
    d = max(d, min(MIN_WINDOW - g.w, 0))                       # 窗口不能被收得比最小宽度还小
    if d == 0:
        return g
    return g.replaced(w=g.w + d, left=g.left + d)


def resize_right_to(g: Geom, target: int) -> Geom:
    """拖右板栏中缝：右边缘（固定边）永不动，左边缘等距移动。

    加宽时窗口整条向左长出去：画面/控制条/左板栏整体左移，宽度一点不变（规则 2）；
    同样允许越过工作区左边界。收窄时左边缘右移，画面宽度不变，窗口不小于 MIN_WINDOW。
    """
    d = max(MIN_RIGHT, target) - g.right
    if d == 0:
        return g
    d = max(d, min(MIN_WINDOW - g.w, 0))
    if d == 0:
        return g
    return g.replaced(x=g.x - d, w=g.w + d, right=g.right + d)


def maximize(g: Geom) -> Geom:
    """最大化：窗口归工作区，面板从 video 里让位（宽度不变，video 变小）。"""
    return g.replaced(x=g.work.x, y=g.work.y, w=g.work.w, h=g.work.h)


# ---------------------------------------------------------------- 断言

EPS = 1e-9


def check(g: Geom, before: Geom | None, op: str, allow_video_shift: bool = False) -> None:
    def ok(cond, msg):
        if not cond:
            raise AssertionError(f"{op}: {msg}  state={g} before={before}")

    ok(g.w > 0, "窗口宽度必须为正")
    if before is not None and op.startswith("resize"):
        ok(g.w >= min(before.w, MIN_WINDOW), f"窗口被收到 {g.w} < {MIN_WINDOW}")
    ok(g.left >= 0 and g.right >= 0, "面板宽度不能为负")
    ok(g.video >= 0, f"video 宽度不能为负（{g.video}）")
    ok(before is None or g.h == before.h, "I1 高度必须不变")
    if before is not None and op not in ("maximize",) and not op.startswith("resize"):
        # I2：窗口不越出工作区。中缝拖动不受这条约束 —— 贴边后继续拖会把窗口推到
        # 屏幕外（换来的正是「画面宽度不变、右侧组件跟着平移」）；但也只有中缝拖动
        # 能把它推出去：开关面板绝不再往外推一点。
        ok(g.x >= min(before.x, before.work.x), f"I2 越出工作区左边界 x={g.x}")
        ok(g.x + g.w <= max(before.x + before.w, before.work.right),
           f"I2 越出工作区右边界 right={g.x + g.w}")
    if before is not None and op.startswith("resize"):
        # I3：中缝拖动只改「面板宽度 + 窗口的一条边」，画面/控制条宽度一点不变
        #     （绝不用压缩画面代替平移）；I7：固定的那条窗口边永不被推动。
        ok(g.video == before.video, f"I3 画面宽度变了 {before.video}->{g.video}")
        if g.left != before.left:
            ok(g.x == before.x, f"I7 左边缘被推动了 {before.x}->{g.x}")
        if g.right != before.right:
            ok(g.x + g.w == before.x + before.w, "I7 右边缘被推动了")
    if before is not None and op.startswith("set_"):
        ok(g.video == before.video, f"I4 video 宽度变了 {before.video}->{g.video}")
        # 只有「打开面板但屏幕那一侧已经没有余量」时，video 才不得不平移；
        # 这是物理限制（面板必须插在窗口边与 video 之间），此时仍保证宽度不变。
        if not allow_video_shift:
            ok(g.video_x == before.video_x,
               f"I4 video 屏幕位置变了 {before.video_x}->{g.video_x}")


def run(g: Geom, op: str, fn, allow_video_shift: bool = False) -> Geom:
    nxt = fn(g)
    check(nxt, g, op, allow_video_shift)
    return nxt


# ---------------------------------------------------------------- 自检

def main() -> int:
    work = Work(w=2275, h=1251)
    g = make(work, video_w=1000, video_x=400, dock_left=200, dock_right=300,
             left_on=True, right_on=True, h=700)
    print("初始:", g)
    assert g.video == 1000 and g.left == 200 and g.right == 300

    # --- 规则 1/3：左缝 ---
    b = g
    g = run(g, "resize_left+60", lambda s: resize_left_to(s, s.left + 60))
    assert (g.x, g.w, g.left, g.video) == (b.x, b.w + 60, b.left + 60, b.video), g
    g = run(g, "resize_left-60", lambda s: resize_left_to(s, s.left - 60))
    assert g == b, (g, b)                                   # I6 可逆
    print("左缝 +/-60 OK:", g)

    # --- 规则 2/3：右缝 ---
    g = run(g, "resize_right+60", lambda s: resize_right_to(s, s.right + 60))
    assert (g.x, g.w, g.right, g.video) == (b.x - 60, b.w + 60, b.right + 60, b.video), g
    g = run(g, "resize_right-60", lambda s: resize_right_to(s, s.right - 60))
    assert g == b, (g, b)
    print("右缝 +/-60 OK:", g)

    # --- I5 幂等 ---
    once = resize_left_to(g, g.left + 30)
    twice = resize_left_to(once, g.left + 30)               # 同一目标再应用一次
    assert once == twice, (once, twice)
    g = resize_left_to(g, g.left)                           # 归位
    print("幂等 OK")

    # --- 规则 6：撞到屏幕边界后继续拖，窗口越过工作区继续平移，画面宽度不变 ---
    edge = g.replaced(x=g.work.right - g.w)                 # 右边缘贴屏
    after = resize_left_to(edge, edge.left + 60)
    assert after.x == edge.x, after                          # 固定边不动、中缝跟随指针
    assert after.left == edge.left + 60, after
    assert after.w == edge.w + 60, after                      # 窗口向右长出去
    assert after.video == edge.video, after                   # 画面宽度不变（不压缩画面）
    edge2 = g.replaced(x=g.work.x)                            # 左边缘贴屏
    after2 = resize_right_to(edge2, edge2.right + 60)
    assert after2.x + after2.w == edge2.x + edge2.w, after2
    assert after2.right == edge2.right + 60, after2
    assert after2.w == edge2.w + 60, after2
    assert after2.video == edge2.video, after2
    # 窗口收到最小宽度才彻底停住
    tiny = g.replaced(w=MIN_WINDOW)
    assert resize_left_to(tiny, tiny.left - 200) == tiny
    assert resize_right_to(tiny, tiny.right - 200) == tiny
    print("贴边后继续平移 OK（固定边不动、画面宽度不变）")

    # --- 规则 4/5：开关面板 ---
    g2 = g.replaced(x=g.work.x + 300)
    b2 = g2
    g2 = run(g2, "set_left_off", lambda s: set_left_visible(s, False))
    assert (g2.x, g2.w, g2.left) == (b2.x + b2.left, b2.w - b2.left, 0), g2
    assert g2.video == b2.video and g2.video_x == b2.video_x
    g2 = run(g2, "set_left_on", lambda s: set_left_visible(s, True))
    assert g2 == b2, (g2, b2)
    g2 = run(g2, "set_right_off", lambda s: set_right_visible(s, False))
    assert g2.w == b2.w - b2.right and g2.right == 0
    g2 = run(g2, "set_right_on", lambda s: set_right_visible(s, True))
    assert g2 == b2, (g2, b2)
    print("开关面板 OK（可逆、video 不动）")

    # --- 随机序列：不变量始终成立 ---
    import random
    rnd = random.Random(1234)
    s = g
    for i in range(4000):
        op = rnd.choice(["left", "right", "close_l", "open_l", "close_r", "open_r"])
        prev = s
        # 打开面板但那一侧余量不足 → 允许 video 平移（宽度仍不变）
        if op == "open_l":
            need = prev.dock_left - prev.left
            loose = (prev.x - prev.work.x) < need
        elif op == "open_r":
            need = prev.dock_right - prev.right
            loose = (prev.work.right - (prev.x + prev.w)) < need
        else:
            loose = False
        if op == "left":
            s = resize_left_to(s, s.left + rnd.randint(-80, 80))
        elif op == "right":
            s = resize_right_to(s, s.right + rnd.randint(-80, 80))
        elif op == "close_l":
            s = set_left_visible(s, False)
        elif op == "open_l":
            s = set_left_visible(s, True)
        elif op == "close_r":
            s = set_right_visible(s, False)
        else:
            s = set_right_visible(s, True)
        check(s, prev, "resize" if op in ("left", "right") else "set_x", loose)
    print("随机 4000 步 OK:", s)

    # --- 最大化 ---
    m = maximize(g)
    assert m.x == work.x and m.w == work.w and m.video == work.w - m.left - m.right
    print("最大化 OK:", m)
    return 0


def dump_parity(path: str, steps: int = 500, seed: int = 99) -> None:
    """把随机序列与逐步结果写成 JSON，供 node 侧（UiGeometry.js）做逐项比对。"""
    import json
    import random

    work = Work(w=2275, h=1251)
    g = make(work, video_w=1000, video_x=400, dock_left=200, dock_right=300,
             left_on=True, right_on=True, h=700)
    rnd = random.Random(seed)
    seq = []
    states = [{"x": g.x, "w": g.w, "h": g.h, "left": g.left, "right": g.right}]
    for _ in range(steps):
        op = rnd.choice(["left", "right", "close_l", "open_l", "close_r", "open_r"])
        if op == "left":
            delta = rnd.randint(-80, 80)
            seq.append({"op": "left", "arg": g.left + delta})
            g = resize_left_to(g, g.left + delta)
        elif op == "right":
            delta = rnd.randint(-80, 80)
            seq.append({"op": "right", "arg": g.right + delta})
            g = resize_right_to(g, g.right + delta)
        elif op == "close_l":
            seq.append({"op": "close_l"})
            g = set_left_visible(g, False)
        elif op == "open_l":
            seq.append({"op": "open_l"})
            g = set_left_visible(g, True)
        elif op == "close_r":
            seq.append({"op": "close_r"})
            g = set_right_visible(g, False)
        else:
            seq.append({"op": "open_r"})
            g = set_right_visible(g, True)
        states.append({"x": g.x, "w": g.w, "h": g.h, "left": g.left, "right": g.right})
    with open(path, "w", encoding="utf-8") as f:
        json.dump({"work": {"x": work.x, "y": work.y, "width": work.w, "height": work.h},
                   "video": 1000, "videoX": 400,
                   "dockLeft": 200, "dockRight": 300,
                   "leftOn": True, "rightOn": True, "h": 700,
                   "seq": seq, "states": states}, f)
    print("parity dump:", path, len(seq), "steps")


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1 and sys.argv[1] == "dump":
        dump_parity("build/ui-geometry-parity.json")
        raise SystemExit(0)
    raise SystemExit(main())
