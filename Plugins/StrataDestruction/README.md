# StrataDestruction 使用入口

- [策划使用说明](Source/SDEditor/策划使用说明.md) 包含烘焙、校验、开口和支撑配置。先打开 `/Game/Maps/SD_AuthoringGround`，选中 `SD_Authoring`。
- [传送、载具和扩展地图](TravelAndExpansion.md) 说明车辆操作、AI 及四个 M5 样例。
- [散布使用说明](Source/SDTerrain/散布使用说明.md) 介绍草丛移除与碎石贴地的蓝图参数。
- [验收记录](Verification.md) 列出复测入口、结果与当前限制。
- 原有 `/Game/Enchanter/Lvl_Test` 保留投弹器，东侧新增禁挖道路和三段路障。项目默认启动地图保持不变。

# StrataDestruction 蓝图与 C++ 接入

## 直接使用示例

打开 /Game/Maps/SD_BlueprintGround，单机播放。中心会自动生成一个坑，左键点击地面继续挖掘。点击墙脚旁边的地面可使建筑失去支撑。在自己的关卡中也可以直接拖入 /Game/StrataDestruction 下的 BP_SD_Terrain 和 BP_SD_Building，或从它们创建子蓝图。建筑的默认网格为 1 m 立方体，材质和网格可以替换。示例关卡把建筑缩放为 (0.55, 3, 2.4)，中心高度为 120 cm。

## 自己创建蓝图

在内容浏览器选择「添加 → 蓝图类 → 所有类」，搜索下面的原生父类名。编辑器开启友好名称时可以按空格分词搜索。

| 父类 | 公共头文件 | 作用 |
|---|---|---|
| SDDestructibleTerrain | SDDestructibleTerrain.h | 带编辑器平面预览和运行时网格的可破坏地形 |
| SDDestructibleBuilding | SDDestructibleBuilding.h | 带 Destruction 耐久组件、地基探针和物理坍塌的建筑 |
| SDRegionHost | SDRegionHost.h | 地形底层 Actor，可直接继承 |
| SDWall | SDWall.h | 带承重连接的静态网格 Actor，自行设置网格 |

1. 选择 SDDestructibleTerrain，编译保存并拖入关卡。保持零旋转、单位缩放。Side 为 1 或 2，地面从 Actor 原点向 +X、+Y 延伸 16 或 32 m。编辑预览没有碰撞，运行时生成真实碰撞。清除同一位置的旧地板碰撞。
2. 新建原生父类的子蓝图默认关闭 Interactive Demo。开启它即可测试自动挖坑和左键挖坑。该开关会修改本地鼠标输入模式，正式玩法请关闭。在地形蓝图中可将 Event On Terrain Ready 接到 Create Crater，World Position 接 Get Terrain Center，单机或服务器上生效。不要在 On Terrain Deformed 中无条件重复挖坑。
3. 选择 SDDestructibleBuilding 创建蓝图，将底部放在地面上。替换的静态网格需有简单碰撞，保持 Movable。使用 UE 的 Apply Damage 节点，Damaged Actor 接建筑实例，Base Damage 填 100 即可消耗默认全部生命值。也可对建筑调用 Collapse。支撑失效和生命耗尽均可引发坍塌。
4. 这两个新父类的 Zone Id、Part Id 留空时在 BeginPlay 采用实例名。需要持久标识或连接梁柱时请配置唯一名称。地形区域之间不得重叠。

## 事件和组件

- Create Crater 自动填写来源和序号。输入为世界坐标、半径 cm、深度 mm、坑沿 mm、保护模式与强度。返回票据。Sample Ground 查询指定地形，Get Terrain Revision 返回已安装版本。
- On Terrain Ready 在首次碰撞安装后触发。On Terrain Deformed 在后续版本成功安装时触发。On Impact Resolved 返回权威端处理过的命中请求和结果。立即拒绝的请求请检查返回值。
- 建筑提供 On Support Lost、On Support Restored、On Collapse Started。支撑倒计时由权威端计算。Damage Link 的 Damage Window 使用每次伤害窗口唯一的 GUID。
- 给投射物添加 SD Impact Component，在服务端命中事件调用 Impact At，传入 Impact Point。也可直接对地形实例调用 Create Crater。两个入口只需选一个。
- 给普通 Actor 添加 SD Destructible Component，默认监听 UE 伤害。生命耗尽时隐藏 Actor 并关闭碰撞。关闭 Hide On Break 可自行绑定 On Broken。组件还提供 On Health Changed、Apply Destruction Damage。若同时接入自定义伤害，避免重复调用。联机需开启宿主复制，客户端输入由自己的服务器 RPC 验证。

## C++ 继承

宿主 Enchanter.Build.cs 已声明 SDRuntime、SDTerrain、SDStructure 依赖。继承 ASDDestructibleTerrain 或 ASDDestructibleBuilding 即可。以下为地形示例，文件名为 MyTerrain.h。

~~~cpp
#pragma once
#include "SDDestructibleTerrain.h"
#include "MyTerrain.generated.h"

UCLASS(Blueprintable)
class ENCHANTER_API AMyTerrain : public ASDDestructibleTerrain
{
    GENERATED_BODY()
protected:
    virtual void OnTerrainReady_Implementation(int64 NewRevision) override
    {
        Super::OnTerrainReady_Implementation(NewRevision);
        if (HasAuthority()) CreateCrater(GetTerrainCenter());
    }
};
~~~

