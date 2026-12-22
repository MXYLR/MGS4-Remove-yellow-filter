# 参数与偏移总表

适用版本：Metal Gear Solid 4 Master Collection（Steam appid 2492670）`MGS4\mgs4.exe`，首选基址 `0x140000000`，.text RVA 0x1000（磁盘上加密，运行约 0.6 s 后解密，所有 pattern 以运行时解密字节为准）。

## 1. 调色参数（CB0，`obj+0x310`，28 个 float）

### 1.1 当前生效值（Grade C + v3.2.1 饱和度还原，`NeutralizeGrade` 写入）

| 索引 | 含义 | 值 |
|---|---|---|
| `cb[0]`, `cb[1]`, `cb[2]` | R/G/B 增益 (gain) | `0.81`, `0.895`, `1.52` |
| `cb[3]` | 去饱和 (desat) | `0.00`（= `0.10 - kSatBoost`，`kSatBoost = 0.10`；饱和度 = 滤镜前原片） |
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

注意亮度权重 R 偏重 `(0.59, 0.30, 0.11)`，去饱和会把蓝通道往亮度拉、同时压灰绿色，所以本次调参降低了 desat。v3.2 起 `desat = 0.10 - kSatBoost` 由共用常量控制：**v3.2.1 取 `kSatBoost = 0.10` → `desat = 0.0`**，`c1 = c`，即不再改变饱和度（与滤镜前原画面一致，观感自然）；`desat` 为负时 `c1 = c + desat*(luma - c) = (1 - desat)*c - desat*luma` 会把色度绕亮度放大（v3.2.0 的 `-0.15` 即 ×1.15，用户反馈偏艳，已弃用）；权重和为 1，灰色（r=g=b）始终不变。该步骤在 `c2 = c1*gain - 0.5` 之前执行，因此 `desat` 为负时会略微放大 R/B 增益差（偏暖/偏冷内容更明显），`desat = 0` 时无此效应。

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
| **Grade C（v3.1）** | **0.81, 0.895, 1.52** | **0.10** | **1.0** | **0.0** | **0,0,0** | **1,1,1** | F 与 G 的中点 |
| 候选 G | 0.80, 0.89, 1.60 | 0.10 | 1.0 | 0.0 | 0,0,0 | 1,1,1 | 更冷，标题植被开始偏蓝紫 |
| 候选 H/I/K | 见 tools/tune_grade.py 旧列表 | — | — | — | — | — | 过冷，暗部岩石发紫，弃用 |
| **Grade C + 饱和度增强（v3.2.0，已弃用）** | **0.81, 0.895, 1.52** | **-0.15** | **1.0** | **0.0** | **0,0,0** | **1,1,1** | `kSatBoost = 0.25`，色度 ×1.15；用户反馈偏艳 |
| **Grade C + 饱和度还原（v3.2.1，当前）** | **0.81, 0.895, 1.52** | **0.00** | **1.0** | **0.0** | **0,0,0** | **1,1,1** | `desat = 0.10 - kSatBoost`，`kSatBoost = 0.10` = 原片饱和度（自然观感）；另见 1.6 |

### 1.6 v3.2 饱和度调整（实时滤镜路径离线统计；v3.2.1 当前 `kSatBoost = 0.10`，`desat = 0.00`）

源：`mgs4_tex_work\nyf_work\sat_test.py` 在 `docs/tune_final_compare.png` 的 Grade C 截图（右列）上用 `inv_grade` 反推滤镜前输入，再按候选 `desat = 0.10 - kSatBoost` 重新调色并与原 Grade C 对比（boost 0 = v3.1；boost 0.10 即 `desat = 0`，输出色度与滤镜前输入完全相同）。

