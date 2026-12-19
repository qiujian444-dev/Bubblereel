# 架构与实现说明

## 1. 设计目标与边界

大肥鱼录屏是一个**单进程、单 exe、无安装器、无网络依赖**的 Windows 桌面程序。界面与任务调度用原生 C++17 / Win32 实现，录制的画面经匿名管道送给进程内的 FFmpeg 子进程编码；FFmpeg 从 exe 的内嵌数据释放到用户缓存，不要求下载。压缩复用同一个引擎。

运行时只使用 Windows 10/11 自带的系统组件：WGC、D3D11、WASAPI、GDI/GDI+、Shell 文件对话框等。C/C++ 运行库静态链接，不要求额外 VC 运行库或 .NET；FFmpeg 子进程也只依赖 Windows 系统 DLL。

v1.0.1 的核心约束是：**有效时长由时钟和帧槽决定，不由慢编码器追帧速度决定**。在编码跟不上时保住时长与声画对应，但代价是重复上一真实帧；不能把“定时长”误读为“任何负载下都流畅”。

## 2. 模块图

```text
                      ┌──────────────────────────────┐
                      │ src/main.cpp  入口 / --cli*  │
                      └──────────────┬───────────────┘
                                     │ GUI 模式
             ┌───────────────────────▼──────────────────────┐
             │ src/ui.cpp  Win32 + GDI+ 自绘界面 / 输入 / 热键 │
             │  录制页 · 压缩页 · 偏好设置 · 区域框选遮罩     │
             └──────┬──────────────────────┬─────────────────┘
                    │ Recorder             │ Compressor
             ┌──────▼──────┐        ┌──────▼─────────┐
             │ src/session │        │ src/compress   │
             │ 采集/混音/  │        │ 探测/进度/输出  │
             │ 槽写入/封装 │        └──┬──────────┬──┘
             └──┬─────┬────┘           │          │
       ┌────────▼┐ ┌──▼──────┐          │   ┌──────▼──────────┐
       │ capture │ │ audio   │          │   │ src/process     │
       │ WGC/GDI │ │ WASAPI  │          │   │ 子进程/管道/日志 │
       └────┬────┘ └────┬────┘          │   └──────┬───────────┘
            │           │               │          │
     Windows Graphics   Core Audio       │          │
     Capture + D3D11    loopback/mic     ▼          ▼
                                    ┌────────────────────────┐
             ┌──────────────────────│  FFmpeg 子进程（内嵌）  │
             │ src/ffmpeg_embed     │ libx264/VP9/AAC/Opus… │
             │ RCDATA 301 + LZMA    └────────────────────────┘
             │ → 校验缓存 exe            │
             └── src/third_party/lzma    └─ src/config / common
```

`src/common.*` 提供字符串/路径/唯一命名/UTF-16 日志/命令行引用与构造等工具；`src/config.*` 负责枚举、默认值、热键解析、INI 读写；`src/process.cpp` 实现 `src/process.h` 声明的子进程与句柄工具，头文件名避开 CRT 的 `process.h`。

## 3. 内嵌引擎与首次启动

- `tools/embed_ffmpeg.py` 把 FFmpeg 可执行文件用 LZMA 压缩，写 `build/ffmpeg_payload.lzma`，并生成 `src/payload_info.h`（原始大小、载荷大小、版本、摘要、字典参数）。`src/app.rc` 将载荷嵌入为 `RCDATA 301`，图标为 `IDI_APP_ICON`，并挂载清单（Per-Monitor V2 等）。
- 本项目内嵌的 FFmpeg 9.1-essentials 原始大小 110,590,976 字节，压缩后载荷 29,275,578 字节；v1.0.1 最终 exe 为 29,967,872 字节（28.58 MiB）。
- `EnsureFFmpeg` 的查找顺序：环境变量 `DFYREC_FFMPEG` → exe 同目录 `ffmpeg.exe` → `%LOCALAPPDATA%\DaFeiYuRecorder\engine\ffmpeg-9.1-essentials.exe` 缓存 → 从资源解压。前两者允许便携覆盖或开发调试。
- 缓存判定检查**文件大小等于 110,590,976 字节、头两字节为 MZ 且大于 1 MiB**；不是密码学签名校验。未命中时，先对照资源长度，再在当前进程内用公有领域 LZMA 解码核心解出整份 exe，写入 `.tmp<pid>`、Flush、原子替换；并发进程已写好有效缓存时也可复用。解压需要额外的临时内存与约 106 MiB 磁盘。

## 4. 录制管线

### 4.1 捕获源

