.pragma library

// 工具栏按钮目录（MPC-HC 风格的可调工具栏）
var items = [
    { id: "panelLeft",  label: "左侧板栏",            icon: "qrc:/icons/panel-left.svg", kind: "icon", action: "panelLeft",    core: true },
    { id: "open",       label: "打开文件",           icon: "qrc:/icons/folder.svg",     kind: "icon", action: "open",         core: true },
    { id: "rewind",     label: "后退 30 秒",          icon: "qrc:/icons/rewind.svg",     kind: "icon", action: "seekLargeBack", compactHidden: true },
    { id: "prev",       label: "后退 5 秒",           icon: "qrc:/icons/prev.svg",       kind: "icon", action: "seekSmallBack", compactHidden: true },
    { id: "play",       label: "播放 / 暂停",         icon: "qrc:/icons/play.svg",       kind: "icon", action: "play",         core: true },
    { id: "stop",       label: "停止",                icon: "qrc:/icons/stop.svg",       kind: "icon", action: "stop",         core: true },
    { id: "next",       label: "前进 5 秒",           icon: "qrc:/icons/next.svg",       kind: "icon", action: "seekSmallFwd", compactHidden: true },
    { id: "forward",    label: "前进 30 秒",          icon: "qrc:/icons/forward.svg",    kind: "icon", action: "seekLargeFwd", compactHidden: true },
    { id: "time",       label: "当前 / 总时长",        kind: "time" },
    { id: "mute",       label: "静音",                icon: "qrc:/icons/volume.svg",     kind: "icon", action: "mute",         core: true },
    { id: "volume",     label: "音量滑块",            kind: "volume", compactHidden: true },
    { id: "percent",    label: "音量百分比",          kind: "percent", compactHidden: true },
    { id: "playlist",   label: "右侧板栏",            icon: "qrc:/icons/playlist.svg",   kind: "icon", action: "panel",        core: true },
    { id: "fullscreen", label: "全屏",                icon: "qrc:/icons/fullscreen.svg", kind: "icon", action: "fullscreen",   core: true },
    { id: "settings",   label: "选项",                icon: "qrc:/icons/settings.svg",   kind: "icon", action: "settings",     core: true },
    { id: "spacer",     label: "弹性空白",            kind: "spacer" },
    { id: "sep",        label: "分隔符",              kind: "separator" }
];

var defaultLayout = "panelLeft,open,rewind,prev,play,stop,next,forward,time,spacer,mute,volume,percent,sep,fullscreen,settings,playlist";

function byId(id) {
    for (var i = 0; i < items.length; ++i) {
        if (items[i].id === id) return items[i];
    }
    return null;
}

/// 左右侧板栏按钮固定在工具栏两端：左侧板栏在最左，右侧板栏在最右。
/// 保存过的旧布局也按这个规则归一化（其它按钮的相对顺序保持不变）。
function withEdgeButtons(text) {
    const parts = text.split(",").map(function (s) { return s.trim(); })
                      .filter(function (id) { return id && id !== "panelLeft" && id !== "playlist"; });
    return ["panelLeft"].concat(parts, ["playlist"]).join(",");
}

function ids(str) {
    var text = (str && str.length > 0) ? str : defaultLayout;
    if (str && str.length > 0) text = withEdgeButtons(text);
    const out = [];
    const seen = {};
    const parts = text.split(",");
    for (var i = 0; i < parts.length; ++i) {
        const id = parts[i].trim();
        if (!id || !byId(id)) continue;
        const repeatable = (id === "sep" || id === "spacer");
        if (seen[id] && !repeatable) continue;
        seen[id] = true;
        out.push(id);
    }
    return out;
}

function parse(str) {
    const list = ids(str);
    const out = [];
    for (var i = 0; i < list.length; ++i) out.push(byId(list[i]));
    return out;
}

function joined(list) {
    return list.join(",");
}

function label(id) {
    const item = byId(id);
    return item ? item.label : id;
}
