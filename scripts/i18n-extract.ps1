# SPDX-License-Identifier: LGPL-2.1-or-later
<#
.SYNOPSIS
  从 QML/JS 源码里提取 qsTr() 文案，生成/更新翻译源文件 translations/zh_CN.json。
.DESCRIPTION
  源语言是简体中文（源码里直接写中文），所以 zh_CN.json 的值与键相同（恒等目录），
  它就是提交给 Crowdin 的「源文件」；其它语言的 <locale>.json 由 Crowdin 下发。
  已存在的翻译值不会被覆盖（只补齐/删除键）。
.EXAMPLE
  pwsh scripts/i18n-extract.ps1
#>
param(
    [string]$Root = (Join-Path $PSScriptRoot ".."),
    [string]$OutFile = "translations/zh_CN.json"
)

$ErrorActionPreference = "Stop"
$rootFull = (Resolve-Path $Root).Path
$qmlRoot = Join-Path $rootFull "src/ui/qml"
$outFull = Join-Path $rootFull $OutFile

if (-not (Test-Path $qmlRoot)) { throw "找不到 QML 目录: $qmlRoot" }

# 匹配 qsTr("a") / qsTr("a" + "b")，支持转义引号
$pattern = 'qsTr\(\s*"((?:[^"\\]|\\.)*)"(?:\s*\+\s*"((?:[^"\\]|\\.)*)")*\s*\)'

function Unescape-Qml([string]$s) {
    return $s.Replace('\n', "`n").Replace('\t', "`t").Replace('\"', '"').Replace('\\', '\')
}

$strings = New-Object System.Collections.Generic.SortedSet[string]
$count = 0

Get-ChildItem -Path $qmlRoot -Recurse -Include *.qml, *.js | ForEach-Object {
    $text = Get-Content -Raw -Encoding UTF8 $_.FullName
    foreach ($m in [regex]::Matches($text, $pattern)) {
        # 逐个捕获组拼回完整文案（可能由多段字符串相加）
        $parts = @()
        for ($g = 1; $g -lt $m.Groups.Count; $g++) {
            if ($m.Groups[$g].Success) { $parts += (Unescape-Qml $m.Groups[$g].Value) }
        }
        if ($parts.Count -eq 0) { continue }
        [void]$strings.Add(($parts -join ""))
        $count++
    }
}

# 读取已有目录，保留已有译文
$existing = @{}
if (Test-Path $outFull) {
    $json = Get-Content -Raw -Encoding UTF8 $outFull | ConvertFrom-Json
    foreach ($p in $json.PSObject.Properties) { $existing[$p.Name] = $p.Value }
}

$ordered = [ordered]@{}
foreach ($s in $strings) {
    if ($existing.ContainsKey($s) -and $existing[$s]) { $ordered[$s] = $existing[$s] }
    else { $ordered[$s] = $s }   # 源语言：原文即译文
}

$dir = Split-Path $outFull -Parent
if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }

$jsonText = $ordered | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText($outFull, $jsonText + "`n", (New-Object System.Text.UTF8Encoding($false)))

"已提取 $($strings.Count) 条文案（匹配 $count 处）→ $OutFile"