蓝图重写这些原生事件时可使用「添加对父函数的调用」保留 C++ 行为。重写 BeginPlay、Tick、EndPlay 时需调用 Super。

## 物理试验场

环境为 Enchanter、UE 5.9.0 源码版、Win64。原有 /Game/Maps/SD_ProofGround 的局部 X 起点 5 m 宽带禁止修改高度，/Game/Maps/SD_M0 保留单块探针。宿主默认地图保持不变。

## 接入

- 放置 SDRegionHost，设置唯一 ZoneId、单位缩放、零旋转，位置为地面西南角。Side 取 1 或 2，每块 16 m。宿主负责清除重叠的原地面。区域外圈固定，区域之间独立。Zones 使用相对西南角的厘米坐标，重叠时形变取最严格限制，查询材质取最后一个匹配项。可以指定 SurfaceMaterial。
- 蓝图取得 SDWorldSubsystem。服务端用 SubmitImpact 提交已验证的世界坐标命中，Source 使用稳定非零 GUID，Sequence 非负且每次唯一，Direction 为单位向量。当前支持 Default 档，Strength 为 1 至 100。SubmitStamp 允许指定圆形笔刷半径、深度、坑沿和保护模式。
- Queued 表示受理。每次调用检查票据结果，已受理操作监听 OnCommitted 或 OnRejected。NoChange 不增加版本。QueryCommittedGround 仅在 Ready 时读取 HeightCm、Normal、MaterialId 和 Revision。未加载区域返回 Outside。等待提交期间仍能读到旧版。宿主可用 AddTickPrerequisiteActor 指定移动与武器查询晚于区域 Tick。
- 放置 SDWall，指定包含简单碰撞的静态网格和唯一 PartId。地基使用世界轴对齐包围盒底部四个探针，至少两点间隙不超过 10 cm 时有效。梁可取消 Foundation，通过 Links 指向支撑件 PartId。服务端 DamageLink 以 DamageWindow 去重。延迟到期再次求解，失撑开启重力模拟。试验场使用引擎立方体。
- 编辑器控制台 SD.Audit 检查已加载区域和结构 ID、覆盖范围、变换、连接和初始支撑。SDImpactFeedback 可在本地表现 Actor 上选配 Niagara 和音效，监听本机提交。专服不加载表现模块。远程客户端快照不重播特效。

## 验证

在工程根目录启动 PowerShell。构建期间关闭占用对应 DLL 的 Live Coding 会话。

~~~powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Test-SD.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Test-SDNet.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Compile-SDTargets.ps1
~~~

第一个脚本构建 Editor，运行 G01 数值向量、G02 负坐标与规则、S01 支撑图、提交失败回滚和快照编解码测试，然后在三张地图执行无渲染物理探针，并验证宿主对蓝图实例的伤害、碰撞和命中 API。第二个脚本使用 UnrealEditor-Cmd -server 与两个 -game 进程，模拟各方向 50 ms 延迟和 5% 丢包，核对首次更新和晚加入哈希。第三个脚本只编译三个目标的插件运行时 cpp 文件，不链接、不 Cook。日志在 Saved/Logs 和 Saved/SDCompile*.txt。Scripts/CreateSDBlueprints.py、CreateSDProof.py 和 CreateSDMap.py 仅供空白项目通过 PythonScriptPlugin commandlet 重建地图，已有地图会拒绝覆盖。

## 新增运行时接口

- 在地面实例上调用 `PaintPath`，传入世界坐标折线、全宽 cm、深度 mm、相对区域原点的目标高度 mm。Trench 和 Rut 沿折线取一次最短距离。Grade 可挖填，Fill 只补低处。单次至多 65 个点，各点距起点不超过 128 m，单段不超过 127.99 m。
- 地面实例用 Map Manifest 读取基础高度、材质与限制，Impact Profiles 选择具名命中。材质参数 `SDState` 接收 66×66 纹理，红色为下挖、绿色为堆积、蓝色为材质 ID、透明度标记超过 25 mm 的形变。关闭渲染时不创建纹理。
- 启用 Async Cooking 后，单区内部圆形命中从只读副本生成形变，烹制完成后在物理步前检查版本并整组安装。跨区笔刷按共同坡度系数同步提交，独立区域边界仍锁定。区域以 16 或 32 m 为单位拼接。去重保留最近 65,536 笔受理键。
- 地形和构件的持久化由 `-SDSaveSlot=名称` 开启，按对象写入日志。地形和构件依赖由客户端检查。多对象崩溃恢复仍有跨日志一致性限制。
- 反馈蓝图依赖客户端模块。自定义 Niagara Data Channel 时声明 Position、Normal、MaterialId、Seed、Intensity 五个字段。示例默认使用实例网格与已有音效。

## 回归命令

在工程根目录运行。完整打包与长时间压测分别通过独立开关启用。

~~~powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Test-SDAll.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Capture-SD.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Package-SD.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Test-SDNet.ps1 -Packaged -ExerciseRecovery
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Measure-SD.ps1 -Trace
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/Measure-SD.ps1 -Dedicated -Trace
~~~

`Saved/SDMetrics` 内保存构建和硬件信息、日志及提交延迟 CSV。Scatter 用分散命中合成负载，不能据此确认 64 人网络容量。客户端 GPU、游戏线程和带宽需要单独分析。仅在测量完成并满足架构文档第 18 至 20 节时判定发布通过。
