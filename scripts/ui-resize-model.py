#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""无边框主窗体「拖边/拖角缩放」的权威模型 + 闭环自检。

为什么需要闭环自检：
    拖左边/上边时窗口自身会移动，QML 拿到的 `centroid.scenePosition` 是**窗口内坐标**，
    窗口一动它就跟着反向漂。用「本次 scenePos - 按下时 scenePos」算位移会形成正反馈：
    窗口先右移 dx，指针的 sceneX 就变小 dx，下一帧算出 -dx 又把它推回去 —— 肉眼看到的就是
    「抖得厉害 + 边缘永远跟不上指针」。只做纸面推理很容易漏，这里把它写成仿真：
    * 指针只有**全局坐标**在动；
    * 每帧按窗口实际位置把全局坐标折算成窗口内坐标（与 QML 运行时一致）；
    * 把算出的矩形应用到窗口，下一帧继续。

    于是 old_* 会失败（这就是当前 bug 的数值复现），new_* 必须通过全部不变量。

不变量（对每次单方向/单角落的拖动都成立）：
    1. 被拖动的那条边最终与指针重合（误差 = 0）；
    2. 对侧边完全不动（拖左/上边时不移动对侧边，而是回推 x/y）；
    3. 相邻边不动（拖左边不改变 y/h... 除非开了等比，见 4）；
    4. 开等比时，画面区宽高比 == 视频宽高比（±1px 取整误差），且未被拖动的对侧边仍固定；
    5. 尺寸不小于最小尺寸时，被拖动的边到达最小尺寸后**停止**，对侧边不动；
    6. 逐帧位移单调（不出现正负交替），即无抖动。

用法：
    python scripts/ui-resize-model.py
