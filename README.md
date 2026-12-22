# MGS4NoYellowFilter

**中文** | [English](README.en.md)

Metal Gear Solid 4: Guns of the Patriots — Master Collection (PC, Steam appid 2492670) 的 ASI 插件，用于移除游戏后处理滤镜施加的黄色调色，清除 16:10 等非 16:9 显示器上下（或左右）黑边区域的残留花屏，去除预渲染剧情过场动画（4K BK2 FMV）中直接烘焙在画面像素里的暖黄/棕褐色调（自 v3.1 起），并在实时滤镜与过场动画两条调色路径上把饱和度恢复到与滤镜前原画面一致的自然水平（自 v3.2 起，v3.2.1 收紧为原片饱和度）。

- 源码：[src/main.cpp](src/main.cpp)
- 全部参数与偏移：[PARAMETERS.md](PARAMETERS.md)
- 离线调色模拟工具：[tools/tune_grade.py](tools/tune_grade.py)
- 调色前后对比预览：[docs/tune_final_compare.png](docs/tune_final_compare.png)

## 下载

- **Release 页面（推荐）**：<https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/latest>
- **直接下载 v3.2.1 插件**：<https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.2.1/MGS4NoYellowFilter.asi>
- 旧版 v3.2.0（饱和度 ×1.15，偏艳）：<https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.2.0/MGS4NoYellowFilter.asi>
- 旧版 v3.1.0（无饱和度调整）：<https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.1.0/MGS4NoYellowFilter.asi>
- 旧版 v3.0.0（无过场动画去黄）：<https://github.com/MXYLR/MGS4-Remove-yellow-filter/releases/download/v3.0.0/MGS4NoYellowFilter.asi>
- 仓库内预编译文件：[build/MGS4NoYellowFilter.asi](build/MGS4NoYellowFilter.asi)（与 v3.2.1 Release 附件相同，MD5 `21a451d50db76c0179d7af117dc4d434`）

## 安装

**不需要安装任何其它工具，也不会修改任何游戏原始文件**——插件只是一个 `.asi`，由游戏自带的 Ultimate ASI Loader（`MGS4\winmm.dll`）在启动时加载，改动只作用于运行时内存。

