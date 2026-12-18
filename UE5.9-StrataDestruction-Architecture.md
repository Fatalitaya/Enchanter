# UE 5.9 地形与结构破坏插件目标架构

**StrataDestruction**　/　设计稿 1.0　/　2026-12-18　/　适配基准 UE 5.9.0

## 目录

- [01　地形与结构破坏插件](#sd-01)
- [02　运行时地形的技术选择](#sd-02)
- [03　模块依赖与对象归属](#sd-03)
- [04　一次命中的接口契约](#sd-04)
- [05　地形与破坏资产的制作流程](#sd-05)
- [06　高度场分块与接缝](#sd-06)
- [07　弹坑核与重叠规则](#sd-07)
- [08　弹坑的数值验收样例](#sd-08)
- [09　从命中到物理提交](#sd-09)
- [10　碰撞后端与安全切换](#sd-10)
- [11　表面材质、植被与远近细节](#sd-11)
- [12　分层破坏与承重连接](#sd-12)
- [13　如何让碎块有重量感](#sd-13)
- [14　碎屑、烟尘、声音和残骸](#sd-14)
- [15　山崩、隧道与离线模拟](#sd-15)
- [16　服务器权威与分区复制](#sd-16)
- [17　流送、导航、存档与重放](#sd-17)
- [18　性能预算与退化策略](#sd-18)
- [19　首个可玩样例与验收矩阵](#sd-19)
- [20　分阶段开发与发布条件](#sd-20)
- [21　UE 5.9.0 源码定位](#sd-21)
- [22　联网、内容制作与参考实现](#sd-22)

<a id="sd-01"></a>

## 01 地形与结构破坏插件

*UE 5.9.0   /   目标架构与开发指南*

一发炮弹命中墙脚，泥地留下能让士兵卧倒的坑，失去支撑的墙段随后坍塌。烟尘消散、玩家重连之后，射线、角色、载具与 AI 应面对同一处缺口和瓦砾。这是插件的首个端到端验收场景。

> 最先交付能踩进去的弹坑。先让玩家脚底、子弹落点和地面形状一致，再接入承重破坏、碎块运动和烟尘。可破坏区域由插件持有高度与碰撞，区外继续使用原有 Landscape。

```mermaid
flowchart TD
    A[宿主提交命中] --> B[权威队列与只读快照]
    B --> C[高度与材料变更]
    B --> D[结构损伤与支撑图]
    C --> D
    C --> E[按组确认碰撞与版本]
    D --> E
    E --> F[移动和导航]
    E --> G[网络和存档]
    E --> H[碎块、烟尘与声音]
```

### 设计边界

暂用工程名 `StrataDestruction`，下文简称 SD。以原版 UE 5.9.0、C++ 项目插件、桌面端、单机与权威专服为设计前提。64 人、60 帧画面和 30 Hz 服务器是压测假设，实际成本以目标机器压测为准。

首版以弹坑为基线，车辙和战壕复用高度场笔刷。用结构图和分层刚体处理墙、岩块与废墟。需要悬挑、任意隧道或山体大变形时，接入局部体素或离线缓存。各路径共享命中、版本和存档接口。

### 阅读顺序

| 工作 | 先读 | 应得到的结果 |
|---|---|---|
| 立项与接口评审 | 02 至 05 | 确定地图改造范围、模块依赖和数据资产 |
| 地形与物理 | 06 至 11 | 做出跨块弹坑、同步碰撞及持久表面 |
| 破坏与特效 | 12 至 15 | 配置支撑、质量、二次破碎和大型坍塌 |
| 联机与交付 | 16 至 20 | 验证断线恢复、预算、自动化与发版条件 |
| 代码核查 | 21 至 22 | 打开固定版本源码和公开技术资料 |

<a id="sd-02"></a>

## 02 运行时地形的技术选择

*先排除只能在编辑器工作的接口*

### 决策 01　可破坏区独立持有几何

在编辑器提取 Landscape 的最终高度、主材质与保护权重，Cook 成稳定的分块数据。游戏中仅由插件生成该区的渲染面、碰撞面和导航输入。现有大地图可只转换村庄、道路、前线等区域。代价是新增接缝、流送和材质适配工作。

| 已核查的 UE 5.9.0 行为 | 对实现的约束 |
|---|---|
| `UpdateHeightfieldRegion` 的声明位于 `WITH_EDITOR` 内，原始碰撞高度在 `WITH_EDITORONLY_DATA` 内。[E02] | 排除对打包游戏直接调用该函数的方案。公开 API 页的 Runtime 路径不能用于判断可用性。 |
| `LandscapePatch` 明示不支持运行时地形编辑。Nanite Landscape 也有独立重建过程。[U01] | 原地形保留在区外。区内原渲染、简碰撞和复杂碰撞均须退出。只做材质透明会留下隐形地面。 |
| `UDynamicMeshComponent` 提供可导出的网格写入、延迟碰撞更新、同步及异步烹制接口。[E03] [E04] | 作为首个参考后端。锁定小块、固定拓扑。必须在非编辑器构建验证烹制和切换。 |
| `Chaos::FHeightField::EditHeights` 可编辑子区，存在列反向映射和整块重采样分支。[E05] | 作为后续性能后端。须自有形状，实测几何方向、精度、加速结构和物理写入时序。 |

### 决策 02　把持久结果与瞬时表现分开

DICE 的公开资料支持局部高度变更、物理材质决定坑宽和坑深、独立深度保护以及稀疏的破坏遮罩。《战地 V》还处理坡面、叠坑与只抬高区域。《战地 6》公开了部件状态切换、预模拟事件及持久碎石堆。[D01] [D02] [D03] [D04]

单值高度场只能表示每个 XY 位置一个地表高度。楼板、桥面、破墙与洞顶要保留独立碰撞，禁止把它们投影到地表。目标地形查询返回裸地，宿主射线与角色移动查询整个物理场景。

本方案将这些机制转成可测试的插件规则。后面的剖面公式、支撑图、提交协议和预算均为本项目设计，未假定掌握寒霜的内部实现。

> 接入成本应在立项时确认。若项目不允许编辑期替换任何地形区，只能先提供表面特效或独立场景原型，不能承诺在原生 Landscape 上无缝运行时挖坑。

<a id="sd-03"></a>

## 03 模块依赖与对象归属

*在一个 .uplugin 下隔离运行时、编辑器与可选适配器*

### 代码组织

插件根目录建议为 `Plugins/StrataDestruction/`。模块默认放在 `Source/<模块名>/{Public,Private}`，随插件提供 Content 示例资产。下表列出主要 C++ 依赖，所有模块显式声明直接依赖。[U02]

| 模块名 | 类型与依赖起点 | 职责及边界 |
|---|---|---|
| `SDCore` | Runtime，Core | 定点计算、分块、支撑图、变更集、版本与编解码。无 UObject、渲染和世界引用。 |
| `SDRuntime` | Runtime，SDCore、CoreUObject、Engine | 世界状态、资产、权威队列、提交器、后端接口和蓝图入口。 |
| `SDTerrain` | Runtime，SDRuntime、GeometryCore、GeometryFramework、PhysicsCore、NavigationSystem | 网格、碰撞、脏区、导航导出。独立高度场适配器再加 Chaos。 |
| `SDStructure` | Runtime，SDRuntime、GeometryCollectionEngine、ChaosSolverEngine | 承重件代理、GC 表现、关键可移动残骸、终态替换。 |
| `SDNet` | Runtime，SDRuntime、NetCore | 分区复制、分片通道、修复、重放适配。单机直接消费同一变更集。 |
| `SDPresentation` | 客户端及编辑器，SDRuntime、Niagara | 遮罩图集、GPU 碎石、粉尘和音频。缓存播放器单独选配。 |
| `SDEditor` | Editor，UnrealEd、Landscape、相关 SD 模块 | 地图提取、资产校验、热力图、批量烘焙和自动化入口。 |

### 生命周期与装配

`USDWorldSubsystem` 每个 Game 或 PIE 世界一份，拥有分块目录、对象注册表和 Epoch。模块在 StartupModule 注册工厂，按 World 创建实例，禁止跨 PIE 共用状态。运行时通过接口发现后端，避免 SDRuntime 反向链接具体实现。[U03]

`ASDRegionHost` 持有场景组件和物理提交的 TickFunction。`USDDestructibleComponent` 暴露稳定对象 ID。World 退出时先停止接收，再使世代失效、取消任务、解绑委托，最后回收组件和纹理。

> 在描述符中声明 Niagara 等插件依赖。专服排除表现模块和客户端资产硬引用，保留地形碰撞依赖。导出跨模块类型时使用模块 API 宏。用独立 Server Target 验证依赖闭包。

<a id="sd-04"></a>

## 04 一次命中的接口契约

*所有输入先变成有顺序、可拒绝、可追踪的请求*

### 宿主调用面

下面是拟议的插件 C++ 接口草图。`FSD`、`USD` 和 `ASD` 前缀均属于本插件。蓝图通过子系统包装提交与查询，工作线程只接触值类型。实际实现补齐委托、反射宏、错误码和导出声明。

```cpp
// USDWorldSubsystem - game thread
FSDTicket SubmitImpact(const FSDImpactRequest& Request);
FSDTicket SubmitStamp(const FSDStampRequest& Request);
FSDGroundHit QueryCommittedGround(const FVector& WorldPoint) const;
FSDRegionStatus GetRegionStatus(const FSDRegionKey& Key) const;
FSDCommitDelegate OnCommitted;
FSDRejectDelegate OnRejected;
```

| 数据 | 必需字段与规则 |
|---|---|
| `FSDImpactRequest` | 来源对象 GUID、命中序号、世界位置 cm、单位方向、ProfileId、强度档。宿主武器在服务端重建命中，客户端不得指定坑深或伤害。 |
| `FSDStampRequest` | 授权的工程、脚本或测试笔刷，含工具类型、中心、方向、长度、宽度与目标高度。工作量与边界受相同限制。 |
| `FSDPlan` | WorldEpoch、OpSeq、TxnId、来源去重键、ReadSet、WriteSet、资产哈希、随机种子。每项记录基准版本。 |
| `FSDCommit` | 受影响的块及构件、旧新版本、量化补丁、碰撞代理、材质变化、次级事件和提交 Tick。可回放、可校验。 |
| `FSDGroundHit` | 状态 Ready / Pending / Outside、版本、世界高度、三角面法线、MaterialId。无数据不返回假零高度。 |

### 后端替换接口

`ISDGeometryBackend` 以 `Prepare(Plan)` 生成独立票据。`Poll` 返回 Preparing、Ready 或 Failed。`Activate` 返回可回滚的旧代理句柄。`Rollback` 恢复旧件，`Retire` 只在整组确认后释放旧件。所有票据绑定 WorldEpoch 和加载世代。

### 可观察语义

`Submit` 返回排队票据，不代表掩体已经改变。服务端按来源 GUID 与命中序号去重，每个受理项只产生一个最终结果。无形变但有结构损伤可正常提交，完全无变化返回 NoChange。拒绝项记录越界、缺资源、参数非法、世代过期或后端失败。

`OnCommitted` 之后，插件地面查询与该版本的物理探针一致。监听者若触发二次命中，排入下一轮。任何粒子、音效与客户端碰撞通知都没有写入权。

<a id="sd-05"></a>

## 05 地形与破坏资产的制作流程

*同一份地表定义同时服务关卡、物理和美术*

### 关卡制作的四步

1. 放置 `ASDAuthoringVolume`，吸附到统一世界网格。读取最终合成地形及权重层，按固定图层优先级和稳定 ID 解决同权重。导出前限制为 Z 向上、无斜切的变换，记录坐标原点、层版本和校验值。

2. 绘制深度上限、抬高上限、只抬高区、禁止区、基础过渡带及支撑探针。保护带宽度按最大高差和允许坡度估算，编辑器预览最坏弹坑。对洞口、桥底和水下区域指定独立策略。

3. 生成资源后，在地图工作副本中按整组件移除或用 Landscape Visibility 开口。保留区外景观，外边界固定并按原三角面插值。重建 HLOD 和静态代理，校验不同碰撞 Mip 与导航下均无重叠。[U01]

4. 运行校验器和专服 Cook。地图清单变化必须导致受影响分块及构件重烘焙。源地形与导出结果分开保存，失败时可恢复工作副本。

### 交付给运行时的资产

| 资产 | 关键信息 | 校验器必须阻断的错误 |
|---|---|---|
| `USDMapManifest` | ZoneId、格距、块范围、基础哈希、资源软引用、边缘采样 | 重叠所有权、缺块、边界高度不一致 |
| `USDGroundProfile` | 表面材料、坑形系数、上下限、遮罩、音效、植被反应 | 无效范围、材质 ID 冲突、缺默认值 |
| `USDImpactProfile` | 笔刷与材料响应表、冲量和损伤预算、呈现标签 | 缺材料组合回退、越界半径、无效单位 |
| `USDStructureAsset` | PartId、接缝、支撑边、GC 映射、各阶段碰撞、终态 | 重复 GUID、初始孤岛、错误碰撞所有权 |
| `USDSequenceAsset` | 时间窗、空间边界、阶段代理、终态、可选视觉缓存 | 缺终态、时间倒置、缓存与代理未对齐 |

对永久建筑锁死地基保护带，对可倒塌墙体开放局部下挖并布置接地探针。若两套规则作用在同一处，校验器提示该墙可能永远不会失去支撑。

> 工具面板至少提供材质、最大深度、可支撑点和碰撞归属四种视图。每次烘焙输出变化清单，关卡人员可沿边界逐点检查高度差和双层地面。

<a id="sd-06"></a>

## 06 高度场分块与接缝

*每个全局采样点只有一个写入者*

### 空间约定

UE 世界位置保留双精度。先减去不随世界原点重定位改变的区域绝对原点，再量化到整数厘米。格距 25 cm，64 × 64 个格构成一块，边长 16 m。基础高度 `H0` 用相对统一高程基准的 int32 毫米，增量 `Z` 用 int16 毫米。求和、距离平方和中间乘积使用 int64 并作范围校验。

```text
i = floorDiv(Xcm, 25)       tx = floorDiv(i, 64)
j = floorDiv(Ycm, 25)       ty = floorDiv(j, 64)
u = i - tx * 64             v = j - ty * 64
index = v * 64 + u          H_mm = H0_mm + Z_mm
```

C++ 对负数的整数除法向零截断，必须实现向下取整。例如 X = -1 cm 时，i = -1、tx = -1、u = 63。先量化再寻址，禁止跨客户端使用不同的舍入规则。

### 谁持有第 65 行与第 65 列

每块只持有半开区间中 64 × 64 个权威顶点。构建几何时从右侧、上侧和右上邻居导入共享边，得到 65 × 65 个顶点和 8,192 个三角形。最外圈没有邻居时，从清单中的只读边缘采样取值。渲染法线另读一圈邻域。

| 数据 | 写入与刷新规则 |
|---|---|
| 高度与上限 | 由顶点所有者修改。边缘变更反向通知所有引用该点的块，包括对角块。 |
| 材料与表面 | 地表物理材质按格存储，每格两三角面共用 ID。顶点限制从相邻格取最严格值。 |
| 三角剖分 | 全部采用西南至东北对角线。射线、行走和查询使用同一三角面重心插值，禁止以双线性高度替代。 |
| 版本 | TileRev 标识权威页。构建签名包含本块、边缘所有者和法线邻域版本。只读邻居改变也会使几何缓存失效。 |

网格采用局部坐标构建，Actor 位于块原点，缩放固定为 1。绝对 XY 只在入队和输出时做转换。三角形顺序与法线朝向用一块单向斜坡做方向测试，所有后端都要命中同一侧。

> 分开记录写入集合、读取集合和需重建代理集合。跨界时只读取已加载组件会漏掉邻居，导致移开镜头后弹坑边缘开裂。服务器可从常驻索引和冷数据读取未显示的邻块。

<a id="sd-07"></a>

## 07 弹坑核与重叠规则

*同一事件的结果不能随分块大小或任务完成顺序改变*

### 先查表，再计算位移

用命中点材料和 ImpactProfile 选出半径 R（cm）、中心深度 D（mm）、坑沿高度 B（mm）。每个采样点再应用本地约束。下面是可独立移植的 C++17 标量核，输入为相对位置，调用前检查 1 至 3,200 cm 半径、0 至 3,000 mm 深度、0 至 500 mm 坑沿。先用矩形裁掉远点。

```cpp
using I = long long;
I roundDiv(I n, I d) {                 // d > 0, ties away from zero
    return n < 0 ? -((-n + d/2)/d) : (n + d/2)/d;
}
I rawStamp(I x, I y, I R, I D, I B) {
    constexpr I Q = 10000;
    const I a = x*x + y*y;
    if (a >= R*R) return 0;
    const I s = roundDiv(a*Q, R*R);
    if (s <= 4900) {
        const I z = 4900 - s;
        return -roundDiv(D*z*z, 4900LL*4900);
    }
    const I u = roundDiv((s-4900)*Q, 5100);
    const I p = u*(Q-u);
    return roundDiv(16*B*p*p, Q*Q*Q*Q);
}
```

### 对整笔变更执行以下步骤

1. 得到 `v = rawStamp(...)`。NoDig 置零，UpOnly 取 `max(0,v)`。乘局部材料响应权重 0 至 10000 后按 Q 舍入。保护带用渐变权重，严格禁区优先。

2. v 为负时取下挖上限 L，否则取抬高上限。L 或 v 为零则跳过。令 `used = max(0, sign(v) * Z)`，计算 `dv = roundDiv(v * max(0,L-used), L)`。Z 为相对基准的当前增量。

3. 按 k 从 8 到 0 试算 `Z' = clamp(Z + roundDiv(k*dv,8), -Down, Up)`。所有轴向邻边须满足 `abs(H'a-H'b) <= max(G, abs(Ha-Hb))`。整笔选首个通过的 k，基线 G = 250 mm。读入边界外一圈，避免扩大原有陡坡。

4. 遍历顺序不影响同一笔，下一笔从前一笔的结果开始。对坡度有严格要求的通道，额外检查两个三角面的法线和角色可达性。轴向高度限制不能保证斜向可走。

<a id="sd-08"></a>

## 08 弹坑的数值验收样例

*四块交点是第一张测试地图的中心*

使用无限平地、权重 10000、原点命中、R = 400 cm、D = 900 mm、B = 160 mm、Down = 1500 mm、Up = 350 mm。所有样例使用第 07 节的计算顺序。首击与第二击均取 k = 8。剖面按 25 cm 采样。UpOnly 的坑沿与首击重合，中心持平。

沿 +X 方向的剖面采样如下，关于原点对称。

| 距离 m | 首击 mm | 第二击 mm | 只抬高 mm |
|---:|---:|---:|---:|
| 0.00 | -900 | -1260 | 0 |
| 0.50 | -844 | -1213 | 0 |
| 1.00 | -685 | -1057 | 0 |
| 1.50 | -458 | -776 | 0 |
| 2.00 | -216 | -401 | 0 |
| 2.50 | -37 | -73 | 0 |
| 3.00 | 38 | 72 | 38 |
| 3.25 | 127 | 208 | 127 |
| 3.50 | 158 | 245 | 158 |
| 3.75 | 84 | 148 | 84 |
| 4.00 | 0 | 0 | 0 |

| 独立样例 | 坑心 mm | 改变点数 | 最大轴向差 mm | CRC32 |
|---|---|---|---|---|
| 平地首击 | -900 | 777 | 124 | `D9612EF8` |
| 同点第二击 | -1260 | 777 | 193 | `BA6B1A6E` |
| 平地 UpOnly | 0 | 392 | 102 | `82557C65` |
| 平地 NoDig | 0 | 0 | 0 | `6D758995` |

### 如何重现校验值

取 `i,j ∈ [-16,16]` 共 33 × 33 点，j 从小到大作为外循环，i 为内循环。写入累计 Z 的有符号 16 位小端序，不含头部。对 2,178 字节使用 CRC-32/ISO-HDLC，等价于 Python `zlib.crc32`。注意 Unreal 同名校验工具须先对照测试向量。

首击向 +X 的采样依次为下列毫米值。以原点为块边界时，四块按 (-1,-1)、(0,-1)、(-1,0)、(0,0) 分别改变 179、194、194、210 点。边界副本不计入改变点数。

```text
-900 -886 -844 -775 -685 -577 -458 -334 -216
-113  -37   -1   38  127  158   84    0
```

按采样面积粗估，首击挖方约 7.39 m³、隆起约 2.19 m³。剩余部分可作为抛散及压实的表现预算。该剖面以掩体可用性为目标，未进行岩土体积守恒求解。

<a id="sd-09"></a>

## 09 从命中到物理提交

*任何可见的永久变化都要能追溯到同一笔已提交数据*

### 执行阶段

```mermaid
flowchart TD
    A[按序受理] --> B[快照与并行计算]
    B --> C{基准版本有效}
    C -->|否| B
    C -->|是| D[准备备用组件]
    D --> E{整组通过探针}
    E -->|否| F[恢复旧代理并隔离失败项]
    E -->|是| G[发布新版本]
```

1. 游戏线程收集受理请求，按服务端 OpSeq 排序，建立读写集合和独立值拷贝。碰撞回调只入队。共享边、坡度邻域、支撑探针和代理的依赖都计入冲突判断。

2. 工作线程计算高度、遮罩、结构状态、脏矩形和新几何。只读快照，禁止访问活的 UObject、组件或物理句柄。读写互斥的区域可并行，重叠区必须按序求值。

3. 游戏线程验证 WorldEpoch、区域加载世代、资产哈希及读集版本。任一不符就丢弃过期结果，仍有效的请求用新快照重算。一次提交可合并多笔，但须保留每笔顺序和去重记录。

4. 将候选网格放入隔离的备用组件。全部准备就绪后，在注册了明确先后依赖的 `TG_PrePhysics` 提交阶段切换。角色、载具与宿主武器查询应在提交之后执行。异步物理开启时须单独核验求解器同步边界。

5. 逐块核验活动碰撞与探针，再发布不可变版本，驱动客户端、导航、渲染和结构事件。导航与 GPU 可稍后追上。`TG_PostPhysics` 收集新接触，为下一轮准备输入。

### 失败和回滚

| 情况 | 处理 |
|---|---|
| 备用体未完成、跨块只完成一半 | 全组保持旧版。只播放首次冲击和烟尘，不提前显示新坑或开放通路。 |
| 组件切换中有一步失败 | 在放行外部查询前撤销已换组件并恢复旧代理。无法证明一致时封锁区域，重载已知良好版本。 |
| 请求积压或区域卸载 | 限制并发烹制数，保留已受理的权威命令。卸载递增加载世代，迟到回调只释放自己持有的资源。 |

结构损伤与孔洞的第一阶段和地面一起发布。延迟坍塌用新的 TxnId 指向原事件，切换前重读承重点。这样即使同一区域在等待期间再次被击中，也不会把早期快照写回新地面。

> 这里的原子性指插件在受控查询窗口发布整组状态。UE 不提供任意多个组件自动事务化的保证。若无法隔离外部查询，首版应禁用异步物理或使用单一碰撞代理覆盖整个试验区。

<a id="sd-10"></a>

## 10 碰撞后端与安全切换

*先跑通小块参考实现，再决定是否更换底层形状*

### 后端 A　规则三角网格

用固定位置、关闭自身模拟的 `UDynamicMeshComponent` 持有地表。首版每个活跃块的两套组件按需轮换，备用件关闭游戏碰撞、导航与可见性。候选网格在游戏线程交给组件。下列调用顺序仅用于同步验证路径。[E03] [E04] [U04]

```cpp
Staging->SetSimulatePhysics(false);
Staging->bUseAsyncCooking = false;
Staging->SetDeferredCollisionUpdatesEnabled(true, false);
Staging->SetComplexAsSimpleCollisionEnabled(true, false);
Staging->SetMesh(MoveTemp(CandidateMesh));
Staging->UpdateCollision(false);    // force a rebuild, no success return
```

启用候选时确认已注册、有有效物理状态，旧组件保留至整组探针通过。检查 `QueryAndPhysics`、实际碰撞通道、材质命中和法线。要验证备用件关闭碰撞时目标平台是否生成预期物理数据，必要时改为隔离的测试通道。仅检查函数返回不能判定就绪。

### 异步路径

每个备用件同一时刻只为一个版本工作。`FinishPhysicsAsyncCook` 可在派生组件中接收结果，保留父类队列清理，禁止在活动件上让旧回调自动替换场景。记录 UBodySetup 身份与任务票据，完成后确认实际安装的 Setup。超时隔离并回退，绝不复用仍在烹制的对象。[E04] [U05]

### 后端 B　自有 Chaos 高度场

仅在性能测试显示三角网格烹制超预算后投入。`EditHeights` 的修改路径会反转列索引，超出旧高程范围时可整块重采样。用不对称角点、纯平地、首个深坑和重复扩界做方向与量化回归。[E05]

预先构建自有形状，在合法物理写入边界更新局部包围盒、宽相和材质。禁止直接改 Landscape 的共享形状。每次地面变动对新旧包围盒并集查询，唤醒失去支撑的物体，刷新角色地板并检查车辆悬挂。坑沿若侵入角色胶囊，先尝试有限上移扫掠，失败则缩小抬高量并重新生成补丁。若附近是站立角色或运行中的车辆，分别验证地板缓存和悬挂查询的失效时机。[R01]

> 若目标平台缺少可用的运行时烹制能力，先验证自有高度场或有限预烘焙形状。不能把只改变渲染的结果标记为已完成的玩法地形。

<a id="sd-11"></a>

## 11 表面材质、植被与远近细节

*让泥土、断面、轮迹和碎石随同一版几何更新*

### 两类数据分开保存

服务器保存每格的基础物理材料与少量持久表面状态。渲染侧用可再生纹理页叠加裸土、焦痕、湿度和沉积物。土层厚度由设计师给定。下挖穿过表层时切换暴露层，新的物理材料必须随同一次碰撞提交生效。

| 表面 | 初始坑深倍率 | 初始宽度倍率 | 行为与视听反馈 |
|---|---|---|---|
| 壤土 | 1.00 | 1.00 | 有坑沿、湿泥团，优先出现暗色裸土 |
| 碎石道 | 0.55 | 0.85 | 浅坑，颗粒沿坡面滚落，撞击声短促 |
| 沥青覆盖层 | 0.25 | 0.70 | 先破路面，露出下方土层后改查基层 |
| 完整基岩 | 0.00 | 0.00 | 标记冲击点，节理岩块由结构系统处理 |

倍率仅作调试，先从命中格选取剖面，再用各顶点的局部约束修正。若原始表面被挖穿，下一事件查询新材料。每格保留稳定 MaterialId，与渲染材质槽分离。物理烹制时为三角面设置相应材质索引，并以返回物理材质的射线抽检。[E04]

### 局部更新与资源回收

1. 首版用每块 64 × 64 的 RGBA8 状态页，纹理池按需分配。页外复制一圈边缘，避免双线性采样串色。通过 `UTexture2D::UpdateTextureRegions` 上传脏矩形，源数据与 Regions 保留到清理回调。[U06]

2. 页表记录 TileKey、TileRev 和分配世代。提交上传前验证世代，旧渲染命令完成前不把同一纹理页发给新块。驱逐后用持久状态重建，细小随机污渍可丢弃。

3. 近景用网格顶点及一圈邻点重算法线，升级阶段固定拓扑才采用 `FastNotifyPositionsUpdated`。远景来自已提交地表降采样，边界锁点并加过渡带。动态面不承诺沿用 Landscape 的 Nanite、LOD 或光照路径。[U07]

4. 草和小石子按稳定散布 ID 移除或重新贴地。树、可阻挡车辆的大石通过结构注册表处理。批量删实例前重建 ID 映射，禁止把可变实例下标写入存档。

### 控制持久与临时细节

把坑缘的裸露层、断面颜色和植被移除标记写入状态页，烟迹随时间衰减。局部战壕延伸只追加受影响的样本。实时阶段先允许微观法线和污渍按距离简化，轮廓与遮挡必须继续与物理表面一致。

<a id="sd-12"></a>

## 12 分层破坏与承重连接

*墙脚被掏空后，哪些构件仍然能够站立*

### 用两种尺度描述同一栋建筑

玩法层用稳定 PartId 表示墙段、梁、楼板和地基。每条承重边包含端点、剩余强度、传力方向和支撑权重。美术层用 Geometry Collection（GC）的层级、节理、碰撞形状及切面表现大块开裂和细碎崩落。资产烘焙建立 PartId 到 GC 引用和局部索引的版本化映射。

```mermaid
flowchart TD
   A[左地基] -. 失去支撑 .-> B[左墙段]
   C[右地基] --> D[右墙段]
   B --> E[横梁]
   D --> E
   E --> F[楼板]
```

### 从地面命中到失稳

1. 地基按固定采样点记录接触面积权重、允许悬空量和承重阈值。对地形候选版重算接地。首个样例取 4 个等权探针，间隙超过 10 cm 视为失去接触，至少 2 点接触才能作为有效锚。

2. 按材料与命中面分配损伤，减少部件耐久和相应接缝强度。移除失效边后，从有效锚沿允许方向遍历。没有路径到锚的连通组进入待坍塌队列，互相连接的悬空环同样会掉落。

3. 重要梁柱增加最小有效支撑权重条件。每轮批量移除不足的边，再做可达性检查直到稳定。限制单 Tick 传播量并保留队列，按稳定 ID 排序。对待坍塌组记录生效 Tick，再核验一次支撑。

4. 到期切换结构阶段，先准备下一个碰撞代理，再移除旧遮挡。破口边缘补断面网格、钢筋和粉尘。专服用代理判断掩体与伤害。动态关键块单独注册和同步，GC 视觉碎块不再阻挡玩家或子弹。

### 一组可实现的离散规则

边强度用 0 至 1000 的整数。每次按命中权重和材料抗性扣减，降到零即断开。横梁 A 的左右两条边各贡献 600 点支撑，需要 500 点。失去左边时保留 600 点，右边也断开则在下一个结构步进入坍塌。边剩余强度与支撑权重是两个独立参数。

> 样例中移除左墙脚，若横梁仍与右侧有效锚相连且支撑足够，横梁保留。切断最后连接后才下落。该规则适合游戏承重判定，不能推导真实应力、弯矩或屈曲。

<a id="sd-13"></a>

## 13 如何让碎块有重量感

*让外力、约束、接触和重力各自承担明确的作用*

### 断裂与推动分步处理

命中先消耗结构强度，对对应 GC 项调用 `ApplyExternalStrain` 或解除指定锚点。确认已脱离后才对受冲击区域施加一次冲量。支撑丢失但没有直接受冲击的部分只依靠重力下落。发射器按受力位置产生力矩，默认去掉随机角速度。[E06] [U08]

| 问题 | 初始策略与验证方式 |
|---|---|
| 大小块同速飞出 | 使用质量敏感冲量。GC 的 `AddImpulse` 在该版本构造均匀场，不按 BoneName 精确选片。需单块控制时使用独立的关键刚体，或验证过的局部场。 |
| 破碎越细越猛烈 | 给事件设总冲量标量预算 J。按暴露面积、遮挡和距离算非负权重，`Ji = J * wi / sum(w)`。零权重跳过，不给每块复制一份 J。 |
| 弹跳与旋转过多 | 混凝土起点取恢复系数 0.05、摩擦 0.8、低线阻尼。检查双方材质合并规则、凸包穿插、惯量与接触点，再调角阻尼和睡眠。 |
| 过早解体 | 分层设置阈值。先分离墙段，再由碰撞损伤处理局部崩角。对同一伤害阶段只保留一个计分来源。 |

### 单位与能量检查

GC 自定义密度 2,400 kg/m³ 对应物理材质 2.4 g/cm³。选定单一密度来源，重烘焙并用已知体积核对实际质量。`GetMassOrDensity` 的密度返回单位为 kg/cm³。输入物理冲量若用 N·s，传入以 kg·cm/s 表示的适配器前乘 100。[E07]

受控试验中，对 100 kg 和 1,000 kg 的静止刚体分别施加 200 N·s，理论速度增量为 2 和 0.2 m/s。若从静止开始，可用 `sum(Ji² / (2 mi))` 估算新增平动能。超过预算时按能量比的平方根统一缩放。已有速度时还需计入 `vi · Ji`，偏心作用还会增加转动能。

### 二次破碎的触发条件

有可靠碰撞前相对法向速度时，取约化质量乘法向速度平方的一半作为入射能量估计。与静态地面碰撞时使用动态体自身质量。达到材料阈值才打开下一级，按接触对和物理步去重。以原生碰撞损伤为准的 GC 不再重复扣除该事件的能量。

> 保持重力 980 cm/s²。无阻力、质心下落 5 m 的理论时间约 1.01 s。理想单次正碰 e = 0.05 对应法向相对动能保留 0.25%。不要把这个比例当成复杂堆积中所有能量的损失率。

<a id="sd-14"></a>

## 14 碎屑、烟尘、声音和残骸

*从开裂、滑移、撞击到沉降，分别驱动不同尺度的反馈*

### 最小事件格式

定义 `FSDPresentationEvent`，含 Epoch、TxnId、Phase、Ordinal、WorldPosition、Normal、MaterialId、Intensity、Velocity、Seed 和 ServerTick。去重键为前四项。视觉随机种子不得影响碰撞代理、物理材料或可通行时间。

| 触发点 | 可用输入 | 产生的表现 |
|---|---|---|
| 冲击发生 | 命中法线、外露面积、材料 | 瞬时冲击尘、泥土团、碎石与短促声音 |
| 接缝松动 | PartId、接缝曲线、失稳 Tick | 裂纹扩展、细屑掉落、局部摩擦声 |
| 大块脱离 | 位置、质量、速度、几何尺度 | 沿断口发尘，保留大块轮廓，避免均匀喷射 |
| 二次撞击 | 接触位置、法线、冲量、材料对 | 底部新尘团、崩角和撞击声，按空间与时间合批 |
| 滑动与停止 | 切向速度、接触时长、静止计时 | 贴地拖尾、碎石滚落、灰尘缓降与持久瓦砾 |

### UE 接入细节

启用 `SetNotifyBreaks(true)` 和 `SetNotifyRigidBodyCollision(true)`。断裂事件带索引，碰撞事件只有组件、冲量、速度等信息，无法可靠指定 GC 内某一块。未知片号的碰撞只用于表现，服务器由独立代理判断伤害。不能将通知中的速度直接视作碰撞前速度。[U09]

客户端按区域、材质、时间窗聚合。初值按 50 cm 和 50 ms 合并同类接触，保留强度峰值和有限累计量。用 Niagara Data Channel 批量写入，优先采用 `WriteToNiagaraDataChannel_WithContext`。监听系统按区域复用，远景先降低细屑数量，再减少尘团和声音并发。[E08] [U10]

### 碰撞与伤害权限

完整结构与终态代理阻挡 Pawn、车辆和命中查询。关键刚体只在专服产生伤害，使用凸碰撞并同步姿态。装饰 GC 只与环境碰撞，禁止反向推动关键刚体。GPU 砾石的碰撞只服务画面。一个 PartId 在同一时刻只有一个玩法阻挡来源。

### 最终残骸如何接管

大块仍有互动价值时由专服控制。稳定计时达到阈值后，若无玩家夹在切换区域内且新旧遮挡轮廓通过测试，替换为简化静态碰撞与实例网格。睡眠只是候选信号。地基再次受损时可按保存的 PartId、姿态与质量重新激活。

<a id="sd-15"></a>

## 15 山崩、隧道与离线模拟

*用空间所有权和阶段代理连接不同模拟尺度*

### 需要哪种几何表达

| 目标效果 | 数据与计算 | 物理与存档 |
|---|---|---|
| 连续战壕、推土和车辙 | 将径向距离替换为到折线段的最短距离。按弧长采样，段间取最大影响，避免接头重复下挖。 | 同一高度场事务。填土工具检查占用。若涉及资源守恒，单独计量挖方与填方。 |
| 砂砾、松土沿坡面滑移 | 可选局部松散层厚度。固定步读取旧层，按超过休止坡度的高差向邻格分配，出量不超过已有量，下一缓冲统一结算。 | 跨块通量守恒，受保护区禁止流入。达到稳定阈值才压实。未加载边界先封闭，加载后重算。 |
| 形成悬挑或任意洞穴 | 在预划定三维区域使用有符号距离场。约定实体为负，挖除球体取 `max(Solid,-Brush)`。按脏砖块重建表面，固定边界采样。 | 区内关闭原高度面及碰撞，持久化体素增量。与地表共享接缝，采用完整三维射线查询。 |
| 大型山崩与楼群坍塌 | Houdini 离线 MPM 或 RBD，导出带时间轴的几何缓存或 VAT。近处少量关键岩块独立模拟。 | 服务器控制阶段、危害窗、分段阻挡与终态地形。视觉缓存缺失时按同一时钟切简模。 |

### Houdini、Blender 与 UE 共用流程

用节理、岩层、侵蚀面和局部崩角制作分级资产。导出稳定 PieceGuid 与 PartId。Houdini 的 `unreal_gc_piece` 表示层级，不能充当唯一碎片 ID。按导入结果核验集群、碰撞壳和锚点映射。[H01]

离线模拟输出 Alembic 供 Blender 检查及 UE Geometry Cache 导入，或为固定播放方案准备 VAT。另交清单记录米与厘米转换、轴向、帧率、根变换、接缝、阶段时间和碰撞代理。用 1 m 标尺、起止帧和三个地标做回读测试。[H02] [H03]

`TickAtThisTime` 按服务端起点追播缓存。Chaos Cache 为单独的可选路径，实验性插件不进入玩法依赖。山崩开始时冻结或排队重叠地形请求，终态提交后用新基准重算。首版不做全图实时 MPM。[H04]

### 大型山崩的阶段交付

例如把一次坍塌分为预裂、崩落、沉积三个阶段。预裂保留原路，崩落由服务端开启危险体积并逐段封路，沉积后一次提交新坡面、巨石与改道入口。中途加入的玩家从当前阶段开始。缓存加载失败也按相同的代理和时刻执行。

<a id="sd-16"></a>

## 16 服务器权威与分区复制

*网络传递可恢复的结果，不依赖各机器重演刚体运动*

### 三类网络数据

| 通道 | 载荷 | 丢包和迟加入策略 |
|---|---|---|
| 状态目录 | 区域 Actor 上的 Fast Array，记录 TileKey、目标版本、哈希、构件状态与持久残骸 ID | 新增或修改调用 MarkItemDirty，删除调用 MarkArrayDirty。只用来发现当前状态。[N01] |
| 数据补丁 | 按连接兴趣集发送整组清单和压缩的高度差、材料、锚点与代理变更 | 以 BaseRev 为前提，支持分片重组、确认、超时补取快照。补取请求走客户端拥有的组件。 |
| 短时表现 | 位置、材质、强度、Seed、Phase 和 Tick | 允许过期丢弃。历史事件不补播。关键刚体的权威姿态走独立 Actor 或状态代理。 |

### 事务与版本

```text
Header   = Schema, WorldId, Epoch, TxnId, CommitTick, ManifestHash
Member   = ObjectKey, BaseRev, NewRev, Codec, RawLength, ContentHash
Fragment = TxnId, MemberIndex, PartNo, PartCount, Payload, CRC
```

服务端只接受已验证的游戏输入。区块与构件有独立的单调版本。使用规范字节序和显式字段长度，禁止直接发送含填充的 C++ 结构体。校验接收者权限、范围、分片数、总长、解压上限和哈希。限流重传并限制每连接在途字节。

接收规则依次检查世界、世代与清单。已应用成员跳过，基准匹配才可暂存，缺口等待短窗口后从该对象快照恢复。某成员已经更新到更晚版本且无法构成一致切面时，重取整组最新快照。所有本地相关成员及接缝依赖齐备后复用第 09 节提交器。

按行合并连续变更点，载荷写入行号、起列、长度和最终 Z 值。若补丁比完整页大则直接发送完整页。材料与结构表另编码。接缝依赖缺失时暂停该组，保留旧版并优先请求缺页。

### 一个可复现的乱序场景

事务 91 把 A 从 7 改到 8，B 从 3 改到 4，同时把墙段 W 从 1 改到 2。若 B 先到，客户端仍显示旧地面。A 只有版本 6 时请求补齐，W 重复包不再扣血。三项都就绪后合并切换。跨 Actor RPC 与多个 OnRep 回调不能当作提交顺序。[N02]

> 沿用宿主复制栈。Iris 和 Replication Graph 不能在同一 NetDriver 共用。服务端按距离、潜在交互和可见性分配带宽，近处碰撞与掩体优先。[N03]

<a id="sd-17"></a>

## 17 流送、导航、存档与重放

*组件可卸载，已发生的破坏必须保留*

### World Partition 与传送

区域以稳定 WorldId、ZoneId 和整数 TileKey 寻址。组件用软引用或注册表连接，避免跨区硬引用把大量 Actor 绑在一起加载。按玩家、载具和预定传送位置预取一圈接缝依赖。区域卸载只释放组件，已提交变更保留在账本或磁盘。[N04]

传送前设置 Streaming Source。`IsStreamingCompleted` 通过后仍要核对期望修订、邻域和碰撞探针。准备期间保持在安全出生点。加载不完整时，飞行弹道应命中既定边界代理或延迟结算，不能视作空气。

### 导航与移动

Recast 运行时生成选 Dynamic，才能在新表面生成可行走区域。先确保活动组件实际导出当前三角面，更新导航八叉树，再对新旧包围盒并集标脏。若重注册已触发刷新则不重复标记。合批重建期间禁止 AI 进入待确认区域，重建后用路径查询验收。[N05]

World Partitioned NavMesh 在本版本标为实验性。可先在非分区试验场验收动态导航。坡度、台阶、高度和代理半径按宿主配置测试，不能只观察可视化颜色。[N06]

### 快照与恢复

| 场景 | 恢复顺序 |
|---|---|
| 断线重连 | 订阅服务端快照水位 S 及其后续日志。校验 ManifestHash，恢复可见区域与依赖，再应用大于 S 的变更。 |
| 崩溃恢复 | 定期写临时快照，校验后原子替换。事务日志按长度、版本、校验和提交标志截断坏尾。已落盘水位后才可回收旧日志。 |
| 资产重烘焙 | 比对基础高度、材料表和结构拓扑哈希。版本不兼容则显式迁移或拒载，禁止把旧增量默默叠到新基准。 |
| 回放拖动 | 保存按服务端 Tick 索引的快照与日志，和 DemoNetDriver 检查点对齐。跳转时更换本地加载世代、取消旧任务，静默快进，禁发伤害、RPC 和历史尘效。[N07] |

检查点必须包含尚未完成的结构倒计时、可移动关键块的姿态与速度、已消费伤害窗、序列时间和剩余关键任务。恢复时先重建静态世界，再放回动态体，最后恢复输入。

首版默认保存本局状态，跨局持久化由宿主开启。专服存档写入异步队列。若要求确认后绝不丢失，则在确认前等待事务日志持久化，并单独测量延迟。

<a id="sd-18"></a>

## 18 性能预算与退化策略

*把每次破坏的成本拆开，避免平均帧率掩盖最坏停顿*

### 可复算的容量

16 m 分块、25 cm 格距下，一块拥有 4,096 个点。基础 int32 高度占 16 KiB，int16 高度增量为 8 KiB，单通道 uint8 材质为 4 KiB。64 × 64 RGBA8 视觉页占 16 KiB，带一圈边缘时占 17,424 B。上述不含网格、物理、索引、邻域及对象开销。

以 1,024 m × 1,024 m 为例，共 4,096 块。全常驻的高度增量需 32 MiB。若全图使用 8,192 三角面的近景分块，将达到约 3,355 万个三角面。只让受影响区分配增量，并为近景碰撞和显示组件建立有上限的池。

### 初始目标，待实测

| 项目 | 初拟门槛 | 如何测 |
|---|---|---|
| 客户端游戏线程 | 增量 P95 ≤ 1.5 ms，P99 ≤ 3 ms | 比较同一镜头开关破坏的采样。分离网格安装与物理重建。 |
| 客户端 GPU | 增量 P95 ≤ 2 ms | 记录脏页上传、碎石、透明粒子过绘和阴影。 |
| 30 Hz 专服 | 插件游戏线程 P95 ≤ 2 ms | 分开记录图遍历、烹制等待、宽相、唤醒和网络编码。 |
| 可互动延迟 | 常态受理至专服提交 P95 ≤ 100 ms | 不含链路 RTT。另报客户端收到至安装延迟及最旧未处理事件年龄。 |
| 带宽 | 初始单连接常态 ≤ 64 KiB/s | 单报补快照峰值及可靠队列。20 次/秒、每次 777 个 int16 仅裸高度已约 30.4 KiB/s。 |

### 测试负载与优先级

在相同硬件和构建上采集无破坏基线、持续 20 次/秒、局部 1 秒 80 次重叠爆炸、房屋连锁坍塌和 64 人分散五种轨迹。每组预热 30 秒、录 120 秒、重复三次。记录构建 SHA、分辨率、CPU、GPU 和网络条件。[P01]

以 20 次命中每秒、每次重建 4 块估算，未经合并每秒需处理约 65.5 万个碰撞三角形。该数字是输入量，不能据此推算毫秒。单独跟踪每笔受理到提交的等待时间，防止异步烹制因连续取消而长期饥饿。

先减少粉尘、碎石与远景刷新，再合并同块烹制和导航请求。权威队列过载时在受理前限流。严禁为达帧率丢弃已确认的碰撞更新。持续超限时将热区改用第 10 节的高度场后端或缩小单次烹制块。

<a id="sd-19"></a>

## 19 首个可玩样例与验收矩阵

*让每个缺陷都能还原到一笔事务、一组代理和一个版本*

### 测试地图 SD_ProofGround

布置 2 × 2 块、32 m 见方的泥地，中心为四块交点。另设坡面、保护道路、四探针墙脚、带睡眠刚体的斜坡、载具和 AI 起终点。平地数值基线与结构场景分开运行，避免地基保护改变校验值。

| 编号 | 操作 | 通过条件 |
|---|---|---|
| G01 | 在四块交点重复命中两次，再测只抬高和禁挖 | 高度、数量、CRC 与第 08 节一致。分块顺序打乱后无差异。 |
| G02 | 刷过负坐标、块角和未加载邻块，强制晚到旧回调 | 共享点完全相等，旧版本不激活，无镜像和边缘裂缝。 |
| C01 | 沿坑内外做射线、胶囊下扫、车辆驶入和地板检测 | 提交后射线与同一三角面高度误差 ≤ 1 cm，无隐形旧地面、穿底或重复命中。 |
| C02 | 睡眠箱体下方挖坑，另一侧抬高至接触角色 | 箱体恢复下落。角色不被推出场景，不可用代理不对外发布。 |
| S01 | 逐次移除地基与最后一条承重边，重复发送命中 | 保留有效支撑，失支后分组坍塌。每个伤害窗结算一次，关掉 Niagara 结果相同。 |
| P01 | 受控质量、单次冲量、5 m 下落及碰撞测试 | 质心速度比约 10 比 1，初拟误差 5%。无阻力下落时间误差 ≤ 2 个物理步。 |
| N01 | 两端 100 ms RTT、5% 丢包、乱序、重连、传送 | 追平后相关块和结构哈希相等。无迟到冲击、半堵墙或永久等待。 |
| W01 | 反复流送、读档、回放前后跳转，AI 穿过缺口 | 玩家落在有效表面，路径绕开瓦砾。日志损坏可回退到最近完整事务。 |

### 视觉验收

固定镜头、相同命中点、相同光照各录制一次纯碰撞体、无粉尘成片和完整成片。逐帧核对失去支撑、首次下落、二次崩角及地面接触时刻。若关掉粉尘后仍显轻飘，先检查冲量重复、接触穿插与尺度。

### 调试视图

按 TxnId 串联 `Plan / Build / Cook / Swap / Publish / Nav / Net` 计时。叠加显示实测碰撞高度、TileRev、代理版本、材质 ID、支撑边和休眠数量。自动导出失败点、请求序列、基线哈希与当前补丁。以此区分形变错误、版本过期和视觉偏差。

<a id="sd-20"></a>

## 20 分阶段开发与发布条件

*先消除打包风险，再扩展规模*

### 实施顺序

| 里程碑 | 主要工作 | 进入下一阶段的条件 |
|---|---|---|
| M0　构建验证 | 建立最小插件、空白地图、单块网格、一次下挖与探针。禁用所有美术依赖。 | Development Game、Shipping 客户端和独立 Server 各自运行。记录烹制与切换耗时。 |
| M1　地形闭环 | 实现整数核、分块所有权、双缓冲、区域保护和重建。完成数值样例与物理探针。 | G01、G02、C01、C02 全部通过。首个可玩弹坑可交关卡验证。 |
| M2　权威状态 | 接入事务目录、补丁、快照、存档、晚加入和流送。先做一堵有完整与破损两态的墙。 | 两客户端与一专服通过 N01。切换新旧碰撞时记录追踪数据。 |
| M3　结构与反馈 | 实现地基支撑、分层 GC、关键刚体、废墟代理、遮罩与材质化 NDC 事件。 | S01、P01 通过，纯服务器无 Niagara 和离线缓存依赖。 |
| M4　大地图 | 导航、关卡烘焙工具、回放、远景、性能压测和预算回收。 | W01 和第 18 节预算经目标硬件复核。记录仍不支持的平台。 |
| M5　扩展 | 按地图需求接入山崩缓存、松散层、局部 SDF 或独立 Chaos 高度场。 | 每个后端独立通过碰撞、存档、跨界、退化与网络回归。 |

### 第一批任务可以直接分配

1. 程序建立 `SDCore/Private/Stamp.cpp`、`TileStore.cpp` 与 `Tests/Stamp.spec.cpp`，用第 08 节校验向量冻结整数语义。

2. 引擎接入先做 `SDTerrain/Private/DynamicMeshBackend.cpp` 和 `SDRuntime/Private/CommitCoordinator.cpp`。强制模拟失败、超时与世代变化。

3. 关卡与技术美术准备平地、墙脚和残骸样本。导出锚点、代理和保护深度，确认破口尺寸能通过角色胶囊、能遮挡射线。

4. 联机工程用录制好的 Commit 数据先做无渲染的乱序恢复测试，待单块打包通过后接入真实几何。

> 本文为目标架构。数值样例已在 UE 外复算。没有在 UE 5.9 工程中完成插件编译、打包、Chaos 回归或性能测量。所有成本门槛均为初拟验收标准。

<a id="sd-21"></a>

## 21 UE 5.9.0 源码定位

*可点击各条目回到对应声明、实现或文档*

本次核查使用 UnrealEngine/UnrealEngine 的 5.9 分支 [E01]，固定提交 `7db6902dcb96f9b7ae805b2f3a5df2eb951d36af`。后续升级先对照这些位置的宏、导出、线程和单位，再执行第 19 节回归。定位到 Private 目录仅用于阅读，插件通过公开声明链接。

### 源码与实现

- **E01**　[版本基准 / Build.version](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Build/Build.version)

- **E02**　[Landscape 碰撞编辑宏](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Landscape/Classes/LandscapeHeightfieldCollisionComponent.h#L241-L264)　/　[高度数据](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Landscape/Classes/LandscapeHeightfieldCollisionComponent.h#L127-L162)　/　[编辑器实现](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Landscape/Private/LandscapeCollision.cpp#L1519-L1584)

- **E03**　[DynamicMesh 碰撞开关](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Public/Components/DynamicMeshComponent.h#L710-L795)　/　[SetMesh](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Public/Components/DynamicMeshComponent.h#L209-L216)　/　[完成回调](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Public/Components/DynamicMeshComponent.h#L832-L841)

- **E04**　[同步、异步与物理重建](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Private/Components/DynamicMeshComponent.cpp#L1598-L1713)　/　[三角材质](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Private/Components/DynamicMeshComponent.cpp#L1469-L1494)　/　[烹制](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Engine/Private/PhysicsEngine/BodySetup.cpp#L496-L561)

- **E05**　[高度场重采样和列映射](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp#L678-L761)　/　[EditHeights](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp#L790-L828)　/　[导出声明](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/Chaos/Public/Chaos/HeightField.h#L42-L54)

- **E06**　[GC 冲量场](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionComponent.cpp#L1383-L1446)　/　[断裂和锚定](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionComponent.cpp#L6830-L6869)　/　[事件声明](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Public/GeometryCollection/GeometryCollectionComponent.h#L1220-L1280)

- **E07**　[质量与密度来源](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionObject.cpp#L476-L533)　/　[GC 资产参数](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/GeometryCollectionEngine/UGeometryCollection)

- **E08**　[Niagara Data Channel 批量写入](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraDataChannelFunctionLibrary.h#L149-L165)　/　[旧接口](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraDataChannelFunctionLibrary.h#L49-L52)

### 引擎接入说明

- **U01**　[Landscape Patch 运行时限制](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/LandscapePatch/ULandscapePatchComponent/FixBindings)　/　[可见性开口](https://dev.epicgames.com/documentation/en-us/unreal-engine/landscape-visibility-tool-in-unreal-engine)　/　[Nanite 地形重建](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-nanite-with-landscapes-in-unreal-engine)

- **U02**　[插件及模块](https://dev.epicgames.com/documentation/en-us/unreal-engine/plugins-in-unreal-engine)　/　[GeometryFramework 构建依赖](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/GeometryFramework.Build.cs)　/　[GC 构建依赖](https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/GeometryCollectionEngine.Build.cs)

- **U03**　[UWorldSubsystem 的生命周期与世界类型](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UWorldSubsystem)

- **U04**　[简单与复杂碰撞的适用边界](https://dev.epicgames.com/documentation/en-us/unreal-engine/simple-versus-complex-collision-in-unreal-engine)　/　[UDynamicMeshComponent](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/GeometryFramework/UDynamicMeshComponent)

- **U05**　[异步烹制完成与 BodyInstance 的区别](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UBodySetup/CreatePhysicsMeshesAsync)

- **U06**　[UTexture2D 局部上传](https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UTexture2D)

- **U07**　[动态网格的渲染约束](https://dev.epicgames.com/documentation/en-us/unreal-engine/geometry-scripting-users-guide-in-unreal-engine)

- **U08**　[Chaos 场和默认速度模式](https://dev.epicgames.com/documentation/unreal-engine/chaos-fields-user-guide-in-unreal-engine)　/　[Geometry Collection 组件](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/GeometryCollectionEngine/UGeometryCollectionComponent)

- **U09**　[FChaosBreakEvent](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/FChaosBreakEvent)　/　[FChaosPhysicsCollisionInfo](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/ChaosSolverEngine/FChaosPhysicsCollisionInfo)

- **U10**　[Niagara Data Channels 的使用方式](https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-data-channels-overview)

<a id="sd-22"></a>

## 22 联网、内容制作与参考实现

*资料的适用范围与验证状态*

### 复制、流送与分析

- **N01**　[FFastArraySerializer 的状态标脏](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/NetCore/FFastArraySerializer)

- **N02**　[RPC 和属性的执行顺序](https://dev.epicgames.com/documentation/en-us/unreal-engine/replicated-object-execution-order-in-unreal-engine)

- **N03**　[Iris 与 Replication Graph 的兼容边界](https://dev.epicgames.com/documentation/en-us/unreal-engine/migrate-to-iris-in-unreal-engine)

- **N04**　[World Partition 流送](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine)　/　[IsStreamingCompleted](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/UWorldPartitionSubsystem/IsStreamingCompleted)

- **N05**　[动态导航与修改器模式](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-how-to-modify-the-navigation-mesh-in-unreal-engine)　/　[导航八叉树和脏区](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/NavigationSystem/UNavigationSystemV1)

- **N06**　[分区导航网格的实验性状态](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partitioned-navigation-mesh)

- **N07**　[回放与 DemoNetDriver](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-the-replay-system-in-unreal-engine)

- **P01**　[Unreal Insights 性能追踪](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-insights-in-unreal-engine)　/　[UE 5.9 发布说明](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-9-release-notes)

### 资产工具链

- **H01**　[SideFX 的 Geometry Collection 层级与分组属性](https://www.sidefx.com/docs/houdini/unreal/chaosintegration)

- **H02**　[Houdini MPM](https://www.sidefx.com/docs/houdini/mpm/index.html)　/　[Alembic 数据交换](https://www.sidefx.com/docs/houdini/io/alembic.html)

- **H03**　[SideFX Labs Vertex Animation Textures](https://www.sidefx.com/docs/houdini/nodes/out/labs--vertex_animation_textures-3.1.html)

- **H04**　[Geometry Cache 播放接口](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/GeometryCache/UGeometryCacheComponent)　/　[Chaos Caching 插件状态](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/PluginIndex/ChaosCaching)

### 设计参考与开源对照

- **D01**　[DICE 2007 的高度场与遮罩，见 §5.2.5 及 §5.5](https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/chapter5-andersson-terrain-rendering-in-frostbite.pdf#page=11)

- **D02**　[Battlefield 3 地表物理材质与破坏深度图，见第 9、11 页](https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc12-terrain-in-battlefield3.pdf#page=9)

- **D03**　[Battlefield V 首发说明中的叠坑、坡面与只抬高，见 Terrain](https://eaassets-a.akamaihd.net/dice-commerce/Casablanca/Update_Notes/Battlefield_V_Launch_Notes_v3.pdf#page=120)

- **D04**　[EA 对 Battlefield 6 部件破坏的访谈](https://www.ea.com/news/how-battlefield-6-redefined-destruction)　/　[SIGGRAPH 2026 讲座摘要](https://s2026.conference-schedule.org/presentation/?id=gensub_135&sess=sess366)

- **R01**　[RecoilEngine 的局部变形与硬度](https://github.com/beyond-all-reason/RecoilEngine/blob/84a7ad2d6dc1867f1b3df5d7acc4cde2a2c1eb6c/rts/Map/BasicMapDamage.cpp#L88-L177)　/　[Jolt 的形状更新和唤醒](https://github.com/jrouwe/JoltPhysics/blob/e1e237ba59550369145b8f05b0e81a909d8d9e2c/Samples/Tests/Shapes/DeformedHeightFieldShapeTest.cpp#L78-L125)

- **R02**　[Venice Unleashed 的 BF3 弹坑参数示例](https://github.com/VeniceUnleashed/VEXT-Samples/blob/master/crater/ext/Server/__init__.lua)

> DICE 的公开资料用于确定功能边界。RecoilEngine、Jolt 和社区 Mod 只作可读对照。本文的整数核与协议独立设计。已用独立 Python 计算及 C++17 标量程序交叉复算第 08 节四组数据，未对引擎运行结果作实测承诺。

[E01]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Build/Build.version
[E02]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Landscape/Classes/LandscapeHeightfieldCollisionComponent.h#L241-L264
[E03]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Public/Components/DynamicMeshComponent.h#L710-L795
[E04]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/GeometryFramework/Private/Components/DynamicMeshComponent.cpp#L1598-L1713
[E05]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp#L678-L761
[E06]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionComponent.cpp#L1383-L1446
[E07]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Source/Runtime/Experimental/GeometryCollectionEngine/Private/GeometryCollection/GeometryCollectionObject.cpp#L476-L533
[E08]: https://github.com/UnrealEngine/UnrealEngine/blob/7db6902dcb96f9b7ae805b2f3a5df2eb951d36af/Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraDataChannelFunctionLibrary.h#L149-L165
[U01]: https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/LandscapePatch/ULandscapePatchComponent/FixBindings
[U02]: https://dev.epicgames.com/documentation/en-us/unreal-engine/plugins-in-unreal-engine
[U03]: https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UWorldSubsystem
[U04]: https://dev.epicgames.com/documentation/en-us/unreal-engine/simple-versus-complex-collision-in-unreal-engine
[U05]: https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UBodySetup/CreatePhysicsMeshesAsync
[U06]: https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/Engine/UTexture2D
[U07]: https://dev.epicgames.com/documentation/en-us/unreal-engine/geometry-scripting-users-guide-in-unreal-engine
[U08]: https://dev.epicgames.com/documentation/unreal-engine/chaos-fields-user-guide-in-unreal-engine
[U09]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/FChaosBreakEvent
[U10]: https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-data-channels-overview
[N01]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/NetCore/FFastArraySerializer
[N02]: https://dev.epicgames.com/documentation/en-us/unreal-engine/replicated-object-execution-order-in-unreal-engine
[N03]: https://dev.epicgames.com/documentation/en-us/unreal-engine/migrate-to-iris-in-unreal-engine
[N04]: https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine
[N05]: https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-how-to-modify-the-navigation-mesh-in-unreal-engine
[N06]: https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partitioned-navigation-mesh
[N07]: https://dev.epicgames.com/documentation/en-us/unreal-engine/using-the-replay-system-in-unreal-engine
[P01]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-insights-in-unreal-engine
[H01]: https://www.sidefx.com/docs/houdini/unreal/chaosintegration
[H02]: https://www.sidefx.com/docs/houdini/mpm/index.html
[H03]: https://www.sidefx.com/docs/houdini/nodes/out/labs--vertex_animation_textures-3.1.html
[H04]: https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/GeometryCache/UGeometryCacheComponent
[D01]: https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/chapter5-andersson-terrain-rendering-in-frostbite.pdf#page=11
[D02]: https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc12-terrain-in-battlefield3.pdf#page=9
[D03]: https://eaassets-a.akamaihd.net/dice-commerce/Casablanca/Update_Notes/Battlefield_V_Launch_Notes_v3.pdf#page=120
[D04]: https://www.ea.com/news/how-battlefield-6-redefined-destruction
[R01]: https://github.com/beyond-all-reason/RecoilEngine/blob/84a7ad2d6dc1867f1b3df5d7acc4cde2a2c1eb6c/rts/Map/BasicMapDamage.cpp#L88-L177
[R02]: https://github.com/VeniceUnleashed/VEXT-Samples/blob/master/crater/ext/Server/__init__.lua