"""

from __future__ import annotations

import math

LEFT, TOP, RIGHT, BOTTOM = 1, 2, 4, 8


class Rect:
    __slots__ = ("x", "y", "w", "h")

    def __init__(self, x: float, y: float, w: float, h: float):
        self.x, self.y, self.w, self.h = float(x), float(y), float(w), float(h)

    @property
    def right(self) -> float:
        return self.x + self.w

    @property
    def bottom(self) -> float:
        return self.y + self.h

    def copy(self) -> "Rect":
        return Rect(self.x, self.y, self.w, self.h)

    def __repr__(self) -> str:
        return f"Rect(x={self.x:.1f}, y={self.y:.1f}, w={self.w:.1f}, h={self.h:.1f})"


# ---------------------------------------------------------------- 旧算法（有 bug）
def old_resize(start: Rect, edges: int, dx: float, dy: float,
               min_w: float, min_h: float,
               aspect: float = 0.0, extra_w: float = 0.0, extra_h: float = 0.0) -> Rect:
    """Main.qml 改动前的 updateResize：位移用窗口内坐标 => 正反馈。"""
    x, y, w, h = start.x, start.y, start.w, start.h
    if edges & LEFT:
        w = start.w - dx
        x = start.x + dx
    if edges & RIGHT:
        w = start.w + dx
    if edges & TOP:
        h = start.h - dy
        y = start.y + dy
    if edges & BOTTOM:
        h = start.h + dy
    w = max(min_w, w)
    h = max(min_h, h)

    if aspect > 0:
        horizontal = bool(edges & (LEFT | RIGHT))
        if horizontal:
            video_w = max(1, w - extra_w)
            h = round(video_w / aspect) + extra_h
            if h < min_h:
                h = min_h
                w = round((h - extra_h) * aspect) + extra_w
        else:
            video_h = max(1, h - extra_h)
            w = round(video_h * aspect) + extra_w
            if w < min_w:
                w = min_w
                h = round((w - extra_w) / aspect) + extra_h
        if edges & LEFT:
            x = start.x + start.w - w
        if edges & TOP:
            y = start.y + start.h - h
    return Rect(x, y, w, h)


# ---------------------------------------------------------------- 新算法（MPC-HC 风格）
def new_resize(start: Rect, edges: int, dx: float, dy: float,
               min_w: float, min_h: float,
               aspect: float = 0.0, extra_w: float = 0.0, extra_h: float = 0.0) -> Rect:
    """按边求矩形：只移动被拖动的那条边；对侧边永远不动。"""
    left, top = start.x, start.y
    right, bottom = start.right, start.bottom

    if edges & LEFT:
        left = start.x + dx
    if edges & RIGHT:
        right = start.right + dx
    if edges & TOP:
        top = start.y + dy
    if edges & BOTTOM:
        bottom = start.bottom + dy

    # 最小尺寸：只把「被拖动的边」推回去，不动对侧边（旧实现直接改 x 会连带滑动整窗）
    if right - left < min_w:
        if edges & LEFT:
            left = right - min_w
        else:
            right = left + min_w
    if bottom - top < min_h:
        if edges & TOP:
            top = bottom - min_h
        else:
            bottom = top + min_h

    # 等比：宽度定高度（拖左右边/角），高度定宽度（拖上下边）；未拖动的对侧边保持不动
    if aspect > 0:
        horizontal = bool(edges & (LEFT | RIGHT))
        vertical = bool(edges & (TOP | BOTTOM))
        if horizontal or not vertical:
            video_w = max(1.0, (right - left) - extra_w)
            h = round(video_w / aspect) + extra_h
            if edges & TOP:
                top = bottom - h       # 拖上边 -> 下边是不动的对侧边
            else:
                bottom = top + h
        else:
            video_h = max(1.0, (bottom - top) - extra_h)
            w = round(video_h * aspect) + extra_w
            if edges & LEFT:
                left = right - w       # 拖左边 -> 右边是不动的对侧边
            else:
                right = left + w

        # 等比后仍要满足最小尺寸（最小尺寸优先，此时比例由视频黑边吸收）
        if right - left < min_w:
            if edges & LEFT:
                left = right - min_w
            else:
                right = left + min_w
        if bottom - top < min_h:
            if edges & TOP:
                top = bottom - min_h
            else:
                bottom = top + min_h

    return Rect(left, top, right - left, bottom - top)


# ---------------------------------------------------------------- 闭环仿真
def simulate(algo, edges: int, start: Rect, p0: tuple[float, float],
             p1: tuple[float, float], steps: int = 60, hold: int = 0,
             min_w: float = 640, min_h: float = 400,
             aspect: float = 0.0, extra_w: float = 0.0, extra_h: float = 0.0):
    """模拟真实拖动：指针只有全局坐标在变，窗口内坐标由窗口当前位置折算。

    hold：到达终点后再保持指针不动若干帧（人手停住时窗口该停住，不该继续跳）。
    返回 (最终矩形, 每帧矩形列表)。
    """
    win = start.copy()
    frames = [win.copy()]
    for i in range(1, steps + hold + 1):
        t = min(1.0, i / steps)
        gx = p0[0] + (p1[0] - p0[0]) * t
        gy = p0[1] + (p1[1] - p0[1]) * t

        if algo is old_resize:
            # 旧实现：位移取自「本次窗口内坐标 - 按下时窗口内坐标」（两者基准都是按下时的窗口位置）
            scene_x, scene_y = gx - win.x, gy - win.y
            press_scene_x, press_scene_y = p0[0] - start.x, p0[1] - start.y
            dx, dy = scene_x - press_scene_x, scene_y - press_scene_y
        else:
            # 新实现：全局坐标（= 窗口当前位置 + 窗口内坐标，与窗口移动无关）
            dx, dy = gx - p0[0], gy - p0[1]

        win = algo(start, edges, dx, dy, min_w, min_h, aspect, extra_w, extra_h)
        frames.append(win.copy())
    return win, frames


# ---------------------------------------------------------------- 位移原点的三种取法
# 真实世界只有指针的全局坐标 g(t) 在动；Qt 交给 QML 的是「窗口内坐标」 scene = g - X，
# X 是窗口的实际位置。下面三种取法的差别只在「用哪个原点换算成位移」：
#
#   anchored      —— 原点 = 固定边（拖左边时是右边缘）。固定边在屏幕上不动，指针相对它的
#                    偏移就不动；而固定边是**我们自己保持**的，不需要回读窗口位置。
#   global_ok     —— 原点 = 窗口位置 + 窗口内坐标。窗口位置读得到且同步时没问题。
#   global_none   —— 平台不提供窗口位置（Wayland 无 toplevel 坐标；或某些平台返回 0）。
#   global_stale  —— 窗口位置读回落后一帧（写几何后 WM 尚未处理完时的典型情况）。
def _simulate_offset(mode: str, edges: int, start: Rect,
                     p0: tuple[float, float], p1: tuple[float, float],
                     steps: int = 60, min_w: float = 640, min_h: float = 400,
                     aspect: float = 0.0, extra_w: float = 0.0, extra_h: float = 0.0):
    win = start.copy()
    prev = start.copy()
    frames = [win.copy()]

    anchor_x = (lambda r: r.w) if edges & LEFT else (lambda r: 0.0)
    anchor_y = (lambda r: r.h) if edges & TOP else (lambda r: 0.0)

    def report(r: Rect) -> tuple[float, float]:
        if mode == "global_none":
            return 0.0, 0.0
        if mode == "global_stale":
            return prev.x, prev.y
        return r.x, r.y

    # 按下时：scene0 = p0 - start.x
    press_offset = (p0[0] - start.x - anchor_x(start), p0[1] - start.y - anchor_y(start))
    rx, ry = report(start)
    press_global = (rx + (p0[0] - start.x), ry + (p0[1] - start.y))

    for i in range(1, steps + 1):
        t = i / steps
        gx = p0[0] + (p1[0] - p0[0]) * t
        gy = p0[1] + (p1[1] - p0[1]) * t
        scene = (gx - win.x, gy - win.y)     # Qt 用**真实**窗口位置折算

        if mode == "anchored":
            dx = scene[0] - anchor_x(win) - press_offset[0]
            dy = scene[1] - anchor_y(win) - press_offset[1]
        else:
            rx, ry = report(win)
            dx = rx + scene[0] - press_global[0]
            dy = ry + scene[1] - press_global[1]

        prev = win.copy()
        win = new_resize(start, edges, dx, dy, min_w, min_h, aspect, extra_w, extra_h)
        frames.append(win.copy())
    return win, frames


def check(name: str, cond: bool, detail: str = "") -> None:
    if not cond:
        raise AssertionError(f"{name} 失败 {detail}")
    print(f"  {name} OK {detail}".rstrip())


def main() -> int:
    start = Rect(200, 120, 1280, 720)
    min_w, min_h = 640, 400
    aspect, extra_w, extra_h = 16 / 9, 280.0, 118.0

    print("== 1. 旧算法：拖左边 120px（复现抖动/不跟随）")
    p0 = (start.x, start.y + start.h / 2)
    final, frames = simulate(old_resize, LEFT, start, p0, (p0[0] + 120, p0[1]), steps=30)
    print(f"  指针应在 left={p0[0] + 120:.0f}，旧算法停在 {final.x:.0f}"
          f"（差 {p0[0] + 120 - final.x:.0f}，约一半）")
    check("旧算法只跟到一半（数学不动点是起点与指针的中点）",
          abs(final.x - (p0[0] + 120)) > 40)

    # 指针匀速每帧 1px：正确实现边缘每帧都动；旧实现每两帧才动一次 => 视觉抖动
    def stalls(algo):
        _, fr = simulate(algo, LEFT, start, p0, (p0[0] + 20, p0[1]), steps=20)
        return sum(1 for i in range(len(fr) - 1)
                   if round(fr[i + 1].x) == round(fr[i].x))

    old_stalls = stalls(old_resize)
    new_stalls = stalls(new_resize)
    print(f"  指针每帧 +1px 时「边缘一帧不动」的次数：旧={old_stalls}/20，新={new_stalls}/20")
    check("旧算法边缘卡顿（抖动来源）", old_stalls >= 8)
    check("新算法边缘逐帧跟随", new_stalls == 0)

    print("\n== 2. 新算法：四条边 + 四个角")
    cases = [
        ("左边缘 右移 120", LEFT, (start.x, start.y + 300), (start.x + 120, start.y + 300)),
        ("右边缘 左移 120", RIGHT, (start.right, start.y + 300), (start.right - 120, start.y + 300)),
        ("上边缘 下移 90", TOP, (start.x + 400, start.y), (start.x + 400, start.y + 90)),
        ("下边缘 上移 90", BOTTOM, (start.x + 400, start.bottom), (start.x + 400, start.bottom - 90)),
        ("左上角 (+70,+50)", LEFT | TOP, (start.x, start.y), (start.x + 70, start.y + 50)),
        ("右下角 (-70,-50)", RIGHT | BOTTOM, (start.right, start.bottom),
         (start.right - 70, start.bottom - 50)),
    ]
    for label, edges, a, b in cases:
        final, frames = simulate(new_resize, edges, start, a, b)
        # 1) 被拖动的边与指针重合
        if edges & LEFT:
            check(label + " 左边跟随指针", abs(final.x - b[0]) < 0.51, f"x={final.x:.0f}")
            check(label + " 右边不动", abs(final.right - start.right) < 0.01)
        if edges & RIGHT:
            check(label + " 右边跟随指针", abs(final.right - b[0]) < 0.51, f"right={final.right:.0f}")
            check(label + " 左边不动", abs(final.x - start.x) < 0.01)
        if edges & TOP:
            check(label + " 上边跟随指针", abs(final.y - b[1]) < 0.51, f"y={final.y:.0f}")
            check(label + " 下边不动", abs(final.bottom - start.bottom) < 0.01)
        if edges & BOTTOM:
            check(label + " 下边跟随指针", abs(final.bottom - b[1]) < 0.51, f"bottom={final.bottom:.0f}")
            check(label + " 上边不动", abs(final.y - start.y) < 0.01)
        # 2) 逐帧单调（无抖动）
        key_x = [f.x for f in frames]
        key_y = [f.y for f in frames]
        mono = (all(b2 >= a2 for a2, b2 in zip(key_x, key_x[1:]))
                and all(b2 >= a2 for a2, b2 in zip(key_y, key_y[1:])))
        rev_mono = (all(b2 <= a2 for a2, b2 in zip(key_x, key_x[1:]))
                    and all(b2 <= a2 for a2, b2 in zip(key_y, key_y[1:])))
        check(label + " 逐帧单调无抖动", mono or rev_mono)

    print("\n== 3. 最小尺寸：拖左边缘往右越过最小宽度")
    final, _ = simulate(new_resize, LEFT, start, (start.x, 300), (start.x + 1000, 300),
                        min_w=640, min_h=400)
    check("宽度停在最小宽度", abs(final.w - 640) < 0.51, f"w={final.w:.0f}")
    check("对侧边（右边）不动", abs(final.right - start.right) < 0.01)

    print("\n== 4. 等比：拖左边缘")
    final, _ = simulate(new_resize, LEFT, start, (start.x, 300), (start.x + 160, 300),
                        aspect=aspect, extra_w=extra_w, extra_h=extra_h)
    video_w = final.w - extra_w
    video_h = final.h - extra_h
    check("画面区比例 == 视频比例", abs(video_w / video_h - aspect) < 0.01,
          f"{video_w:.0f}x{video_h:.0f}")
    check("上边不动（次数方向不拖动）", abs(final.y - start.y) < 0.51)
    check("右边不动", abs(final.right - start.right) < 0.01)

    print("\n== 5. 等比：拖上边缘（宽高比与下边固定）")
    final, _ = simulate(new_resize, TOP, start, (800, start.y), (800, start.y + 140),
                        aspect=aspect, extra_w=extra_w, extra_h=extra_h)
    video_w, video_h = final.w - extra_w, final.h - extra_h
    check("画面区比例 == 视频比例", abs(video_w / video_h - aspect) < 0.01,
          f"{video_w:.0f}x{video_h:.0f}")
    check("下边不动", abs(final.bottom - start.bottom) < 0.01)
    check("左边不动", abs(final.x - start.x) < 0.51)

    print("\n== 6. 等比 + 最小尺寸")
    final, _ = simulate(new_resize, LEFT, start, (start.x, 300), (start.x + 900, 300),
                        aspect=aspect, extra_w=extra_w, extra_h=extra_h)
    check("宽度不小于最小宽度", final.w >= 640 - 1, f"w={final.w:.0f}")

    print("\n== 7. 位移原点：固定边（当前实现）vs 窗口位置")
    cases7 = [
        ("左边缘", LEFT, (start.x, start.y + 300), (start.x + 120, start.y + 300)),
        ("右边缘", RIGHT, (start.right, start.y + 300), (start.right - 120, start.y + 300)),
        ("上边缘", TOP, (start.x + 400, start.y), (start.x + 400, start.y + 90)),
        ("下边缘", BOTTOM, (start.x + 400, start.bottom),
         (start.x + 400, start.bottom - 90)),
        ("左上角", LEFT | TOP, (start.x, start.y), (start.x + 70, start.y + 50)),
        ("右下角", RIGHT | BOTTOM, (start.right, start.bottom),
         (start.right - 70, start.bottom - 50)),
    ]
    for label, edges, a, b in cases7:
        anchored, _ = _simulate_offset("anchored", edges, start, a, b)
        g, _ = _simulate_offset("global_ok", edges, start, a, b)
        check(f"{label} 两种原点一致",
              abs(anchored.x - g.x) < 0.51 and abs(anchored.y - g.y) < 0.51
              and abs(anchored.w - g.w) < 0.51 and abs(anchored.h - g.h) < 0.51,
              f"{anchored.x:.0f},{anchored.y:.0f} {anchored.w:.0f}x{anchored.h:.0f}")

    print("\n== 8. 窗口位置读不回来 / 落后一帧时")
    p0 = (start.x, start.y + 300)
    p1 = (start.x + 120, start.y + 300)
    good, _ = _simulate_offset("anchored", LEFT, start, p0, p1)
    check("固定边原点精确跟随指针", abs(good.x - p1[0]) < 0.51, f"x={good.x:.0f}")
    for mode, label in (("global_none", "读不到窗口位置（恒 0）"),
                        ("global_stale", "窗口位置落后一帧")):
        bad, _ = _simulate_offset(mode, LEFT, start, p0, p1)
        print(f"  {label}：全局原点停在 {bad.x:.0f}（应在 {p1[0]:.0f}）"
              f"，固定边原点 {good.x:.0f}")
        check(f"{label} 时全局原点明显失效", abs(bad.x - p1[0]) > 20)

    print("\n全部通过。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
