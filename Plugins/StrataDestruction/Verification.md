# Strata 联调记录

本轮环境为 Win64、UE 5.9 源码版。各项为开发机实测，功能回归与发布门槛分别记录。地图与脚本路径均相对 Enchanter 工程。测试日志保存在 Saved/Logs，重复执行会轮换部分日志。

## 策划验收顺序

1. 打开 /Game/Maps/SD_AuthoringGround，在「窗口 → Strata 地形与结构破坏」中选中 Training，定位后检查保护带、地表、支撑点与预测坑形。按[使用说明](Source/SDEditor/策划使用说明.md)校验，修改预设后再烘焙。地图切换后重新选区。
2. 在 /Game/Enchanter/Lvl_Test 使用原来的投弹器，分别命中泥地、保护道路和东侧路障。检查投弹器只提交一次地形请求，以及道路和建筑的不同反馈。
3. 在 /Game/Maps/SD_ProofGround 观察中央试验墙、两侧刻度与远处的载具区。按 J 运行车辆和 AI。独立地图的预设 DA_SD_ProofImpact 用于偏心冲量演示，不会改写项目的通用命中预设。
4. 分区与四种独立扩展按[地图操作手册](TravelAndExpansion.md)逐个播放。常规区域保留三角网格碰撞。

## 回归证据

| 范围 | 脚本 | 观察 |
|---|---|---|
| G01、G02、S01 与蓝图 | Test-SD.ps1 | 整数核、分块边界、回滚、快照和承重图用例通过。ProofGround 的 21 条射线和重复请求通过。Lvl_Test 投弹一次，命中记录 damaged=36、craterQueued=1。 |
| 烘焙、开口和散布 | Test-SDAuthoring.ps1 | 面板通过 MCP 打开并关闭。制作区与 Landscape 工作副本合计 26 条射线和 14 次胶囊下扫。桥墩与草石散布测试通过。 |
| C02 接触 | Test-SDContact.ps1 | 使用地图保存的 PhysicsActor 碰撞配置。睡眠箱唤醒后下落 81.82 cm。角色周围抬升 21.40 cm，脚下保护区变化 0 cm。 |
| 墙体缺口 | Capture-SD.ps1 | 碰撞、无烟尘、完整效果各 90 帧。两侧射线均被阻挡，半径 34 cm、半高 88 cm 胶囊沿破口找到连续通道。最大迈步高度 45 cm。 |
| 事件通道 | SDChannel.py | 从磁盘重载 NDC_SD_Impact 与 BP_SD_Feedback，检查绑定及 Position、Normal、MaterialId、Seed、Intensity 的 CPU 和 GPU 布局。 |
| 车辆和 AI | Test-SDMobility.ps1 | 车辆沿坑面采样，AI 路线绕开瓦砾并通过缺口。 |
| 网络恢复 | Test-SDNet.ps1 -ExerciseRecovery | 本机多进程，单向延迟 50 ms、丢包 5%。服务端、在线端、晚加入及重连端的地形和残骸哈希分别一致。 |
| WP 传送 | Test-SDTravel.ps1 -Network | NullRHI 客户端按 60 FPS 运行，6 站落点签名一致。不限帧时曾超过预测缓冲容量，不能据此推断任意帧率下稳定。 |
| P01、存档与回放 | Test-SDRecovery.ps1 | 质心速度比 10，5 m 下落 1.01667 s。坏日志尾恢复至修订 4。回放向后到修订 2，再向前到修订 3。 |
| 扩展 | Test-SDExpansion.ps1 -Network | 山崩缓存、松散层、局部 SDF、Chaos 高度场分别检查碰撞、存取与晚加入，加 -Packaged 可在打包版复测。 |

提前调度后的整套回归日志 Saved/AllOptimized.txt 保留了松散层的失败记录。故障发生在修订 181，服务端与晚加入客户端的高度哈希不一致。改用整份状态复制并校验后，专项、四区联机与独立打包版的复测见 Saved/LooseFix1.txt、Saved/ExpansionFixed.txt 和 Saved/PackedExpansion.txt。四区分别得到 00000004、53b40eea、cc4235cd、15df6642。各自首次运行、读档和晚加入的结果相同。山崩哈希只表示阶段，几何和碰撞另由探针检查。套件中剩余的跨区传送已单跑，见 Saved/WPFinal.txt。

## Win64 打包与联网