| 来源 | 实现 | 说明 |
| --- | --- | --- |
| 指定顶层窗口 | `WgcCapture(HWND)` | `GraphicsCaptureItem` 由窗口句柄创建；GPU 合成取帧，被其他窗口遮挡不影响目标自身画面。 |
| 主屏全屏 | `WgcCapture(HMONITOR, RECT)` | 捕获主显示器输出，再按目标画面区域切片。包含系统合成的光标。 |
| 单显示器内的区域 | `WgcCapture(HMONITOR, RECT)`，失败则回退 GDI | 区域与虚拟屏相交并裁剪到屏幕内；输出只拷裁剪矩形。跨屏无法由一个显示器覆盖时直接走 GDI。 |
| GDI 回退 | `GdiCapture(RECT)` | `BitBlt(SRCCOPY)` 到 32bpp top-down DIB，再叠加光标。普通区域/主屏的主路径是 GPU WGC。 |

WGC 用 `Direct3D11CaptureFramePool::CreateFreeThreaded`（3 帧、BGRA8），D3D11 优先硬件设备，不可用回退 WARP；`IsCursorCaptureEnabled(true)`、`IsBorderRequired(false)`。每帧经 `IDirect3DDxgiInterfaceAccess` 取纹理、CopyResource 到 staging、Map 后只拷需要的裁剪行到 CPU BGRA 缓冲，再 Unmap/释放。`Acquire` 会排空当前帧池中可拿到的帧并保留最新画面，避免滞后的排队帧；返回 false 且不报错表示暂时没有新画面，不等于结束。

窗口模式记录初始外框尺寸。`Acquire` 检查句柄失效、最小化或外框尺寸变化：这些情况 WGC 可能不再给帧，因此主动以明确错误结束，由会话层记为 `SourceEnded` 并正常封装已有视频，而不是挂死。`RequestStop` 通过原子停止标志通知采集主循环进入收尾。

### 4.2 音频：独立采集与临时 WAV

`AudioMixer` 为系统 loopback 和/或麦克风各开一个采集线程（MTA，COM/WASAPI 在线程内初始化）。系统音用默认渲染端点的 `AUDCLNT_STREAMFLAGS_LOOPBACK`，麦克风用默认采集端点；共享模式、事件驱动，200 ms 缓冲。每路把设备格式转换为 48 kHz 立体声浮点并线性重采样，写入各自有界环形队列（上限约 12 秒）；`ReadS16` 每次将两路的 480 帧混合、饱和转换为有符号 16 位交错立体声，某路欠载只补静音，不阻塞另一路。

音频不再交给实时编码器按墙上时钟追赶。会话在取得首个真实画面、进入 `Recording` 后清空预录积压并激活音频线程：线程每 10 ms 拉取 480 帧 S16（1920 字节）写入同目录临时 WAV，文件头先占位，收尾再写真实长度。暂停时线程不拉取、时钟冻结，由采集环形队列吸收期间数据；恢复时 `ClearPending()` 丢弃暂停期间积压，从恢复时刻的当前有效时间继续。定时任务还设 `round(finalFrames / fps × 48000)` 采样上限作为早停条件；最终对齐在收尾统一处理。

### 4.3 帧节拍：有界队列与绝对帧槽

`Recorder` 在后台 worker 中运行状态机 `Idle → Preparing → Recording ⇄ Paused → Finalizing → Completed/Failed/Cancelled`。状态由互斥量保护的 `RecordStatus` 快照暴露给 UI/CLI；停止、暂停通过原子请求传达。

- `ActiveClock` 只累计运行态时间；暂停冻结。生产与写入使用同一有效时间基准，不把墙钟暂停段算进去。
- 首个真实帧标记为槽 0，状态进入 `Recording`。之后采集循环以下一目标的 `framesWritten / fps` 为截止时间；取得新帧时标记 `slot = floor(ActiveClock × fps)`。绝对槽位意味着迟到的真实帧只能用于尚未过去的槽，不会积成永久的编码积压。
- 真实帧进入有界 `pending` 队列，通常最多 8 帧，同时受每帧字节约束（`max(2, min(8, 96 MiB / frameBytes))`），满时淘汰最旧并记 `dropped`。尺寸大的帧允许的下限是 2，避免无法排队而活锁。
- 独立 writer 线程按连续整数槽向 FFmpeg 的 `rawvideo bgra pipe:0` 写入整帧。当前槽恰好有真实帧就更新 `held` 并发送；没有则重复持有的上一真实帧，记一次 `synthesized`。唯一例外是启动时首帧尚未落定、队列又丢过早期帧，会用最早可用的真实帧开头，记一次淘汰；绝不因慢而跳槽。
- 定时 `totalFrames = durationSec × fps` 为固定 `finalSlots`，尾槽全部填满才停；`durationSec == 0` 手动/源结束时也把已到达的槽填实。过时的真实帧被淘汰记 `dropped`。因此输出帧数、显示间隔由槽数决定，不随编码快慢伸缩。
- 奇数编码尺寸补 1 像素到偶数（原始采集尺寸不改）；状态中的帧数表示逻辑已到达的槽数，文件字节数定时取当前正在写入的真实文件大小。
- 日志末尾 `[recorder] mode=clock-slots finalFrames=… captured=… sent=… synthesized=… dropped=… chunks=… activeMs=… audioWallMs=… flowWaitMs=… ioWaitMs=… writerTimeout=…`。`captured` 是实际作为新画面送出的帧数，`sent = captured + synthesized`；音频线程墙钟统计只用于诊断，不是成品音轨长度的定义。