| 画面 | boost | R/B | G/R | 饱和度 max−min | HSV S | clipAny |
|---|---|---|---|---|---|---|
| 标题 | 0（v3.1） | 0.961 | 1.127 | 0.120 | 0.216 | — |
| 标题 | **0.10（v3.2.1 当前）** | 1.050 | 1.129 | 0.136 | 0.252 | 0% |
| 标题 | 0.15 | 1.101 | 1.130 | 0.147 | 0.274 | 0% |
| 标题 | 0.25（v3.2.0） | 1.217 | 1.132 | 0.173 | 0.325 | 0% |
| 游戏 1 | 0（v3.1） | 1.263 | 0.962 | 0.141 | 0.267 | — |
| 游戏 1 | **0.10（v3.2.1 当前）** | 1.460 | 0.948 | 0.184 | 0.346 | 0% |
| 游戏 1 | 0.15 | 1.578 | 0.941 | 0.207 | 0.387 | 0% |
| 游戏 1 | 0.25（v3.2.0） | 1.864 | 0.928 | 0.252 | 0.471 | 0% |
| 游戏 2 | 0（v3.1） | 1.215 | 0.981 | 0.127 | 0.257 | — |
| 游戏 2 | **0.10（v3.2.1 当前）** | 1.392 | 0.969 | 0.162 | 0.320 | 0% |
| 游戏 2 | 0.15 | 1.495 | 0.962 | 0.180 | 0.353 | 0% |
| 游戏 2 | 0.25（v3.2.0） | 1.737 | 0.950 | 0.217 | 0.423 | 0% |
| 菜单 | 0（v3.1） | 0.902 | 1.119 | 0.095 | 0.200 | — |
| 菜单 | **0.10（v3.2.1 当前）** | 0.974 | 1.120 | 0.100 | 0.216 | 0% |
| 菜单 | 0.15 | 1.014 | 1.120 | 0.105 | 0.229 | 0% |
| 菜单 | 0.25（v3.2.0） | 1.103 | 1.122 | 0.119 | 0.262 | 0% |

- 选择依据：v3.2.0 的 0.25（色度 ×1.15）用户反馈“饱和度不够真实”；0.10 使 `desat = 0`，实时滤镜路径的输出饱和度与滤镜前原画面严格一致（HSV S 相对 v3.1 的 10% 去饱和仍提升约 17–30%，但不再放大原片本身的色彩），为当前选定值。0.15（×1.05）保留为略鲜艳的备选，0.40 明显过饱和（霓虹感）已弃用。
- 注意：`sat_test.py` 的截图来自原始 CB0（蓝色在 0.7725 处被截断）反推，反推本身不精确（尤其游戏画面/用户截图仍显偏黄），故 R/B 绝对值仅供参考；HSV S 的相对增幅是主要依据。真实 HUD 绘制在滤镜之后，不受本插件影响（预览图中的 HUD 变色是离线模拟把 HUD 也一起调色所致）。
- 预览图：`mgs4_tex_work\nyf_work\tmp\sat_sheet_game.png`（行 = boost 0 / 0.10 / 0.15 / 0.25，列 = 标题 / 游戏1 / 游戏2 / 菜单）、`tmp\sat_sheet_usershot.png`（用户截图，工作区文件，未入仓库）。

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

## 4. 过场 FMV 调色（v3.1 新增，v3.2 起饱和度与原片一致）

剧情过场动画是预渲染的 4K Bink2 视频（`.bk2`），暖黄/棕褐色调烘焙在像素中，不经过 `col_filter`。插件在 Bink 帧上传前对 Y/Cr/Cb 平面做逐帧自适应白平衡；v3.2 起再应用共用的饱和度设置 `kFmvDesat = 0.10 - kSatBoost`（v3.2.1 的 `kSatBoost = 0.10` → `kFmvDesat = 0.0`，即取消 Grade C 的 10% 去饱和，饱和度与滤镜前原片一致；v3.2.0 的 `-0.15` 偏艳已弃用）。

### 4.1 文件清单与白名单

