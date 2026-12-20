# 参数与偏移总表

适用版本：Metal Gear Solid 4 Master Collection（Steam appid 2492670）`MGS4\mgs4.exe`，首选基址 `0x140000000`，.text RVA 0x1000（磁盘上加密，运行约 0.6 s 后解密，所有 pattern 以运行时解密字节为准）。

## 1. 调色参数（CB0，`obj+0x310`，28 个 float）

### 1.1 当前生效值（Grade C，`NeutralizeGrade` 写入）

| 索引 | 含义 | 值 |
|---|---|---|
| `cb[0]`, `cb[1]`, `cb[2]` | R/G/B 增益 (gain) | `0.81`, `0.895`, `1.52` |
| `cb[3]` | 去饱和 (desat) | `0.10` |
| `cb[4]` | 对比度 (contrast) | `1.0` |
| `cb[5]` | 亮度 (brightness) | `0.0` |
| `cb[6]`, `cb[7]` | col_filter v1 未使用 | `0.0`, `0.0` |
| `cb[8]`, `cb[9]`, `cb[10]` | 下限钳制 (clamp min, shader `cb0[2]`) | `0.0`, `0.0`, `0.0` |
| `cb[11]` | 未使用 | `0.0` |
| `cb[12]`, `cb[13]`, `cb[14]` | 上限钳制 (clamp max, shader `cb0[3]`) | `1.0`, `1.0`, `1.0` |
| `cb[15]` | 未使用 | `0.0` |

插件不写入、保持游戏原值的槽位：

| 索引 | 含义 |
|---|---|
| `cb[16..19]` | shader `cb0[4]`（col_filter v1 未使用） |
| `cb[20..22]` | 淡化颜色 xyz (fade colour, shader `cb0[5].xyz`) |
| `cb[23]` | 淡化权重 (fade weight, shader `cb0[5].w`) |
| `cb[24]`, `cb[25]` | 暗角 scale / bias (vignette, shader `cb0[6].x/.y`) |

### 1.2 着色器数学（col_filter v1 像素着色器，`mg_setup__dmapack_col_filter__v1__PS`）

```
c     = sample(t0).xyz
luma  = 0.59*c.r + 0.30*c.g + 0.11*c.b
c1    = c + desat * (luma - c)
c2    = c1 * gain - 0.5
c3    = c2 * contrast + (brightness + 0.5)
c4    = max(c3, clampMin)            ; cb0[2]
c5    = min(c4, clampMax)            ; cb0[3]
r     = saturate(|v3.xy| * cb0[6].x + cb0[6].y)
v     = 1 - r^1.4
out   = c5 * v * (1 - cb0[5].w) + cb0[5].xyz * cb0[5].w
```

注意亮度权重 R 偏重 `(0.59, 0.30, 0.11)`，去饱和会把蓝通道往亮度拉、同时压灰绿色，所以本次调参降低了 desat。

### 1.3 游戏原始值（过场/标题采样）

| 参数 | 原始值 |
|---|---|
| gain | `1.0156, 1.0156, 0.9531` |
| desat | `0.58` |
| contrast | `1.207` |
| brightness | `0.02` |
| clamp min | `0, 0.0157, 0.0118` |
| clamp max | `1, 1, 0.7725` |

### 1.4 参数历史与候选

| 版本 | gain (R,G,B) | desat | contrast | brightness | clamp min | clamp max | 说明 |
|---|---|---|---|---|---|---|---|
| Grade B（旧） | 0.88, 0.94, 1.15 | 0.25 | 1.0 | 0.0 | 0,0,0 | 1,1,1 | 用户反馈“画面还是很黄” |
| 候选 F | 0.82, 0.90, 1.45 | 0.10 | 1.0 | 0.0 | 0,0,0 | 1,1,1 | 比 C 略保守 |
| **Grade C（当前）** | **0.81, 0.895, 1.52** | **0.10** | **1.0** | **0.0** | **0,0,0** | **1,1,1** | F 与 G 的中点 |
| 候选 G | 0.80, 0.89, 1.60 | 0.10 | 1.0 | 0.0 | 0,0,0 | 1,1,1 | 更冷，标题植被开始偏蓝紫 |
| 候选 H/I/K | 见 tools/tune_grade.py 旧列表 | — | — | — | — | — | 过冷，暗部岩石发紫，弃用 |