### 4.4 两阶段封装与音画对齐

**第一阶段，仅视频实时编码。** 解析后的 FFmpeg 视频参数经 `pipe:0` 接收 `rawvideo bgra / WxH / fps`，关闭音频（`-an`），无音时直接写最终目标路径，有音时先写同目录临时视频（扩展名带 `.dfyv.tmp` 供 FFmpeg 按请求容器格式选择 muxer）。匿名 stdin 管道缓冲 16 MiB；writer 以 `WriteAllHandle` 写完一帧，管道背压才可能让编码器变慢，而生产与槽计数不被其追着拉长。

| 容器 | 实时视频编码 | 质量档 0/1/2/3 | 第二阶段音频编码 |
| --- | --- | --- | --- |
| MP4 / MKV / MOV | libx264，`yuv420p`，veryfast（MP4 的 `+faststart` 在封装阶段） | CRF 17 / 22 / 27 / 32，GOP `fps × 2` | AAC 160 kbps |
| WebM | libvpx-vp9，realtime，cpu-used 8，row-mt | CRF 18 / 30 / 38 / 46 | libopus 128 kbps |
| AVI | mpeg4 | q 2 / 4 / 6 / 9 | libmp3lame 192 kbps |

**收尾对齐。** 停止时生产循环结束，视频 writer 填完尾槽后关闭 stdin；音频线程先停下。服务端读取已写 WAV 字节数，目标为 `round(finalFrames / fps × 48000)` 样本：多写则截短，少写则零值补静音，然后写入最终 RIFF/data 长度并 Flush。这样短录/暂停/调度欠载不会留下长段静音、截断音轨或让声卡决定文件终止。视频编码器在限定时间内自行写完并退出 0、临时视频存在且非空，才进入第二阶段。

**第二阶段，重新封装或混流。** 有音频时再启动独立 FFmpeg：`-i <临时视频> -i <临时WAV> -map 0:v -map 1:a -c:v copy`，音频按上表编码，使用目标容器的 muxer（MP4/MOV 加 `+faststart`）。视频不重编码；等子进程限时退出 0 且最终输出非空，删除临时视频与 WAV。无音频时第一阶段结果就是成品，不经二次转码。失败路径终止仍运行的子进程、删除半成品与临时文件，返回错误及日志尾部。日志位于 `%LOCALAPPDATA%\DaFeiYuRecorder\logs\record_*.log`，首行记录启动参数。

此设计的收益是音视频采集与压缩压力解耦，定时录制不会因为编码器慢而输出比设定更短，也不会出现旧版事后追帧拖长收尾。代价是极端过载时真实画面占比下降；软件不能凭空创造硬件没送来的新帧。

模块设计上录制与压缩同一时刻只运行一个；可通过按钮、全局热键、定时和源生命周期四类入口收尾。

## 5. 视频压缩

`Compressor` 后台状态机 `Idle → Probing → Running → Finalizing → Completed/Failed/Cancelled`。v1.0.1 未改压缩实现，以下沿用 v1.0.0 已验收设计。

1. **探测**：直接运行内嵌 FFmpeg `-hide_banner -nostats -i <输入>`，将 stderr 写入临时日志，解析 `Duration` 和 `Video:` 行中的第一对有效宽高；不会把编码标签十六进制串（如 `avc1 / 0x31637661`）误认成尺寸。解析后先保存日志尾再删除临时日志。输入不存在/为空或无法识别画面时直接失败，不创建成品。
2. **参数**：`libx264 -preset medium -crf N -pix_fmt yuv420p`，均衡/强力用 Lanczos 缩到长边不超过 1920 / 1280，只缩小不放大、保持比例并对齐偶数；保留源音轨转 AAC 128 kbps；`+faststart`、输出 MP4。
3. **进度**：FFmpeg `-progress pipe:1` 输出经匿名 stdout 管道被非阻塞读取，解析 `out_time_us`、`speed`、`progress=end`，换算百分比并节流刷新。中途没有可解析进度时仍轮询进程状态和取消请求。
4. **收尾**：输出先选不与现有文件冲突的名字；成功只有进程退出 0、平台报告结束且输出有效非空才发布统计。取消/失败终止编码并删除半成品，原输入始终只读。若输出反而比输入大，仍属成功重编码，但状态消息和界面会明确说明体积未减小。

