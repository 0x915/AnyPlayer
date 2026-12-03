.pragma library

// 工具栏按钮目录（MPC-HC 风格的可调工具栏）
var items = [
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
    { id: "playlist",   label: "播放列表面板",         icon: "qrc:/icons/playlist.svg",   kind: "icon", action: "panel",        core: true },
    { id: "fullscreen", label: "全屏",                icon: "qrc:/icons/fullscreen.svg", kind: "icon", action: "fullscreen",   core: true },
    { id: "settings",   label: "选项",                icon: "qrc:/icons/settings.svg",   kind: "icon", action: "settings",     core: true },
    { id: "spacer",     label: "弹性空白",            kind: "spacer" },
    { id: "sep",        label: "分隔符",              kind: "separator" }
];

var defaultLayout = "open,rewind,prev,play,stop,next,forward,time,spacer,mute,volume,percent,sep,playlist,fullscreen,settings";

function byId(id) {
    for (var i = 0; i < items.length; ++i) {
        if (items[i].id === id) return items[i];
    }
    return null;
}

function ids(str) {
    const text = (str && str.length > 0) ? str : defaultLayout;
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