| 文件（`MGS4\ww\BK2\BK2\`） | 大小 | 帧数 | 帧缓冲 Y / UV | 是否处理 |
|---|---|---|---|---|
| `d3272_pdm.bk2` | 2.16 GB | 46240 | 3840x2160 / 1920x1080 | 是 |
| `d3274_pdm.bk2` | 810 MB | 21174 | 3840x2160 / 1920x1080 | 是 |
| `d4030_pdm.bk2` | 174 MB | 5226 | 3840x2160 / 1920x1080 | 是 |
| `d5120_24d.bk2` | 287 MB | 11485 | 3840x1088 / 1920x544（画面 3840x1080） | 是 |
| `d5130_pdm.bk2` | 2.63 GB | 45130 | 3840x2160 / 1920x1080 | 是 |
| `MGS4\common\BK2\BK2\`：`L1_CM_Mantis` … `L5_CM_Ocelot`（广告）、`d2010_mv`、`d3010_mv`、`d4010_mv`、`logan_Video1`；`MGS4\ww\BK2\BK2\`：`d1060_mv`、`d6017_mv`、`d6070_mv`、`d6080_mv` | — | — | — | 否（`IsStoryMovie` 规则不匹配） |

`IsStoryMovie(小写文件名)`：长度 6..79、以 `d` + 数字开头、以 `.bk2` 结尾、且不以 `_mv.bk2` 结尾。离线抽样非剧情视频确认无需处理：`L2_CM_Octpus` 为品红色调广告（R/B 1.05–1.56，G/R 0.36–0.78），`d2010_mv` 中性偏绿（R/B 0.74–1.27，G/R 1.07–1.99），`logan_Video1` 色彩多变（青色/混合），`d3010_mv`/`d4010_mv`/`d1060_mv`/`d6017_mv`/`d6070_mv` 为中性偏绿（R/B 0.95–1.04，G/R 1.10–1.18），均无黄色偏色。

### 4.2 Hook 点与偏移

| 名称 | 值 | 说明 |
|---|---|---|
| `kBinkOpenSlotRva` | `0x10a5120` | 引擎 `.rdata` 函数指针表槽位，启动时解析为 `bink2w64.dll!BinkOpen`（dll+0x6c00）；dump 中全 `.rdata` 仅此一处 |
| `kBinkCloseSlotRva` | `0x10a50e8` | 同上，`bink2w64.dll!BinkClose`（dll+0x76a0）；仅此一处 |
| `kFrameThunkRva` | `0x2d4a70` | 每帧平面上传 thunk（23 字节，运行时解密） |
| `kUploadFuncRva` | `0x2d67d0` | 上传函数；thunk 的 `jmp` 目标；对三个平面调用 `0x2d7470` 后绑定 D3D 纹理 |
| `kPlayerGlobalRva` | `0x1c3b700` | 全局变量：Bink 播放器结构体指针（上传时传入 RCX） |
| `kUploadArgGlobalRva` | `0x1c3b710` | 全局变量：上传参数指针（上传时传入 RDX） |
| 帧泵 | `0x2d5e30`（由 `0x7f790` 调用） | 每帧调用 `BinkDoFrame` 后，在 `0x7f7c5` 调用 thunk，ECX=槽位字（`movzx r8d,cx`） |
| `kExpectedFrameThunk`（23 字节） | `48 8b 15 99 6c 96 01 44 0f b7 c1 48 8b 0d 7e 6c 96 01 e9 49 1d 00 00` | `mov rdx,[rip+0x1966c99]`(=0x1c3b710)；`movzx r8d,cx`；`mov rcx,[rip+0x1966c7e]`(=0x1c3b700)；`jmp 0x2d67d0` |
| thunk 补丁（12 字节） | `48 b8 <imm64 = &HookFrameUpload> ff e0` + 2×`nop` | `HookFrameUpload` 自行读取两个全局、调用 `GradePlayerFrame`，再调用 `upload(player, arg, slotWord & 0xFFFF)` 并返回其结果 |
| BinkOpen/Close 补丁 | `InterlockedExchangePointer(slot, &HookBinkOpen/HookBinkClose)` | 先保存原函数指针；`HookBinkOpen` 调原函数后按文件名记录句柄→是否处理的表（8 项，重复句柄复用槽位，满时覆盖第 0 项）；`HookBinkClose` 先清表再调原函数 |

播放器结构体（`*[mgs4.exe+0x1c3b700]`）：

| 偏移 | 含义 |
|---|---|
| `+0x48` | `HBINK` 句柄（用于在表中查找） |
| `+0x54` / `+0x58` | Y 平面宽 / 高（YW / YH） |
| `+0x5c` / `+0x60` | UV 平面宽 / 高（UVW / UVH） |
| `+0x64` | 当前帧缓冲索引（0..7） |
| `+0x68` | 帧记录数组，步长 `0x50`：slot0 = Y（ptr +0x00，pitch +0x0c）、slot1 = Cr（+0x10 / +0x1c）、slot2 = Cb（+0x20 / +0x2c）、slot3/4 为空 |

处理前校验：三个指针非空、各维度 1..8192、`pitch ≥ 宽`、`UVW*2 ≤ YW` 且 `UVH*2 ≤ YH`，否则跳过该帧。

### 4.3 平面格式与算法

- Bink 输出为 full-range BT.601 8-bit 4:2:0，色度中性值 128；slot1 = Cr，slot2 = Cb。
- 转换矩阵 `M = [[1,1.402,0],[1,-0.714136,-0.344136],[1,0,1.772]]`，`c0 = M·[0,-128,-128]`，`rgb = M·[Y,Cr,Cb] + c0`。
- 每帧从三个平面的均值 `meanY, meanCr, meanCb`（`SumBytes` 用 SSE2 `psadbw` 逐行累加）：

```
warm   = 128 - meanCb
gate   = clamp((warm - kFmvWarmLo) / (kFmvWarmHi - kFmvWarmLo), 0, 1)
g2     = (1, 1, 1)                                                  ; gate <= 0：不做白平衡，仅做饱和度增强
若 gate > 0:
  [meanR, meanG, meanB] = M·[meanY, meanCr, meanCb] + c0
  g_i    = clamp(meanY / max(mean_i, kFmvMinMean), 0.2, 5.0)        ; i = R,G,B
  l_i    = ln(g_i);  lm = 0.299*l_R + 0.587*l_G + 0.114*l_B
  spread = max(l) - min(l);  scale = min(1, kFmvMaxLogSpread / spread)
  t      = kFmvStrength * gate * scale
  g2_i   = exp(lm + t*(l_i - lm))
