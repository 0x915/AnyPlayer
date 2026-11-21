# third_party

依赖不提交到仓库。运行 `scripts/bootstrap.ps1` 生成：

```
third_party/
└─ mpv/
   ├─ include/mpv/*.h
   ├─ libmpv-2.dll
   └─ mpv-2.lib        # 由 dumpbin + lib 生成（MSVC 导入库）
```

`third_party/*` 已在 `.gitignore` 中忽略，仅保留本文件。