1. **完全退出游戏**：如果游戏正在运行，先从游戏内正常退出，并在 Steam 中确认 `mgs4.exe` 已结束（任务管理器里看不到 `mgs4.exe`）。插件只会在进程启动时加载，不重启不会生效。
2. **找到游戏目录**：Steam 库 → 右键 *METAL GEAR SOLID 4* → 管理 → 浏览本地文件，进入 `MGS4\` 子目录（里面能看到 `mgs4.exe` 和 `winmm.dll`）。
3. **放入插件**：把下载的 `MGS4NoYellowFilter.asi` 复制到 `MGS4\scripts\` 文件夹。如果 `scripts` 文件夹不存在，手动新建一个即可。最终目录结构应类似：

   ```
   METAL GEAR SOLID 4\
   └─ MGS4\
      ├─ mgs4.exe
      ├─ winmm.dll                 （Ultimate ASI Loader，游戏自带）
      └─ scripts\
         └─ MGS4NoYellowFilter.asi
   ```

4. **从 Steam 正常启动游戏**。无需设置启动项、无需额外下载。Steam 覆盖层（FPS 显示、截图等）开或关都可以正常工作。
5. **（可选）确认已加载**：启动后在 `MGS4\scripts\` 下会出现 `MGS4NoYellowFilter.log`，正常内容应包含：

   ```
   hook installed at mgs4.exe+0x7a2e90
   Present call site hook installed at mgs4.exe+0x562fd2
   FMV frame thunk hook installed at mgs4.exe+0x2d4a70
   FMV BinkOpen/BinkClose pointer hooks installed
   letterbox margins cleared: backbuffer 1920x1200
   noise_filter bypassed: active shader forced to col_filter
   ```

   进入剧情过场动画时还会出现 `FMV open: d3272_pdm.bk2 (flags 0x0) -> graded` 和 `FMV grade active: d3272_pdm 3840x2160 (mean Y=… Cr=… Cb=…)`；非剧情视频（广告、片尾等）则记录为 `-> untouched`。

   （`letterbox margins cleared` 一行的分辨率随你的显示设置变化；如果出现 `bytes mismatch`、`hook not installed` 或 `FMV frame thunk hook failed` 等字样，说明游戏版本/文件与插件不匹配，需要更新偏移。）

6. **卸载**：删除 `MGS4\scripts\MGS4NoYellowFilter.asi`（以及可选的 `MGS4NoYellowFilter.log`），重新启动游戏即完全恢复原样。

常见问题：

- 放进去了没效果 → 九成是没有完全重启游戏，或放错目录（必须是 `MGS4\scripts\`，不是游戏根目录）。
- 上下黑边里有文字/数字 → 那是外部 FPS/GPU 叠加层的绘制内容，不是花屏，插件只清理游戏残留在黑边的旧画面。
- 画面偏色程度不合口味 → 见下方“改参数”，四个浮点数即可自行微调。

## 功能

1. **调色替换（col_filter）**
   MGS4 的全屏滤镜有两个像素着色器变体：`dmapack_col_filter` 和 `noise_filter`（后者叠加一层不受 CB0 控制的 2D LUT，标题/演示路径会选中它，即使 CB0 中性也会留下黄绿色偏色）。插件在滤镜对象每帧更新函数（`mgs4.exe+0x7a2e90`）返回后：

   - 把常量缓冲区 CB0（`obj+0x310`）的调色参数改写为一组降红、提蓝的中性冷却参数（见下）；
   - 把当前激活着色器指针（`obj+0x3e8`）强制指向 `col_filter`（`obj+0x2e8`），绕过 `noise_filter` LUT；
   - CB0 中淡化颜色/权重（`cb[20..23]`）、暗角（`cb[24..25]`）保持游戏原值不动，因此剧情淡入淡出、暗角、HUD 等仍正常工作。

2. **黑边清理（ClearView）**
   引擎把 16:9 画面绘制到与显示比例匹配的后缓冲中央条带（例如 1920x1200 上的 y=60..1139），却从不清理条带外的行，导致上下出现陈旧内容花屏。插件在引擎自身的 Present 调用点（`mgs4.exe+0x562fd2`）做内联 detour，在 Present 之前用 `ID3D11DeviceContext1::ClearView` 把条带外区域清成黑色。**故意不修改 DXGI swapchain vtable**——那样会和 Steam 覆盖层的 Present hook 递归，启动即栈溢出。

3. **过场动画去黄（FMV，v3.1 新增，v3.2 起饱和度与原片一致）**
   剧情过场动画是预渲染的 4K Bink2（`.bk2`）视频，画面里的暖黄/棕褐色调直接烘焙在视频像素中，根本不经过 `col_filter` 滤镜（这也是 v3.0.0 下“部分过场动画还是黄”的原因）。插件在引擎的 Bink 帧上传入口（`mgs4.exe+0x2d4a70`）挂 hook，在 Y/Cr/Cb 平面送进 GPU 之前逐帧做自适应白平衡：

   - 只处理剧情过场视频：文件名规则为 `d<数字>….bk2` 且不以 `_mv.bk2` 结尾，即 `MGS4\ww\BK2\BK2\` 下的 `d3272_pdm`、`d3274_pdm`、`d4030_pdm`、`d5120_24d`、`d5130_pdm` 五个；广告（`L*_CM_*`）、`*_mv` 短片、片尾 `logan_Video1` 等保持原样；
   - 每帧统计 Y/Cr/Cb 均值，按“灰度世界”假设求出让 RGB 均值归一化、且保持亮度不变的对角增益（白平衡在前），再在其后应用共用的饱和度设置（`kFmvDesat = 0.10 − kSatBoost = 0.0`，即取消 Grade C 原来的 10% 去饱和，饱和度与滤镜前原画面一致，灰色仍为灰色）；先白平衡后调饱和度，保证偏暖帧调色后均值保持中性；
   - 暖色校正在偏暖的帧上生效：暖度 = `128 − meanCb`，在 0..4 之间线性渐入；增益比（对数跨度）封顶为 Grade C 的 `ln(1.52/0.81)=0.63`，不会出现过度校色；偏冷/偏绿的帧不做白平衡也不改饱和度（`kSatBoost = 0.10` 下矩阵为单位阵，原样输出）；
   - 运算本身为 AVX2（无 AVX2 时回退 SSE2）+ 多线程（按 4 条水平条带并行），4K 帧实测约 2.2 ms。

4. **饱和度还原（v3.2 新增，v3.2.1 收紧为自然观感）**
   游戏原来的滤镜带 10% 去饱和（`desat = 0.10`），画面因此偏灰。插件用共用常量 `kSatBoost`（见 [src/main.cpp](src/main.cpp)）把它扣掉：`col_filter` 的 `cb[3] = 0.10 − kSatBoost`，FMV 的 `kFmvDesat = 0.10 − kSatBoost`，着色器中 `desat` 为负即绕亮度 `luma = 0.59r + 0.30g + 0.11b` 放大色度（权重和为 1，灰色保持不变）。**v3.2.1 取 `kSatBoost = 0.10`，两条路径的 `desat = 0.0`：饱和度与滤镜前原画面完全一致，不额外放大，观感最自然**（v3.2.0 的 `0.25` 把色度放大 1.15 倍，偏艳，已弃用）。只改实时滤镜的 CB0 与剧情 FMV 的调色矩阵，非剧情视频、HUD、淡入淡出与暗角不受影响。想要更鲜艳可调大 `kSatBoost`（`0.15` = ×1.05，`0.25` = ×1.15）；小于 `0.10` 则比原片更灰（`0` = v3.1 的 10% 去饱和）。

## 当前调色参数（Grade C）

| CB0 槽位 | 含义 | 值 |
|---|---|---|
| `cb[0..3]` | R/G/B 增益, 去饱和 | `0.81, 0.895, 1.52, 0.00`（`0.00 = 0.10 − kSatBoost`，饱和度 = 原片） |
| `cb[4..7]` | 对比度, 亮度 | `1.0, 0.0` |
| `cb[8..11]` | 下限钳制 (clamp min) | `0, 0, 0` |
| `cb[12..15]` | 上限钳制 (clamp max) | `1, 1, 1` |

完整偏移表、着色器数学、历史参数与候选方案见 [PARAMETERS.md](PARAMETERS.md)。

## 过场动画调色参数（FMV，v3.1 新增，v3.2 更新）

| 源码常量 | 含义 | 值 |
|---|---|---|
| `kFmvStrength` | 强度（0=不改，1=按估计增益完全校正） | `1.0` |
| `kFmvWarmLo` / `kFmvWarmHi` | 暖度 `128 − meanCb` 的生效区间（渐入） | `0.0` / `4.0` |
| `kFmvMaxLogSpread` | RGB 增益对数跨度上限（= ln(1.52/0.81)，与 Grade C 一致） | `0.63` |
| `kFmvDesat` | 去饱和权重（v3.2 起 = `0.10 − kSatBoost`；`0` = 与原片饱和度一致，负值 = 增饱和） | `0.0` |
| `kFmvMinMean` | 暗帧保护（均值下限） | `4.0` |
| `kSatBoost` | 饱和度还原量（实时滤镜与 FMV 共用；`0.10` = 原片饱和度，`0.25` = +15%，`0` = v3.1 的 10% 去饱和） | `0.10` |

- 偏暖帧先白平衡（饱和度不动），RGB 均值保持中性：离线实测红/蓝比例如 `d5130_pdm` 第 12303 帧 1.93→1.03、`d3272_pdm` 第 924 帧 1.21→1.00、`d5120_24d` 第 3000 帧 1.65→1.00（绿色/红色比一并归一到约 0.99–1.00）；`d4030_pdm` 第 896 帧暖度极强、增益被跨度封顶，红/蓝 2.40→1.29。
- 冷色/青绿色调镜头（`d5130_pdm` 中多处）不做白平衡也不改饱和度，原样输出（例如第 902 帧红/蓝 0.618、绿/红 1.408 均不变）。
- 已知局限：FMV 中烘焙进画面的 HUD/字幕/提示色（例如 `d4030_pdm` 的橙色 HUD）属于像素本身，会随整帧一起被拉冷（偏白/偏粉）；非剧情视频不做任何改动。
- 完整偏移、算法公式与离线统计见 [PARAMETERS.md](PARAMETERS.md) 第 4 节。

## 改参数 / 自行构建

改参数只需修改 [src/main.cpp](src/main.cpp) 中 `kSatBoost`（饱和度还原量，默认 `0.10` = 与原片一致；实时滤镜与过场 FMV 共用）、`NeutralizeGrade` 的前三个增益浮点数（游戏内滤镜）或 `kFmv*` 常量（过场 FMV），重新编译并重启游戏即可。

构建需要 Visual Studio 2022 Build Tools（MSVC x64）。在普通 cmd 中运行：

```bat
build.bat
```

输出 `build\MGS4NoYellowFilter.asi`（x64 DLL，静态链接 CRT，依赖 `kernel32.lib d3d11.lib dxgi.lib user32.lib`）。`build.bat` 不会自动复制到游戏目录，需手动复制到 `MGS4\scripts\`。

## 状态说明

- 当前参数为 Grade C，是在上一版（Grade B，用户反馈“画面还是很黄”）之后根据着色器数学离线模拟、在已有截图上对比选定；**尚未在游戏内实机验证**（按要求避免启动游戏测试）。
- 离线模拟下蓝/红比：标题 0.53→1.04，游戏画面 0.37–0.39→0.80–0.83，菜单 0.56→1.12；亮部蓝色通道有约 6–8%（标题/菜单）触顶。
- 滤镜之前的第一章沙漠场景本身偏暖，HUD 为游戏原生黄橙色且绘制在滤镜之后，均不受本插件影响。
- v3.1 新增的过场 FMV 去黄：已在真实 Bink2 解码出的 4K/超宽帧上做了离线验证——五个剧情过场各抽样 20 帧（`d5130_pdm` 另加 1 帧，共 101 帧），SSE2/AVX2/多线程输出与 float64 参考实现逐字节对比误差 ≤ 1 LSB；AVX2 四条带并行处理 4K 帧约 2.2 ms（3840×1088 超宽帧约 1.1 ms）。**同样尚未在游戏内实机验证**（按要求避免启动游戏测试），运行时 hook（帧上传 thunk 内联补丁 + BinkOpen/BinkClose 指针表槽位替换）的正确性依据了对 `mgs4.exe` 与 `bink2w64.dll` 的静态逆向与只读内存核对。
- 另注：过场里的“黄色”是预渲染视频自带的艺术调色（并非游戏运行时滤镜），本插件按用户要求将其中和为中性色；喜欢原版棕褐风格的可用 `kFmvStrength=0` 关闭或降低强度。
- v3.2.1 饱和度还原（`kSatBoost = 0.10`，两条路径 `desat = 0.0` = 原片饱和度）：实时滤镜路径在 `docs/tune_final_compare.png` 的 Grade C 截图上反推滤镜前输入重新调色，HSV 饱和度均值标题 0.216→0.252、游戏画面 0.267/0.257→0.346/0.320、菜单 0.200→0.216（介于 v3.1 与偏艳的 v3.2.0 之间，与滤镜前画面饱和度相同）；过场 FMV 路径在真实解码 4K/超宽帧上与 float64 参考实现误差 ≤ 1 LSB（>1 的字节数为 0），耗时约 2.1 ms（4K）/ 0.65 ms（超宽），冷帧输出与输入逐字节一致。**同样尚未在游戏内实机验证**（按要求避免启动游戏测试）。

## 致谢与参考来源

- https://github.com/cipherxof/MGS4-Debug — 禁用滤镜 hook 点参考
- https://github.com/Gabarsolon/MGS4-Clarity-Fix — 配置/着色器参考
- https://github.com/BevelTipDrip/MGS4-SSAA-AspectRatio-Enabler — AR-014/AR-015 黑边花屏分析与 `ClearView` 清理思路（感谢 BevelTipDrip）
- https://github.com/drbermejor/mgs4Ultra120 — 超宽屏方案参考
- https://helixmod.blogspot.com/2026/09/metal-gear-solid-4-guns-of-patriots.html — geo-11 驱动
- https://wiki.rpcs3.net/index.php?title=MGS4_DisableFilters_Notes — MGS4 滤镜笔记
- https://game.watch.impress.co.jp/docs/20081203/3dmg4.htm — CEDEC 2008 MGS4 3D 讲义（上）
- https://game.watch.impress.co.jp/docs/20081204/3dmg4.htm — CEDEC 2008 MGS4 3D 讲义（下）
- Nexus Mods “MGS4 Clean Modern” (#2)、“The Sun Will Rise” (#15)
