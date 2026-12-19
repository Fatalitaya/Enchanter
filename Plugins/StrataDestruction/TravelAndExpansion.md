# 分区传送、过坑与扩展地形操作手册

## 先试跑

| 关卡 | 操作与观察 |
|---|---|
| /Game/Maps/SD_ProofGround | 在单机 PIE 点击视口后按 J，在独立地面开坑。四轮车沿负 Y 一侧驶过弹坑，AI 在另一侧绕开瓦砾并穿过墙洞。I 切换俯视镜头，俯视时 W/S、A/D 接管驾驶，J 重置车辆和 AI。 |
| /Game/Maps/SD_NetworkGround | 四个相邻的 32 m 地形区，适合验证普通关卡中的跨区请求。 |
| /Game/Maps/SD_NetworkWP | NetworkGround 的独立 World Partition 副本。自动传送路线需运行下方测试脚本。保存和提交地图时保留同名的外部 Actor、外部对象目录与 HLOD Layer。 |
| /Game/Maps/SD_Landslide | 播放后约 1 秒启动山崩。观察危险窗、分段封路和最终堆积。 |
| /Game/Maps/SD_LooseLayer | 松散材料沿斜坡移动，经过砖块内部边界后逐渐停止。 |
| /Game/Maps/SD_SDF | 两端开口，中部保留洞顶。可从坑口向下或在洞内向侧面做三维射线检测。 |
| /Game/Maps/SD_ChaosHeightfield | 偏心下挖，检查左右方向及地面碰撞。 |

## 在蓝图中接入安全传送

1. 在角色或车辆所属的世界获取 **SD Travel Subsystem**。对需要持续加载邻近瓦片的 Actor 调用 **Prefetch For**，离开玩法时用同一 Actor 和关闭的 Enable 调用一次。该节点仅影响本机世界，联机时在服务器和所属客户端分别调用。默认半径 46 m，覆盖当前 16 m 瓦片及一圈邻块。
2. 在服务器上绑定 **On Travel Finished**，再调用 **Request Travel**。Traveller 接 Character。Destination 填目标世界坐标，Z 接近目标地面，以便定位流送源。Required Zone 建议填目标区的 Zone Id，留空则按 XY 查找。Min Revision 是目标区域允许的最低已提交版本，默认 1。Timeout Seconds 默认 10 秒。
3. 返回 false 表明请求未受理，例如同一角色已有待处理请求。返回 true 后用 **Is Preparing** 显示等待状态。等待期间系统保留角色原位置，宿主按需锁定移动输入或在出生平台保护角色。调用 **Cancel Travel** 可取消待处理请求。
4. 收到 **Arrived** 后从角色读取实际落点。事件中的 Destination 是请求坐标。收到 **Timed Out** 时检查目标区及相邻碰撞是否加载、区域 ID、最低版本和站立空间。**Blocked** 表示引擎最终移动失败。**Cancelled** 表示请求已取消或角色失效。
5. 传送目标应位于可行走的 SDRegionHost 地表。系统核对流送完成、中心与周围八点实际地面高度、胶囊下扫和占用。客户端须向服务器确认同一片地面的版本与高度签名。验收期间只读取已提交数据。任意洞穴和车辆整车传送需另设适用的落点规则。

## 在自己的地图中摆放

- 将 BP_SD_MobilityCourse 放在边长 32 m、Side 为 2 的地形中心，两个 Actor 的 Z 相同。地形原点位于中心减去 (1600,1600,0) cm。放置覆盖地面的 Nav Mesh Bounds Volume，并将 Recast 的 Runtime Generation 设为 Dynamic。保持行驶通道与 AI 通道没有额外阻挡。测试车为 Chaos 刚体配四轮弹簧阻尼射线。键盘和自动巡航用于本机验证。
- 从 /Game/StrataDestruction 选择 BP_SD_Landslide、BP_SD_LooseLayer、BP_SD_SDF 或 BP_SD_ChaosHeightfield。各自拥有从原点向 +X、+Y 延伸 800 cm 的地表，保持无旋转、单位缩放，移除同处原有地板和碰撞。它们是独立的扩展示例区，不参与普通地形的 Submit Stamp 和传送落点查找。
- 关闭 **Auto Demo** 后可在权威端调用 **Trigger Demo**。SDF 和 Chaos 高度场支持 **Dig Sphere**，输入世界坐标和半径 25–300 cm，最多记录 128 次球形编辑。**Probe Surface** 返回从 Start 到 End 的首个区域碰撞。**Capture State** 和 **Restore State** 用于同一后端快照。启用 -SDSaveSlot 时会自动写入 Journal，跨会话恢复需保留地图和实例路径。
- 山崩示例由 **Strata.BakeSlide** 控制台命令生成并绑定到未配置缓存的实例。执行后保存地图。该命令复用 /Game/Strata/GC_SD_Slide，样例为 24 个岩块的程序生成轨迹，30 fps、121 帧，时长 4 秒。使用自己的 Geometry Cache 时按相同局部坐标、时间与高度对齐，填入 **Slide Cache**。危险区由服务器负责，视觉缓存失效时显示简化岩块。
- **Repose Degrees** 控制松土休止角，默认 30 度。0.1 秒固定步按上一帧厚度计算交换量，外边界及保护带封闭。SDF 将区域分成四块，按相交范围更新。独立 Chaos 高度场使用暂存组件并在物理写锁内更换形状，若日志出现 triangle fallback 则检查物理形状个数及组件状态。

## 自动验证

使用与项目关联的 UE 5.9 引擎构建 EnchanterEditor Win64 Development 后，在项目根目录的 PowerShell 运行下列命令。脚本使用独立 UnrealEditor-Cmd 进程和 NullRHI，视觉验收需另开有画面的 PIE。

~~~powershell
.\Scripts\Test-SDMobility.ps1
.\Scripts\Test-SDTravel.ps1
.\Scripts\Test-SDTravel.ps1 -Network
.\Scripts\Test-SDTravel.ps1 -Map SD_NetworkGround
.\Scripts\Test-SDExpansion.ps1 -Network
~~~

- 移动测试在 60 Hz 固定步下检查坑内轮探针、高度误差不超过 1 cm、车辆驶出、AI 穿过缺口并到达地面终点。
- 传送测试先拒绝重复请求，验证期望版本未到、边界缺邻块和主动取消，然后等待新坑提交并完成六次跨区传送。WP 版本应输出 SD travel wp=1 completed=8 passed=1。网络模式使用一个专服和一个客户端，模拟单向 50 ms 延迟、5% 丢包，逐站比较客户端落点与服务器确认签名。
- 扩展测试为每次运行新建独立存档槽，比较首次提交、重启恢复及晚加入客户端的终态哈希，并核对碰撞。可用 -Maps SD_SDF 单测一张地图。哈希仅覆盖后端运动阶段、球形笔刷历史和松散层数据，不度量视觉缓存和渲染。
- 日志位于 Saved/Logs，按 SDMobility、SDTravel 或 M5- 前缀及进程号查找。四个相邻区域在默认流送半径内，短程传送通过不能证明远距离卸载和重新加载。
