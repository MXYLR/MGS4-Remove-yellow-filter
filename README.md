# MGS4NoYellowFilter

Metal Gear Solid 4: Guns of the Patriots — Master Collection (PC, Steam appid 2492670) 的 ASI 插件，用于移除游戏后处理滤镜施加的黄色调色，并清除 16:10 等非 16:9 显示器上下（或左右）黑边区域的残留花屏。

- 源码：[src/main.cpp](src/main.cpp)
- 全部参数与偏移：[PARAMETERS.md](PARAMETERS.md)
- 预编译插件：[build/MGS4NoYellowFilter.asi](build/MGS4NoYellowFilter.asi)
- 离线调色模拟工具：[tools/tune_grade.py](tools/tune_grade.py)
- 调色前后对比预览：[docs/tune_final_compare.png](docs/tune_final_compare.png)

## 功能

1. **调色替换（col_filter）**
   MGS4 的全屏滤镜有两个像素着色器变体：`dmapack_col_filter` 和 `noise_filter`（后者叠加一层不受 CB0 控制的 2D LUT，标题/演示路径会选中它，即使 CB0 中性也会留下黄绿色偏色）。插件在滤镜对象每帧更新函数（`mgs4.exe+0x7a2e90`）返回后：

   - 把常量缓冲区 CB0（`obj+0x310`）的调色参数改写为一组降红、提蓝的中性冷却参数（见下）；
   - 把当前激活着色器指针（`obj+0x3e8`）强制指向 `col_filter`（`obj+0x2e8`），绕过 `noise_filter` LUT；
   - CB0 中淡化颜色/权重（`cb[20..23]`）、暗角（`cb[24..25]`）保持游戏原值不动，因此剧情淡入淡出、暗角、HUD 等仍正常工作。

2. **黑边清理（ClearView）**
   引擎把 16:9 画面绘制到与显示比例匹配的后缓冲中央条带（例如 1920x1200 上的 y=60..1139），却从不清理条带外的行，导致上下出现陈旧内容花屏。插件在引擎自身的 Present 调用点（`mgs4.exe+0x562fd2`）做内联 detour，在 Present 之前用 `ID3D11DeviceContext1::ClearView` 把条带外区域清成黑色。**故意不修改 DXGI swapchain vtable**——那样会和 Steam 覆盖层的 Present hook 递归，启动即栈溢出。

## 当前调色参数（Grade C）

| CB0 槽位 | 含义 | 值 |
|---|---|---|
| `cb[0..3]` | R/G/B 增益, 去饱和 | `0.81, 0.895, 1.52, 0.10` |
| `cb[4..7]` | 对比度, 亮度 | `1.0, 0.0` |
| `cb[8..11]` | 下限钳制 (clamp min) | `0, 0, 0` |
| `cb[12..15]` | 上限钳制 (clamp max) | `1, 1, 1` |

改参数只需修改 [src/main.cpp](src/main.cpp) 中 `NeutralizeGrade` 的前四个浮点数，重新编译并重启游戏即可。历史参数与候选方案见 [PARAMETERS.md](PARAMETERS.md)。

## 安装

1. 将 `build/MGS4NoYellowFilter.asi` 复制到游戏目录下的 `MGS4\scripts\`（游戏的 `MGS4\winmm.dll` 是 Ultimate ASI Loader，会加载 `scripts\*.asi`）。
2. 完全退出并从 Steam 重新启动游戏。插件加载后会在同目录写入 `MGS4NoYellowFilter.log`，正常应包含：

   ```
   hook installed at mgs4.exe+0x7a2e90
   Present call site hook installed at mgs4.exe+0x562fd2
   letterbox margins cleared: backbuffer 1920x1200
   noise_filter bypassed: active shader forced to col_filter
   ```

## 构建

需要 Visual Studio 2022 Build Tools（MSVC x64）。在普通 cmd 中运行：

```bat
build.bat
```

输出 `build\MGS4NoYellowFilter.asi`（x64 DLL，静态链接 CRT，依赖 `kernel32.lib d3d11.lib dxgi.lib user32.lib`）。`build.bat` 不会自动复制到游戏目录。

## 状态说明

- 当前参数为 Grade C，是在上一版（Grade B，用户反馈“画面还是很黄”）之后根据着色器数学离线模拟、在已有截图上对比选定；**尚未在游戏内实机验证**（按要求避免启动游戏测试）。
- 离线模拟下蓝/红比：标题 0.53→1.04，游戏画面 0.37–0.39→0.80–0.83，菜单 0.56→1.12；亮部蓝色通道有约 6–8%（标题/菜单）触顶。
- 滤镜之前的第一章沙漠场景本身偏暖，HUD 为游戏原生黄橙色且绘制在滤镜之后，均不受本插件影响。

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