### 1.5 离线模拟统计（游戏区域 rows 60..1140；蓝/红比 B/R、饱和度）

| 画面 | 滤镜前 (B/R) | Grade B | 候选 F | **Grade C** | 候选 G |
|---|---|---|---|---|---|
| 标题 `ab_title_e_neutral.png` | 0.528 | 0.835 | 0.986 | **1.038** | 1.096 |
| 游戏 1 `steam_07.png`（反推滤镜前） | 0.370 | 0.672 | 0.754 | **0.799** | 0.851 |
| 游戏 2 `verify_20.png`（反推滤镜前） | 0.387 | 0.692 | 0.783 | **0.831** | 0.886 |
| 菜单 `steam_02.png`（反推滤镜前） | 0.561 | 0.870 | 1.058 | **1.115** | 1.180 |

饱和度均值（同表顺序）：标题 前 0.294 / B 0.141 / C 0.125；游戏1 前 0.389 / B 0.186 / C 0.143；游戏2 前 0.338 / B 0.161 / C 0.128；菜单 前 0.221 / B 0.092 / C 0.097。
任一通道 ≥0.995 的像素占比（clipAny）：标题 B 2.5% → C 7.7%；菜单 B 0% → C 5.7%；游戏1/2 均 ≤0.7%（主要是亮部蓝色通道触顶）。

## 2. 滤镜对象与着色器偏移

| 名称 | 偏移 / RVA | 说明 |
|---|---|---|
| 滤镜对象全局指针 | `mgs4.exe+0x23842b98` | 全局变量保存 filter obj1 指针（obj2 相关：`0x23842b90` mgr、`0x23842ba0` preset mgr、`0x23842ba8` preset obj） |
| 滤镜对象构造函数 | RVA `0x7a43e0` | |
| 每帧更新函数（被 hook） | RVA `0x7a2e90` | `HookUpdate` 调用原函数后改写 CB0、强制着色器 |
| 消息处理 | RVA `0x7a5010` | |
| 工厂：neutral / params / script | RVA `0x7a4d60` / `0x7a4ed0` / `0x7a4e40` | `MGS4-Debug` 的 `InstallDisableFilter` 在 `0x7a4e40` 处 NOP 掉滤镜 |
| 滤镜对象 +0x2e8 | `kOffsetColorShader` | `dmapack_col_filter`（PS id 0x6FACD2）着色器指针 |
| 滤镜对象 +0x2f0 | `kOffsetNoiseShader` | `noise_filter`（PS id 0xBAD9C3）着色器指针；定义但插件未直接使用 |
| 滤镜对象 +0x3e8 | `kOffsetActiveShader` | 当前激活着色器指针；强制等于 `+0x2e8` |
| 滤镜对象 +0x310 | CB0 staging | 28 个 float（见第 1 节） |
| `kUpdateRva` | `0x7a2e90` | 更新函数入口，18 字节内联 detour |
| `kExpectedCode`（18 字节） | `48 8b c4 55 48 81 ec 30 01 00 00 83 b9 54 04 00 00 00` | `mov rax,rsp; push rbp; sub rsp,0x130; cmp dword ptr [rcx+0x454],0`，无 RIP 相对寻址，可原样搬到 trampoline |

### 2.1 col_filter detour 细节

- 入口前 18 字节被 `FF 25 00 00 00 00` + 8 字节绝对地址 `HookUpdate` 覆盖，其余补齐 `0x90`。
- Trampoline = 原 18 字节 + `FF 25 00 00 00 00` + 8 字节 `target+18`。
- 运行时在 `InstallThread` 中轮询等待 `.text` 解密：最多 2400 × 50 ms 匹配 `kExpectedCode`；等待 `mgs4.exe` 模块最多 1200 × 50 ms。

