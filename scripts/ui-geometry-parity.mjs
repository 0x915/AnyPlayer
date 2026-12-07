#!/usr/bin/env node
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// UiGeometry.js 与 scripts/ui-geometry-model.py 的逐步比对。
// 用法：python scripts/ui-geometry-model.py dump && node scripts/ui-geometry-parity.mjs
// （模型是权威规格；这里保证 QML 用的 JS 实现与它逐位一致）
import { readFileSync } from "node:fs";
import vm from "node:vm";

const src = readFileSync(new URL("../src/ui/qml/theme/UiGeometry.js", import.meta.url), "utf8")
    .replace(/^\s*\.pragma\s+library\s*$/m, "");
const exports_ = ["make", "video", "videoX", "setLeftVisible", "setRightVisible",
                  "resizeLeftTo", "resizeRightTo", "withWindow", "withWork", "withDocks",
                  "setLeftVisibleFixed", "setRightVisibleFixed",
                  "resizeLeftFixed", "resizeRightFixed"];
const sandbox = {};
vm.createContext(sandbox);
vm.runInContext(src + `\nthis.UiGeometry = {${exports_.join(",")}};`, sandbox);
const G = sandbox.UiGeometry;

const spec = JSON.parse(readFileSync(new URL("../build/ui-geometry-parity.json", import.meta.url), "utf8"));
const work = { x: spec.work.x, y: spec.work.y, width: spec.work.width, height: spec.work.height };

let g = G.make(work, spec.video, spec.videoX, spec.dockLeft, spec.dockRight,
               spec.leftOn, spec.rightOn, spec.h);

const fail = (i, expected, actual) => {
    console.error(`第 ${i} 步不一致\n  期望: ${JSON.stringify(expected)}\n  实际: ${JSON.stringify(actual)}`);
    process.exit(1);
};

const cmp = (i) => {
    const exp = spec.states[i];
    const act = { x: g.x, w: g.w, h: g.h, left: g.left, right: g.right };
    for (const k of Object.keys(exp))
        if (exp[k] !== act[k]) fail(i, exp, act);
};
cmp(0);

spec.seq.forEach((step, i) => {
    switch (step.op) {
    case "left":    g = G.resizeLeftTo(g, step.arg); break;
    case "right":   g = G.resizeRightTo(g, step.arg); break;
    case "close_l": g = G.setLeftVisible(g, false); break;
    case "open_l":  g = G.setLeftVisible(g, true); break;
    case "close_r": g = G.setRightVisible(g, false); break;
    case "open_r":  g = G.setRightVisible(g, true); break;
    }
    cmp(i + 1);
});

console.log(`UiGeometry.js 与 Python 模型逐步一致：${spec.seq.length} 步全部通过`);
