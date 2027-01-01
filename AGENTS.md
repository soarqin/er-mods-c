# er_param 和 er_overlay 的 API 同步更新规则

修改以下模块的公开接口时，**必须在同一变更中同步更新接口代码、对应的公开头文件注释和该模块的使用文档**。仅修改实现但改变了调用方可观察的行为时也适用。两个模块都受影响时，分别更新两份文档。

| 模块 | 接口声明和相关类型 | 导出表 | 独立使用文档 |
| --- | --- | --- | --- |
| er_param | [er_param_api.h](src/mods/er_param/include/er_param/er_param_api.h)、[param.h](src/mods/er_param/include/er_param/param.h) 及关联的公开类型 | [provider.c](src/mods/er_param/src/provider.c) | [er_param/API.md](src/mods/er_param/API.md) |
| er_overlay | [er_overlay_api.h](src/mods/er_overlay/include/er_overlay/er_overlay_api.h)、[keys.h](src/mods/er_overlay/include/er_overlay/keys.h) | [provider.c](src/mods/er_overlay/src/provider.c) | [er_overlay/API.md](src/mods/er_overlay/API.md) |

## 修改要求

1. 核对导出名、函数表、结构体布局、枚举、宏和实际实现。兼容扩展只在函数表末尾追加成员，保留旧成员的顺序、类型和语义。新增成员时同步更新提供方的 `api_version`、成员绑定和文档中的最低版本。`er_overlay` 还要核对 `size`。破坏兼容性的改动须给出旧客户端的处理办法和迁移示例，避免旧客户端按原布局调用新表。
2. 在公开声明旁写明用途、参数单位和可空性、返回值、失败条件、线程限制、回调时序、所有权和失效时机中适用的内容。删除、重命名或弃用时一并清理过时注释和示例。
3. 保持每份 `API.md` 可独立使用。同步更新构建依赖、DLL 加载顺序、获取接口和版本检查、调用与清理示例、错误处理。若 README 或仓库内调用方也引用了变化的用法，一并更新。

## 提交前检查

- 对照导出表逐项检查声明、注释和文档，确认没有新增但未说明的成员，也没有仍推荐已删除接口的示例。
- 在 Windows x64 上编译受影响的文档示例。以下 PowerShell 命令按文档顺序合并同一模块的 C 代码块，使用 Clang 检查声明和调用。
- 构建受影响的提供方和调用方，运行现有测试。说明验证结果和未覆盖的运行时场景。缺少对应注释或文档更新时，接口变更尚未完成。

```powershell
foreach ($name in 'er_param', 'er_overlay') {
    $dir = "src/mods/$name"
    $guide = Get-Content -Raw -Encoding UTF8 "$dir/API.md"
    $samples = [regex]::Matches($guide, '(?ms)^```c\r?\n(.*?)^```')
    if (!$samples.Count) { throw "No C examples in $dir/API.md" }
    $code = ($samples | ForEach-Object { $_.Groups[1].Value }) -join "`n"
    $code | clang -std=c11 -D_CRT_SECURE_NO_WARNINGS -Wall -Wextra -Werror -I "$dir/include" -fsyntax-only -x c -
    if ($LASTEXITCODE) { throw "Check failed for $dir/API.md" }
}
```

已有启用 `BUILD_TESTING` 的 `build` 目录时，在仓库根目录执行以下命令。

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