## 3. Present 调用点与黑边清理

| 名称 | 值 | 说明 |
|---|---|---|
| `kPresentCallRva` | `0x562fd2` | 引擎 Present 调用点 |
| `kPresentResumeRva` | `0x562ff0` | detour 完成后跳回的地址 |
| `kExpectedPresentSite`（12 字节） | `ff 50 40 8b d8 44 88 af e0 01 00 00` | `call qword ptr [rax+0x40]; mov ebx,eax; mov byte ptr [rdi+0x1e0],r13b`；随后原代码 `jmp short +0x10` 到 `0x562ff0` |
| 补丁（12 字节） | `48 b8 <stub imm64> ff e0` | `mov rax, imm64(stub); jmp rax` |
| Present vtable 槽位 | slot 8 | `PresentSiteHook` 先清理黑边，再调用 `(*vtable)[8]`（当前安装的 Present，兼容 Steam 覆盖层） |
| Stub 机器码 | `sub rsp,0x20; mov rax,&PresentSiteHook; call rax; add rsp,0x20; mov ebx,eax; mov byte ptr [rdi+0x1e0],r13b; mov rax,base+0x562ff0; jmp rax` | 保持入口 16 字节栈对齐 |

### 3.1 黑边矩形计算（`ClearLetterboxMargins`）

- 后缓冲尺寸 `w × h`（由 `IDXGISwapChain::GetBuffer(0)` 的 `D3D11_TEXTURE2D_DESC` 取得）。
- `diff = w*9 - h*16`：
  - `diff < 0`（比 16:9 更高，如 1920x1200）：`band = w*9/16`，`top = (h-band)/2`，`bottom = top+band`；若 `top>0` 清 `{0,0,w,top}`，若 `bottom<h` 清 `{0,bottom,w,h}`。
  - `diff > 0`（比 16:9 更宽）：`band = h*16/9`，`left = (w-band)/2`，`right = left+band`；清左右条带。
- 1920x1200 实测：条带 y=60..1139，清 y=0..59 与 y=1140..1199，颜色 `{0,0,0,1}`。
- 使用 `ID3D11DeviceContext1::ClearView(rtv, black, rects, rectCount)`（`ClearRenderTargetView` 不支持矩形）。每帧 GetBuffer/CreateRenderTargetView/ClearView/Release，不持有后缓冲引用。
- 日志参数：`"letterbox margins cleared: backbuffer %ldx%ld"`、`"hook installed at mgs4.exe+0x7a2e90"`、`"Present call site hook installed at mgs4.exe+0x562fd2"`、`"noise_filter bypassed: active shader forced to col_filter"`；日志文件 `MGS4NoYellowFilter.log`，位于 ASI 同目录。

### 3.2 为什么不用 swapchain vtable hook（v2 崩溃教训）

v2 通过临时隐藏 swapchain 拿到 DXGI vtable 并直接打补丁 slot 8（Present）/ slot 22（Present1）。Steam 覆盖层的 `SteamPresentHook` 与我们的 hook 形成递归，启动即栈溢出（“游戏进不去”）。v3 改 hook 引擎自身的 Present 调用点，完全不碰 DXGI vtable，直连与 Steam 覆盖层模式均正常。

## 4. 构建参数

- `cl /nologo /O2 /MT /W4 /c src\main.cpp /Fo:build\main.obj`
- `link /nologo /DLL /OUT:build\MGS4NoYellowFilter.asi build\main.obj kernel32.lib d3d11.lib dxgi.lib user32.lib`
- 编译器：MSVC 2022 Build Tools x64（`vcvars64.bat`）。
- 部署：`MGS4\scripts\MGS4NoYellowFilter.asi`（Ultimate ASI Loader 由 `winmm.dll` 提供）。
