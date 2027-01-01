# er_overlay 离线实机探针

此工具用于验证[逻辑帧调研](../../docs/er_overlay_update_research.md)。它只支持调研中的 Steam 1.17.2 文件，检查磁盘 SHA-256、游戏绑定和内存入口字节后才启用观测。普通构建不输出此 DLL。请单独离线使用，不要同时加载 `er_overlay.dll`、minimap 或其他 mod。

## 构建和运行

在仓库根目录执行。把后续命令的 `$me3` 设为本机 ME3 可执行文件路径。

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --target overlay_probe
```

先退出游戏。下例使用当前 Steam 用户的 `ER0000.sl2` 副本。若 `ER0000.ovp` 或其备份已存在，请使用新的测试文件名并同步修改启动参数。每次启动前应确认 ME3 没有加载其他配置。

```powershell
$ErrorActionPreference = 'Stop'
if (Get-Process eldenring -ErrorAction SilentlyContinue) { throw 'Exit the game first' }
$account = 76561197960265728L + [long](Get-ItemProperty 'HKCU:\Software\Valve\Steam\ActiveProcess').ActiveUser
$folder = "$env:APPDATA\EldenRing\$account"
$original = "$folder\ER0000.sl2"
$copy = "$folder\ER0000.ovp"
if ((Test-Path $copy) -or (Test-Path "$copy.bak")) { throw 'Test save already exists' }
$hash = (Get-FileHash $original).Hash
[IO.File]::Copy($original, $copy, $false)
if ((Get-FileHash $copy).Hash -ne $hash) { throw 'Save copy mismatch' }
$probe = (Resolve-Path build/tests/Release/overlay_probe.dll).Path
& $me3 launch --game eldenring --online=false --no-mem-patch=true --savefile ER0000.ovp --native $probe
```

先在 ME3 日志核对 `start_online: false`、`savefile: Some("ER0000.ovp")` 和实际打开副本的记录，再进入人物。ME3 默认内存替换与本探针的堆销毁观测点冲突，因此只在本次启动关闭该选项。退出后比较 `(Get-FileHash $original).Hash -eq $hash`，保留原存档。

## 采样流程

1. 在标题画面停留数秒，再读档。进入游戏后保持可见至少 10 秒。探针运行现有 minimap 的地图采集代码，跳过资源解压、第三方标记和绘制。地图可见时每隔 2 秒请求一批 8 个游戏资源，共 4 批，每批提交后立即放弃一半。
2. 用 F6 标记手动操作的时间点，分别测试打开和关闭地图、传送、死亡复活、返回标题、再次读档和切换角色。记录每个标记对应的实际操作。另测窗口拖动、不同帧率与菜单暂停。按键需保持约 0.2 秒。
3. F8 可停止探针的文件请求，保留帧采集和销毁观测。测试关停时的未完成请求时，在首批请求开始后操作，另开一轮完成全量请求。正常从游戏菜单退出，避免强行结束进程丢失销毁记录。

## 读取报告

DLL 同目录会生成 `probe-进程号.bin`，约 64 MiB，每条记录 64 字节。可以在游戏运行时读取。若同一进程号的文件已存在，工具会拒绝覆盖。日志含进程内地址，建议只分享汇总。文件写满后不再追加。

```powershell
$trace = Get-ChildItem (Split-Path $probe) -Filter 'probe-*.bin' | Sort-Object CreationTime | Select-Object -Last 1
python tests/overlay_probe/report.py $trace.FullName
# 正常退出后再执行完整性检查
python tests/overlay_probe/report.py $trace.FullName --final
```

- `enter / join / exit / sample` 分别对应调度入口、等待完成、调度返回和样本。`join` 检查状态 4 和阶段 -1。允许安装期间首个调度未被记录而先收到等待回调，单列为 `during_install`。
- `valid_us`、`steady_us` 和 `collect_us` 分别统计有效采集、复用缓存和刷新 PARAM 时的微秒耗时。`to_scene_ms` 是采样记录到下一次观察到它的场景提交间隔，不代表 GPU 显示延迟。`interval_ms` 包括加载和窗口停顿。
- `lifecycle` 记录相对秒数、释放路径、进入或离开、线程和当前调度序号。`transitions` 记录相对秒数、调度序号、有效性和地图代次。单看可见性切换不能判定发生了死亡或传送，需与实机操作对照。
- `--final` 检查未配对的调度与请求、采样重叠、提交和完成时序、关键事件是否出现。退出码为 0 只表示已记录的事件通过这些检查。仍需人工核对场景覆盖范围、游戏线程和耗时。