从工程目录运行 `Scripts/Package-SD.ps1`，默认烘焙 13 张 SD 地图及 Lvl_Test。仅验证最小地图可加 `-Minimal`。使用 `-SkipBuild` 时需要先完成对应配置的 C++ 构建。包位于 `Saved/SDPackages`。每次实测在独立 Probe 目录写入 SDM0.txt，要求修订 2、中心 −90.00 cm、碰撞块 1、哈希 81701159。下列单次读数用于冒烟验证，不代表性能分位数。

| 包 | 碰撞烹制 | 切换 | 记录 |
|---|---:|---:|---|
| Development | 4.137 ms | 0.123 ms | Saved/FinalDev.txt |
| Shipping | 3.104 ms | 0.083 ms | Saved/FinalShipping.txt |
| Server | 4.319 ms | 0.177 ms | Saved/FinalServer.txt |

Shipping 忽略位置参数指定的启动地图。脚本只在这次测试的用户目录写入 Engine.ini，指定 SD_M0。要复查现有包，运行 `Scripts/Test-SDPackage.ps1 -Target Shipping`。项目配置和默认启动地图保持原样。

独立专服需要 OnlineSubsystemUtils 提供 IP 驱动，并与本地客户端使用相同的 OnlineSubsystemNull。项目接入平台身份服务时需同步调整双方配置。在完整包上运行 `Scripts/Test-SDNet.ps1 -Packaged -ExerciseRecovery`。两次复测及提前调度后的复测均通过，见 Saved/PackOne.txt、Saved/PackTwo.txt、Saved/OptNetwork.txt。服务端和三次客户端连接的地形哈希均为 fb6e69d4，墙体残骸哈希均为 dccbd159。

## 性能短测

2026-12-19，Ryzen 9 9950X，RTX 5070 Ti。独立 Development 客户端以 1280×720 离屏渲染，独立 Server 关闭渲染。分开执行，测量期间没有同时编译或运行其他 UE 测试。每项预热 3 秒，采样 8 秒，单轮。原始结果位于 Saved/SDMetrics/20261219-202613-32632 和 Saved/SDMetrics/20261219-202507-14264。脚本入口为 Scripts/Measure-SD.ps1，传入 -Executable 指定打包客户端或用 -Dedicated 测专服。

| 负载 | 受理 / 改变 / 无变化 | 客户端游戏线程增量 P95 / P99 (ms) | GPU 增量 P95 (ms) | 专服区域处理 P95 (ms) | 专服提交 P95 (ms) |
|---|---|---|---|---|---|
| Steady | 160 / 160 / 0 | 1.894 / 3.252 | 0.195 | 2.981 | 95.113 |
| Burst | 80 / 5 / 75 | 0.294 / 0.680 | 0.036 | 0.444 | 3319.828 |
| Chain | 160 / 48 / 112 | 2.065 / 4.611 | 0.168 | 3.410 | 95.438 |
| Scatter | 512 / 476 / 36 | 3.360 / 4.741 | 0.291 | 7.867 | 95.243 |

两端分别完成 912 个请求，各有 689 次地形改变和 223 次无变化。无拒绝、失败或结束时积压。提交分位数只统计实际改变地形的请求。Burst 在同一区域一秒内发出 80 个请求，专服峰值等待 69 个，最长等待 6184 ms。区内请求提前派发后，常态专服提交 P95 从 141.29 ms 降到 95.11 ms。

**第 18 节性能门槛未通过。** 客户端多组游戏线程开销超过 1.5 / 3 ms。专服设置 30 Hz 上限，实测 21.75 至 22.88 Hz，需排查平台调度和帧率。专服全帧 GGameThreadTime 无有效样本，表中只计区域 Tick 和启动计算的游戏线程耗时，未覆盖整个插件。仅这部分在常态就超过 2 ms。短测未覆盖长时间压测、64 名真实玩家和带宽预算。

## 验证边界

- 为支持地形改变后的 AI 寻路，DefaultEngine.ini 的 RecastNavMesh.RuntimeGeneration 设为 Dynamic，影响整个项目。其他大地图也需要检查导航更新成本。
- 区域和构件各有持久化日志。单日志坏尾恢复不保证进程在多对象写入中途崩溃时整体原子恢复。跨区共享边验证也不覆盖所有网络时序。
- 示范资产使用程序生成的山崩缓存。示例发布 Niagara Data Channel 事件，默认用实例网格和音效呈现。项目定制 Niagara 读取系统、外部离线缓存和最终美术效果需要各自验收。
- WP 测试覆盖传送路径。大规模 HLOD、长时间流送、64 名真实玩家带宽与目标硬件性能须单独验证。Scatter 是单进程合成请求。
- 目前只验证 Win64。其他平台未执行构建或实机测试。
