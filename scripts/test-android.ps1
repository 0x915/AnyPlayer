#requires -Version 7.0
<#
.SYNOPSIS
    Android 冒烟测试：全部输入通过 adb 注入（不操作模拟器窗口）。

.DESCRIPTION
    覆盖：启动 → 打开地址（文本输入/IME）→ 播放状态 → 视频单击 →
    长按菜单 → 菜单项点击 → 返回键。
    控件坐标来自 uiautomator 的可访问性树，不依赖截图缩放和固定分辨率。

.EXAMPLE
    .\scripts\test-android.ps1
    .\scripts\test-android.ps1 -Serial 127.0.0.1:16384
#>
param(
    [string]$Serial = "127.0.0.1:16384",
    [string]$Adb = "D:\Tools\Android\sdk\platform-tools\adb.exe",
    [string]$Package = "org.cpap.anyplayer",
    [string]$Activity = "org.qtproject.qt.android.bindings.QtActivity",
    [string]$Apk = "build-android\src\android-build\build\outputs\apk\debug\android-build-debug.apk",
    [string]$ShotDir = "build-android\android-shots"
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
New-Item -ItemType Directory -Force -Path $ShotDir | Out-Null

function Device-Adb([string[]]$Arguments) { & $Adb -s $Serial @Arguments }

function Tap([int]$x, [int]$y) {
    Device-Adb @("shell", "input", "tap", "$x", "$y") | Out-Null
}

function Key([int]$code) {
    Device-Adb @("shell", "input", "keyevent", "$code") | Out-Null
}

function Shot([string]$Name) {
    $path = Join-Path $ShotDir "$Name.png"
    cmd /c "`"$Adb`" -s $Serial exec-out screencap -p > `"$path`""
    Write-Host "  截图: $path"
}

function Display-Size {
    $text = (Device-Adb @("shell", "dumpsys", "window", "displays")) -join "`n"
    if ($text -match 'cur=(\d+)x(\d+)') {
        return @([int]$Matches[1], [int]$Matches[2])
    }
    throw "无法读取当前显示尺寸"
}

function Ui-Tree {
    Device-Adb @("shell", "uiautomator", "dump", "/sdcard/cpap-ui.xml") | Out-Null
    return (Device-Adb @("shell", "cat", "/sdcard/cpap-ui.xml")) -join "`n"
}

function Find-Center-ById($Raw, [string]$IdPart, [int]$Index = 0) {
    if (-not $Raw) { return $null }
    $pattern = 'resource-id="[^"]*' + [regex]::Escape($IdPart) + '[^"]*"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"'
    $ms = [regex]::Matches($Raw, $pattern)
    if ($ms.Count -eq 0) { return $null }
    if ($Index -lt 0) { $Index = $ms.Count + $Index }
    if ($Index -lt 0 -or $Index -ge $ms.Count) { return $null }
    $m = $ms[$Index]
    [int]$cx = ([int]$m.Groups[1].Value + [int]$m.Groups[3].Value) / 2
    [int]$cy = ([int]$m.Groups[2].Value + [int]$m.Groups[4].Value) / 2
    return @($cx, $cy)
}

function Find-Center-ByDesc($Raw, [string]$DescPart) {
    if (-not $Raw) { return $null }
    $pattern = 'content-desc="[^"]*' + [regex]::Escape($DescPart) + '[^"]*"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"'
    $m = [regex]::Match($Raw, $pattern)
    if (-not $m.Success) { return $null }
    [int]$cx = ([int]$m.Groups[1].Value + [int]$m.Groups[3].Value) / 2
    [int]$cy = ([int]$m.Groups[2].Value + [int]$m.Groups[4].Value) / 2
    if ($cx -le 0 -and $cy -le 0) { return $null }
    return @($cx, $cy)
}

$size = Display-Size
$W = $size[0]; $H = $size[1]
Write-Host "==> 设备 $Serial  ${W}x${H}"

if (Test-Path $Apk) {
    Write-Host "==> 安装 APK"
    Device-Adb @("install", "-r", (Resolve-Path $Apk).Path) | Select-Object -Last 1
}

Write-Host "==> 启动（打开地址对话框）"
Device-Adb @("logcat", "-c") | Out-Null
Device-Adb @("shell", "am", "force-stop", $Package) | Out-Null
Device-Adb @("shell", "am", "start", "-n", "$Package/$Activity",
             "--es", "applicationArguments", "--open-url") | Out-Null
Start-Sleep -Seconds 5
Shot "01-launch"

Write-Host "==> 文本输入：点输入框 → 输入 → 回车"
$field = Find-Center-ById (Ui-Tree) "MpcTextField"
if (-not $field) { $field = @([int]($W / 2), [int]($H * 0.49)) }
Tap $field[0] $field[1]
Start-Sleep -Milliseconds 700
Device-Adb @("shell", "input", "text", "x") | Out-Null
Start-Sleep -Milliseconds 500
Shot "02-ime-text"
Key 66
Start-Sleep -Seconds 2
Shot "03-playing"

$videoX = [int]($W / 2)
$videoY = [int]($H * 0.4)

Write-Host "==> 视频单击（Playback.Toggle）"
Tap $videoX $videoY
Start-Sleep -Seconds 1
Shot "04-single-tap"

Write-Host "==> 视频长按（Ui.ContextMenu）"
Device-Adb @("shell", "input", "swipe", "$videoX", "$videoY",
             "$videoX", "$videoY", "900") | Out-Null
Start-Sleep -Seconds 1
Shot "05-long-press"

Write-Host "==> 菜单第一项“打开文件…”（验证菜单可点击）"
$openItem = Find-Center-ById (Ui-Tree) "MpcMenuItem" 0
if ($openItem) {
    Tap $openItem[0] $openItem[1]
    Start-Sleep -Seconds 2
    Shot "06-menu-open-file"
    Key 4          # 关闭系统文件选择器
    Start-Sleep -Seconds 1
} else {
    Write-Warning "未找到菜单项"
}

Write-Host "==> 工具栏“选项”"
$gear = Find-Center-ByDesc (Ui-Tree) "Ctrl+,"
if ($gear) {
    Tap $gear[0] $gear[1]
    Start-Sleep -Seconds 2
    Shot "07-options"
    Key 4          # 关闭选项窗口
    Start-Sleep -Seconds 1
    Shot "08-options-closed"
} else {
    Write-Warning "未找到选项按钮"
}

Write-Host "==> 返回键"
Key 4
Start-Sleep -Seconds 1
Shot "09-back"

Write-Host ""
Write-Host "==> [cpap] 日志" -ForegroundColor Cyan
Device-Adb @("logcat", "-d") |
    Select-String -Pattern "\[cpap\]" |
    Select-Object -Last 20 |
    ForEach-Object { $_.Line }

Write-Host ""
Write-Host "截图目录: $ShotDir" -ForegroundColor Green
