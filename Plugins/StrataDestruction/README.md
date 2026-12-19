# StrataDestruction 开发基线

宿主为 Enchanter，使用源码版 UE 5.9.0 和 Win64。对应根目录架构文档第 03、06–08、10、20 节。

## 运行

打开 Enchanter.uproject，载入 /Game/Maps/SD_M0 后播放。保留宿主原有默认地图。测试关卡仅在运行时生成地表，普通编辑视口中看不到地形。第一帧创建平地，第二帧在中心下挖。输出日志搜索 SD M0。

关闭占用项目的 Live Coding 会话，在项目根目录运行

~~~powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Scripts\Test-SD.ps1
~~~

脚本读取当前用户注册的源码引擎路径。也可传入 -EngineRoot 指向包含 Engine 的目录。-SkipBuild 可跳过 Editor 编译。脚本执行两个自动化测试并通过 UnrealEditor-Cmd -game -nullrhi 验证地图。各进程限时 180 秒。详见 Saved/Logs/SDTests.log 和 SDProbe.log。

Scripts/CreateSDMap.py 供空工程重建样例，需在 PythonScriptPlugin commandlet 下执行。已有同名地图时拒绝覆盖。正常构建无需 Python。

## 实现边界

- SDCore 仅依赖 Core。TileStore 按 64 × 64 半开区间存储增量。Stamp 使用整数毫米、25 cm 格距和整笔坡度约束。G01 覆盖四组 CRC、点数、最大坡差、中心高度、首击归属和两种块顺序。
- SDRuntime 提供 Game 和 PIE 世界的 Epoch 以及同步提交器。Commit 测试注入超时、准备失败、探针失败和过期结果。超时在阶段之间检查，无法中断同步烹制。
- SDTerrain 的 ASDRegionHost 是单块样例，要求单位缩放、无旋转、平地基准。双组件在 TG_PrePhysics 切换，沿 Visibility 检查中心、坑沿和外围，命中组件、法线方向和高度误差均通过后发布版本。cook 计量 UpdateCollision，swap 计量组件显隐与碰撞开关，不含射线。
- SDStructure、SDNet、SDPresentation、SDEditor 仅建立模块与依赖。Server Target 禁用引擎插件默认启用，显式启用 EnhancedInput。新增专服功能时需声明所需插件。
- 当前使用整块扫描、统一保护参数和只读零高度外缘。尚无流送、多块物理事务、蓝图命中队列、网络同步或生产资产。SD_M0 与后续 SD_ProofGround 分开维护。

## 下一步验收

按架构文档 M0，分别构建并烹制 Win64 Development Game、Shipping Game 与独立 Development Server，显式包含 /Game/Maps/SD_M0。启动时指定该地图和 -SDExitAfterProbe。成功时进程退出码为 0，提交失败为 1，外部运行器应设置超时。Shipping 下日志可能被裁剪。逐文件编译和 Editor 的 -game 测试无法覆盖打包后的物理烹制与链接，需独立记录结果。