三档为轻度 CRF 20 / 保持分辨率、均衡（推荐） CRF 25 / 最长 1920、强力 CRF 29 / 最长 1280。

## 6. 界面与配置

`src/ui.cpp` 是一个自绘 Win32 窗口：GDI+ 抗锯齿绘制圆角卡片、图标、胖鱼品牌元素、进度条和状态胶囊；命中区域由同一次绘制产生的 `UiHit` 列表逆序测试，点击/悬停/键盘热键绑定到同一组命令处理。界面用 DIP（96 DPI 基准）并随 Per-Monitor V2 的 `WM_DPICHANGED` 缩放。字体首选本机微软雅黑界面字体并缓存 GDI+ Font；无网络资源、无 WebView、无外部 UI 框架。v1.0.1 仅更新版本文案；录制页、压缩页、偏好设置、区域框选行为和配置格式未改。

- 录制页：模式切换、窗口下拉列表、区域框选、格式/画质/帧率/麦克风选择、时长编辑、保存位置、实时计时、进度条、暂停/恢复、停止、完成卡（打开视频/文件夹）。
- 压缩页：选择文件或拖放、三档预设、压缩中进度、完成对比卡、取消。结果状态通过头部胶囊与卡片明确区分成功、未减小、失败和取消。
- 偏好设置：保存目录、热键捕获与注册状态、关于信息、恢复默认、打开配置位置。全局键用 `RegisterHotKey(MOD_NOREPEAT)` 在窗口线程注册；捕获新热键期间暂时注销，`Esc` 恢复。
- 关闭窗口若在录制定时先询问并停止保存；压缩中则询问并取消、清理未完成输出。
- `Config` 默认窗口模式 / MP4 / 高清 / 30 FPS / 不限时 / 系统声开 / 麦克风关 / F9 / F10；`FillDefaultConfig` 使用系统视频库下 `大肥鱼录屏`。INI 用 Windows Profile API 读写；便携路径优先 exe 同目录 `大肥鱼录屏.ini`，否则 `%LOCALAPPDATA%\DaFeiYuRecorder\settings.ini`，首次创建带 UTF-16 LE BOM。配置读取对枚举、帧率、时长和热键做范围归一化。

除正常入口外，`src/ui.cpp` 末尾保留隐藏的自动化自检入口 `--ui-selftest <目录>`（非产品功能）：隐藏创建真实窗口，调用真实绘制/命令处理器产出界面截图与状态日志，供开发回归和生成脱敏截图。它不访问网络。

## 7. 命令行、构建与发布

`--cli` 和 `--cli-compress` 不创建窗口，直接复用 `Recorder` / `Compressor` 并周期性打印状态到标准输出，供 CI 或脚本调用。`--cli-list-windows` 输出枚举窗口，`--cli-version` 输出内嵌 FFmpeg 版本；v1.0.1 返回 `大肥鱼录屏 1.0.1 · FFmpeg 9.1-essentials`。

`build.ps1` 直接定位 Build Tools 下最新 MSVC x64 与 Windows SDK，显式设置 PATH/INCLUDE/LIB，不依赖 vcvars。Release 参数含 `/O2 /GL /Gy /Gw /MT /std:c++17 /utf-8 /W3`，链接用 `/LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS`，最后用 PowerShell 打印大小。普通构建的产物在 `dist/`，与测试用的 `build/`、缓存和源 FFmpeg 一样不入库。

`build.ps1 -Release` 链接成功后调用 `tools/publish_release.ps1`：从 `src/app.manifest` 读取 `x.y.z`，将**刚链接完成的成品**复制为 `release/Bubblereel-v<版本>-windows-x64.exe`，核对复制与发布文件 SHA-256 和源 exe 一致，并以 `SHA256SUMS.txt` 的 GNU `sha256sum` 兼容格式（`<摘要> *<文件名>`）列出 `release/` 中所有 `Bubblereel-*.exe`。发布脚本不重新编译，构建中间目录仍不入库；只有 `release/` 的版本化成品与发布文档、校验文件进入版本库，供直接下载运行。若 `dist/` 与 `release/` 同版本号文件的哈希不同，不得用旧验收结果冒充新成品。

当前发布 exe：[release/Bubblereel-v1.0.1-windows-x64.exe](../release/Bubblereel-v1.0.1-windows-x64.exe)，v1.0.1，29,967,872 字节（28.58 MiB），SHA-256 `C3FDED2E64DF65721B12322FA3DC52087DF7491479FC559C6F5FCE90F951D7A9`，未商业签名。它是 `dist/大肥鱼录屏.exe` 已验收成品的逐字节副本，只使用英文下载名；内部产品名、清单版本与 CLI 版本文案未改。随附说明与校验值见 `release/README.md`、`release/SHA256SUMS.txt`。