M1     = (1 - kFmvDesat)·I + kFmvDesat·1·wᵀ,  w = (0.59, 0.30, 0.11)
A      = M1 · diag(g2)                                              ; 先白平衡（均值归中性），再按 kFmvDesat 调整饱和度
T      = M⁻¹·A·M
o      = M⁻¹·(A·c0 - c0)
[Y,Cr,Cb]' = T·[Y,Cr,Cb] + o   （0..255 饱和取整）
```

与 Grade C 同族的“灰度世界”白平衡：保持亮度（`g2` 几何加权均值锚定在 `lm`），只校暖色（gate），跨度封顶为 Grade C 的增益比 `ln(1.52/0.81) ≈ 0.629`。矩阵顺序为 `A = M1·diag(g2)`（白平衡先、饱和度后）：`kFmvDesat` 为负值时，若先增饱和再乘增益（v3.2 初版 `diag(g2)·M1`），增益向量会重新进入负 desat 项，使已校暖的帧又变暖（f12303 R/B 1.174、f924 1.034、f3000 1.099）；交换顺序后 `M1` 只作用于已白平衡的中性色度（暖帧均值保持中性，见 4.6）。**v3.2.1 当前 `kFmvDesat = 0.0` → `M1 = I`、`A = diag(g2)`**：暖帧只做白平衡，饱和度不动；`gate <= 0` 的冷/青绿帧 `g2 = (1,1,1)`，`A = I`，`T = I`、`o = 0`，输出与输入逐字节相同（原样输出）。`ComputeGradeParams` 对所有帧返回 true（首个实际调色帧照常写 `FMV grade active` 日志）；v3.2.0（`kFmvDesat = -0.15`）时冷帧 `A` 退化为纯饱和度矩阵（f902：`T[0] = [1, -0.09194, -0.01375]`，`o = 13.5287`，`T[1,1] = T[2,2] = 1.15`）。

| 源码常量 | 默认值 |
|---|---|
| `kFmvStrength` | `1.0` |
| `kFmvWarmLo` | `0.0` |
| `kFmvWarmHi` | `4.0` |
| `kFmvMaxLogSpread` | `0.63` |
| `kFmvDesat` | `0.10 - kSatBoost = 0.0`（v3.2.1） |
| `kFmvMinMean` | `4.0` |
| `kSatBoost` | `0.10`（实时滤镜 `cb[3] = 0.10 - kSatBoost` 与 `kFmvDesat` 共用：`0.10` = 原片饱和度，`0.15` = ×1.05，`0.25` = ×1.15，`0` = v3.1 的 10% 去饱和） |

实现细节（`GradePlanes`）：

- 原地变换需同时读原始 Y 与原始 Cr/Cb：色度新值写入两块 `VirtualAlloc` 暂存平面（`EnsureScratch`，按 `(uw+15)&~15` 行跨度、按 1 MB 向上取整，只增不减），Y 循环直接读原始 Cr/Cb 行；最后把暂存色度按行 `memcpy` 回原平面。色度行的 Y 项取对应 2×2 原 Y 块均值（`pavgb` + 偶奇字节平均）；Y 行的色度用最近邻复制（`punpcklbw` 字节自复制解包），与 `bink_ycbcr` 着色器一致。
- AVX2 版本每次处理 16 个色度像素 / 16 个亮度像素（`GradeStripeAvx2`）；运行时分发：`CPUID` 检查 AVX2（leaf 7 EBX bit5）+ `OSXSAVE`/`AVX`（leaf 1 ECX bit27/28）+ `_xgetbv(0) & 6 == 6`；否则回退单线程 SSE2（`GradePlanesSse2`）。
- 多线程：`EnsureGradeThreads` 按逻辑 CPU 数选条带数（≥8 → 4，≥4 → 3，≥2 → 2，否则 1），工作线程自旋等待各自事件；主线程执行条带 0 并等待其余完成。各条带只读写自己的行范围（色度行 `[cyBegin, cyEnd)`，Y 行 `[2·cyBegin, 2·cyEnd)`，末条带延伸到 `yh`），无跨条带依赖。线程池只初始化一次，游戏退出时随进程结束（无 DllMain detach 清理）。
- 每部影片只在首次实际调色时写一行日志：`"FMV grade active: %s %lux%lu (mean Y=%.1f Cr=%.1f Cb=%.1f)"`；打开/关闭日志：`"FMV open: %s (flags 0x%x) -> graded|untouched"`；安装日志：`"FMV frame thunk hook installed at mgs4.exe+0x2d4a70"`、`"FMV BinkOpen/BinkClose pointer hooks installed"`；失败日志：`"FMV frame thunk bytes mismatch at mgs4.exe+0x2d4a70; hook not installed"`、`"FMV frame thunk hook failed"`、`"FMV BinkOpen/BinkClose pointer hooks not installed: bink2w64 slots not found"`、`"FMV grade: scratch allocation failed; frame left untouched"`。指针槽位轮询最多 18000×100 ms（约 30 分钟）。`g_gradeJob` 为全局单缓冲（只有渲染线程调用 `GradePlayerFrame`）。

### 4.4 性能与精度（离线，本机 32 逻辑 CPU）

| 实现 | `d3272_pdm` 第 924 帧（3840x2160 Y + 1920x1080 UV） | `d5120_24d` 第 3000 帧（3840x1088 / 1920x544） |
|---|---|---|
| SSE2 单线程 | 7.94 ms | 5.375 ms |
| AVX2 单线程 | 6.23 ms | 2.86 ms |
| AVX2 + 4 条带线程池 | 2.198 ms | 1.142 ms |

精度：用 `grade_verify.py` 从真实 `.bk2` 解码取帧，与 numpy float64 参考实现对比，SSE2/AVX2/多线程输出一致：平均绝对误差 0–0.017 LSB，最大 1 LSB，偏差 >1 的字节数为 0。`SumBytes` 单线程未单独计时（12.4 MB 约 0.3 ms）。

### 4.5 离线抽样统计（真实解码帧，v3.1 参数 desat = 0.10 的测量）

| 影片/帧 | meanCb → warm（gate） | 校正前 R/B, G/R | 校正后 R/B, G/R |
|---|---|---|---|
| `d3272_pdm` f924 | —（gate 1.0） | RGB (50.0, 51.0, 41.4)，1.206, 1.020 | (49.7, 49.4, 50.6)，0.982, 0.995 |
| `d5120_24d` f3000 | —（gate 1.0） | (42.1, 38.0, 25.5)，1.651, 0.903 | (37.4, 37.8, 39.7)，0.942, 1.010 |
| `d5130_pdm` f12303 | warm 10.97（1.0） | 1.97 | 0.96 |
| `d5130_pdm` f14584 | warm 6.46（1.0） | 1.47 | 0.96 |
| `d5130_pdm` f16864 | warm 8.39（1.0），g=(0.782, 1.113, 1.265) | 1.62, 0.70 | 0.95, 1.04 |
| `d5130_pdm` f21424 | warm 13.22（1.0） | 1.38 | 0.96 |
| `d5130_pdm` f22565 | warm 7.22（1.0），g=(0.988, 0.955, 1.372) | 1.39 | 0.96 |
| `d5130_pdm` f902 / f3182 / f5463 / f10023 / f23705 / f25985 / f30545 / f37386 | warm −5.12 … −0.28（gate 0） | 冷/青绿镜头 | 不变 |
| `d3274_pdm` 20 帧 | warm 2.89–9.11（gate 0.72–1.00） | — | R/B 0.93–1.05，G/R 0.99–1.02 |
| `d4030_pdm` 20 帧 | warm 2.59–7.63（gate 0.65–1.00） | f896 原始增益 (0.781, 1.051, 1.949) 被 0.63 跨度封顶 | R/B 0.93–1.18 |
| `d5120_24d` 20 帧 | 强暖帧 gate 1.0；偏绿/冷帧 gate 0.12–0.53 | 偏绿帧 G/R 1.2–1.38 | R/B 0.93–1.08；G/R 1.10–1.22 |

已知副作用：FMV 中烘焙进画面的 HUD/提示色（`d4030_pdm` 的橙色 HUD）会被一起拉冷（偏白/偏粉）；偏暖但幅度小的帧（warm 1–2）只做部分校正。抽样对比图见 `mgs4_tex_work\nyf_work\tmp\bk2_shots\adapt_*.png`（工作区文件，未入仓库）。

### 4.6 v3.2.1 饱和度还原后的离线统计（真实解码帧，`kFmvDesat = 0.0`，`A = diag(g2)`）

`grade_verify.py`（更新后的 float64 参考）在解码出的 4K/超宽帧上实测，AVX2 + 4 条带线程：

| 影片/帧 | 耗时 | 误差 (Y / Cr / Cb 平均绝对, 最大 LSB；>1 字节数) | 调色后 RGB 均值 | R/B（前→后） | G/R（前→后） |
|---|---|---|---|---|---|
| `d5130_pdm` f12303（暖） | 2.108 ms | 0 / 0；0.0186 / 1，0.0655 / 1；0 | (45.7, 45.4, 44.4) | 1.928 → 1.028 | 0.886 → 0.995 |
| `d3272_pdm` f924（暖） | 1.404 ms | 0 / 1；0.0007 / 1，0.0164 / 1；0 | (49.8, 49.5, 49.6) | 1.206 → 1.004 | 1.021 → 0.995 |
| `d5120_24d` f3000（暖，超宽） | 0.651 ms | 0 / 0；0.0124 / 1，0.0401 / 1；0 | (37.8, 37.8, 37.8) | 1.651 → 1.000 | 0.903 → 1.000 |
| `d5130_pdm` f902（冷，未改动） | 2.200 ms | 0 / 0；0 / 0，0 / 0；0 | (32.4, 45.7, 52.5) | 0.618 → 0.618 | 1.408 → 1.408 |
| `d4030_pdm` f896（极暖，增益跨度封顶） | 2.217 ms | 0 / 1；0.0194 / 1，0.0384 / 1；0 | (27.7, 25.1, 21.5) | 2.400 → 1.289 | 0.718 → 0.908 |

- 暖帧只做白平衡，饱和度不动（`kFmvDesat = 0`），RGB 均值保持中性（R/B 1.00–1.03，G/R 0.99–1.00）；冷帧 `T = I`、`o = 0`，输出与输入逐字节相同（耗时仍为 ~2.2 ms/4K 帧，因为仍走同一线程池内核）。
- `d4030_pdm` f896 本身是极端偏暖帧（白平衡增益被 0.63 跨度封顶），R/B 从 2.400 降到 1.289（v3.2.0 为 1.339，v3.1 为 1.18，v3.1 有 10% 去饱和）。
- 误差与耗时口径同 4.4；所有帧平均绝对误差 ≤ 0.066 LSB、最大 1 LSB、偏差 >1 的字节数为 0（含 Y 平面 `d4030_pdm` f896 与 `d3272_pdm` f924 的最大 1 LSB，来自 `pavgb` 2×2 均值近似与整数取整）。
- 历史对照（v3.2.0，`kFmvDesat = -0.15`）：f12303 R/B 1.032、f924 1.003、f3000 1.000、f902 0.618→0.578（×1.15）、f896 1.339。

## 5. 构建参数

- `cl /nologo /O2 /MT /W4 /c src\main.cpp /Fo:build\main.obj`
- `link /nologo /DLL /OUT:build\MGS4NoYellowFilter.asi build\main.obj kernel32.lib d3d11.lib dxgi.lib user32.lib`
- 编译器：MSVC 2022 Build Tools x64（`vcvars64.bat`）。
- 部署：`MGS4\scripts\MGS4NoYellowFilter.asi`（Ultimate ASI Loader 由 `winmm.dll` 提供）。
