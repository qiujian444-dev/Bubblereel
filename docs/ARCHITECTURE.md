# 架构与实现说明

## 1. 设计目标与边界

大肥鱼录屏是一个**单进程、单 exe、无安装器、无网络依赖**的 Windows 桌面程序。界面与任务调度用原生 C++17 / Win32 实现，录制的画面经匿名管道送给进程内的 FFmpeg 子进程编码；FFmpeg 从 exe 的内嵌数据释放到用户缓存，不要求下载。压缩复用同一个引擎。

运行时只使用 Windows 10/11 自带的系统组件：WGC、D3D11、WASAPI、GDI/GDI+、Shell 文件对话框等。C/C++ 运行库静态链接，不要求额外 VC 运行库或 .NET；FFmpeg 子进程也只依赖 Windows 系统 DLL。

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
             │ 帧节拍/封装 │        └──┬──────────┬──┘
             └──┬─────┬────┘           │          │
       ┌────────▼┐ ┌──▼──────┐          │   ┌──────▼──────────┐
       │ capture │ │ audio   │          │   │ child_process    │
       │ WGC/GDI │ │ WASAPI  │          │   │ 匿名管道/命名管道 │
       └────┬────┘ └────┬────┘          │   │ 日志/等待/终止    │
            │           │               │   └──────┬───────────┘
     Windows Graphics   Core Audio       │          │
     Capture + D3D11    loopback/mic     ▼          ▼
                                    ┌────────────────────────┐
             ┌──────────────────────│  FFmpeg 子进程（内嵌）  │
             │ src/ffmpeg_embed     │ libx264/VP9/AAC/Opus… │
             │ RCDATA 301 + LZMA    └────────────────────────┘
             │ → 校验缓存 exe            │
             └── src/third_party/lzma    └─ src/config / common
```

`src/common.*` 提供字符串/路径/唯一命名/UTF-16 日志/命令行引用与构造等工具；`src/config.*` 负责枚举、默认值、热键解析、INI 读写；`src/process.cpp` 实现 `src/child_process.h` 声明的子进程与句柄工具。头文件名故意避开 CRT 的 `process.h`。

## 3. 内嵌引擎与首次启动

- `tools/embed_ffmpeg.py` 把 FFmpeg 可执行文件用 LZMA 压缩，写 `build/ffmpeg_payload.lzma`，并生成 `src/payload_info.h`（原始大小、载荷大小、版本、摘要、字典参数）。`src/app.rc` 将载荷嵌入为 `RCDATA 301`，图标为 `IDI_APP_ICON`，并挂载清单（Per-Monitor V2 等）。
- 本项目内嵌的 FFmpeg 9.1-essentials 原始大小 110,590,976 字节，压缩后载荷 29,275,578 字节，最终整个 exe 仅 29,945,344 字节（28.56 MiB）。
- `EnsureFFmpeg` 的查找顺序：环境变量 `DFYREC_FFMPEG` → exe 同目录 `ffmpeg.exe` → `%LOCALAPPDATA%\DaFeiYuRecorder\engine\ffmpeg-9.1-essentials.exe` 缓存 → 从资源解压。前两者允许便携覆盖或开发调试。
- 缓存判定检查**文件大小等于 110,590,976 字节、头两字节为 MZ 且大于 1 MiB**；不是密码学签名校验。未命中时，先对照资源长度，再在当前进程内用公有领域 LZMA 解码核心解出整份 exe，写入 `.tmp<pid>`、Flush、原子替换；并发进程已写好有效缓存时也可复用。解压需要额外的临时内存与约 106 MiB 磁盘。

## 4. 录制管线

### 4.1 捕获源

| 来源 | 实现 | 说明 |
| --- | --- | --- |
| 指定顶层窗口 | `WgcCapture(HWND)` | `GraphicsCaptureItem` 由窗口句柄创建；GPU 合成取帧，被其他窗口遮挡不影响目标自身画面。 |
| 主屏全屏 | `WgcCapture(HMONITOR, RECT)` | 捕获主显示器输出，再按目标画面区域切片。包含系统合成的光标。 |
| 单显示器内的区域 | `WgcCapture(HMONITOR, RECT)`，失败则回退 GDI | 区域与虚拟屏相交并裁剪到屏幕内；选包含区域的显示器，输出只拷裁剪矩形。跨屏无法由一个显示器覆盖时直接走 GDI。 |
| GDI 回退 | `GdiCapture(RECT)` | `BitBlt(SRCCOPY)` 到 32bpp top-down DIB，再叠加光标。只在单显示器 WGC 启动失败、跨屏区域等路径使用。全屏/普通区域的主路径是 GPU WGC，避免同步 GDI 读回成为瓶颈。 |

WGC 用 `Direct3D11CaptureFramePool::CreateFreeThreaded`（3 帧、BGRA8），D3D11 优先硬件设备，不可用回退 WARP；`IsCursorCaptureEnabled(true)`、`IsBorderRequired(false)`。每帧经 `IDirect3DDxgiInterfaceAccess` 取纹理、CopyResource 到 staging、Map 后只拷需要的裁剪行到 CPU BGRA 缓冲，再 Unmap/释放。

窗口模式记录初始外框尺寸。`Acquire` 每帧检查句柄失效、最小化或外框尺寸变化：这些情况 WGC 可能不再给帧，因此主动以明确错误结束，由会话层记为 `SourceEnded` 并正常封装已有视频，而不是挂死。`RequestStop` 通过原子停止标志通知主循环退出采集并进入封装收尾。

### 4.2 音频

`AudioMixer` 为系统 loopback 和/或麦克风各开一个采集线程（MTA，COM/WASAPI 在线程内初始化）。系统音用默认渲染端点的 `AUDCLNT_STREAMFLAGS_LOOPBACK`，麦克风用默认采集端点；共享模式、事件驱动，200 ms 缓冲。每路把设备格式转换为 48 kHz 立体声浮点并线性重采样，写入各自有界环形队列（上限约 12 秒）；`ReadS16` 每 10 ms 拉 480 帧，将启用的路混合、饱和转换为有符号 16 位交错立体声。某路欠载只补静音，不阻塞另一路。

启动早期先等视频首帧成功写入再开放音频发送，并丢弃预录积压；暂停时丢弃输入并冻结发送节拍，恢复时清空积压后从当前有效时间继续。这避免起录初期设备预热造成音频早于视频、或暂停期间把旧声攒进恢复后的时间轴。

### 4.3 帧节拍、定时与暂停

`Recorder` 在后台 worker 中运行状态机 `Idle → Preparing → Recording ⇄ Paused → Finalizing → Completed/Failed/Cancelled`。状态由互斥量保护的 `RecordStatus` 快照暴露给 UI/CLI；停止、暂停通过原子请求传达。

- `ActiveClock` 只累计运行态时间；暂停时冻结，进度、计时和音频节拍都以它为基准。
- 帧以 `k / fps` 的单调截止时间定时，`timeBeginPeriod(1)` 与短睡/自旋等待控制节奏；能取到新帧就发送最新 BGRA 帧，WGC 暂时没有新帧也可重发上一帧保持恒定帧率。
- `durationSec > 0` 时 `totalFrames = durationSec × fps`，写满即 `DurationReached`；`durationSec == 0` 由手动停止结束。这里不采用为了追上墙上时钟而无限延长的条件，否则慢机器可能永不满足终止条件。
- 同时开启定时与声音时，音频线程还有 `audioFrameLimit = round(totalFrames / fps × 48000)` 的硬上限，到值关闭音频输入。视频按固定帧数收尾，避免声卡线程滞后把封装拖长或产生远短于视频的音轨。手动停止则不设音频上限，由 EOF 信号结束。
- 奇数编码尺寸补 1 像素到偶数（原始采集尺寸不改）；状态中报告文件字节数取当前输出文件真实大小。

### 4.4 进程间传输与封装

`RecordRequestToCommandArgs` 生成 FFmpeg 参数：视频输入是 `-f rawvideo -pix_fmt bgra -s WxH -r fps -i pipe:0`，父进程以 `WriteAllHandle` 将整帧写入匿名 stdin 管道（16 MiB 缓冲）。有音频时第二个输入是命名管道 `\\.\pipe\DaFeiYuRec_Audio_<pid>_<tick>`，格式 `s16le / 48 kHz / stereo`；音频线程用 OVERLAPPED 写句柄按 480 帧 / 10 ms 实时节流，捕获环形队列吸收短时调度抖动。

编码参数由格式与画质决定：

| 容器 | 视频 | 质量档 0/1/2/3 | 音频 |
| --- | --- | --- | --- |
| MP4 / MKV / MOV | libx264，`yuv420p`；MP4 加 `+faststart` | CRF 17 / 22 / 27 / 32，veryfast | AAC 160 kbps |
| WebM | libvpx-vp9，realtime，cpu-used 8，row-mt | CRF 18 / 30 / 38 / 46 | libopus 128 kbps |
| AVI | mpeg4 | q 2 / 4 / 6 / 9 | libmp3lame 192 kbps |

MP4/MOV 的移动端索引要求决定它必须在收尾时重写索引；因此完成条件是：发完视频 EOF、再关闭音频写入端、等 FFmpeg 在限定时间内自行写完并退出 0、输出文件存在且非空，才发布 `Completed` 与最终路径。失败路径终止子进程、删除半成品、返回错误消息及日志尾部。日志位于 `%LOCALAPPDATA%\DaFeiYuRecorder\logs\record_*.log`，开头记录参数，结尾记录 runtime 统计（帧数、音频 chunks、有效发送时长、读写等待）。

模块设计上录制与压缩同一时刻只运行一个；可通过按钮、全局热键、定时和源生命周期四类入口收尾。

## 5. 视频压缩

`Compressor` 后台状态机 `Idle → Probing → Running → Finalizing → Completed/Failed/Cancelled`。

1. **探测**：直接运行内嵌 FFmpeg `-hide_banner -nostats -i <输入>`，将 stderr 写入临时日志，解析 `Duration` 和 `Video:` 行中的第一对有效宽高；不会把编码标签十六进制串（如 `avc1 / 0x31637661`）误认成尺寸。解析后先保存日志尾再删除临时日志。输入不存在/为空或无法识别画面时直接失败，不创建成品。
2. **参数**：`libx264 -preset medium -crf N -pix_fmt yuv420p`，均衡/强力用 Lanczos 缩到长边不超过 1920 / 1280，只缩小不放大、保持比例并对齐偶数；保留源音轨转 AAC 128 kbps；`+faststart`、输出 MP4。
3. **进度**：FFmpeg `-progress pipe:1` 输出经匿名 stdout 管道被非阻塞读取，解析 `out_time_us`、`speed`、`progress=end`，换算百分比并节流刷新。中途没有可解析进度时仍轮询进程状态和取消请求。
4. **收尾**：输出先选不与现有文件冲突的名字；成功只有进程退出 0、平台报告结束且输出有效非空才发布统计。取消/失败终止编码并删除半成品，原输入始终只读。若输出反而比输入大，仍属成功重编码，但状态消息和界面会明确说明体积未减小。

三档为轻度 CRF 20 / 保持分辨率、均衡（推荐） CRF 25 / 最长 1920、强力 CRF 29 / 最长 1280。

## 6. 界面与配置

`src/ui.cpp` 是一个自绘 Win32 窗口：GDI+ 抗锯齿绘制圆角卡片、图标、胖鱼品牌元素、进度条和状态胶囊；命中区域由同一次绘制产生的 `UiHit` 列表逆序测试，点击/悬停/键盘热键绑定到同一组命令处理。界面用 DIP（96 DPI 基准）并随 Per-Monitor V2 的 `WM_DPICHANGED` 缩放。字体首选本机微软雅黑界面字体并缓存 GDI+ Font；无网络资源、无 WebView、无外部 UI 框架。

- 录制页：模式切换、窗口下拉列表、区域框选、格式/画质/帧率/麦克风选择、时长编辑、保存位置、实时计时、进度条、暂停/恢复、停止、完成卡（打开视频/文件夹）。
- 压缩页：选择文件或拖放、三档预设、压缩中进度、完成对比卡、取消。结果状态通过头部胶囊与卡片明确区分成功、未减小、失败和取消。
- 偏好设置：保存目录、热键捕获与注册状态、关于信息、恢复默认、打开配置位置。全局键用 `RegisterHotKey(MOD_NOREPEAT)` 在窗口线程注册；捕获新热键期间暂时注销，`Esc` 恢复。
- 关闭窗口若在录制定时先询问并停止保存；压缩中则询问并取消、清理未完成输出。
- `Config` 默认窗口模式 / MP4 / 高清 / 30 FPS / 不限时 / 系统声开 / 麦克风关 / F9 / F10；`FillDefaultConfig` 使用系统视频库下 `大肥鱼录屏`。INI 用 Windows Profile API 读写；便携路径优先 exe 同目录 `大肥鱼录屏.ini`，否则 `%LOCALAPPDATA%\DaFeiYuRecorder\settings.ini`，首次创建带 UTF-16 LE BOM。配置读取对枚举、帧率、时长和热键做范围归一化。

除正常入口外，`src/ui.cpp` 末尾保留隐藏的自动化自检入口 `--ui-selftest <目录>`（非产品功能）：隐藏创建真实窗口，调用真实绘制/命令处理器产出界面截图与状态日志，供开发回归和生成脱敏截图。它不访问网络。

## 7. 命令行、构建与发布

`--cli` 和 `--cli-compress` 不创建窗口，直接复用 `Recorder` / `Compressor` 并周期性打印状态到标准输出，供 CI 或脚本调用。`--cli-list-windows` 输出枚举窗口，`--cli-version` 输出内嵌 FFmpeg 版本。

`build.ps1` 直接定位 Build Tools 下最新 MSVC x64 与 Windows SDK，显式设置 PATH/INCLUDE/LIB，不依赖 vcvars。Release 参数含 `/O2 /GL /Gy /Gw /MT /std:c++17 /utf-8 /W3`，链接用 `/LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS`，最后用 PowerShell 打印大小。产物在 `dist/`；本机测试用的 `build/`、缓存和源 FFmpeg 不入库。

当前发布 exe：29,945,344 字节，SHA-256 `754AE1C12B30BA999654510AF68974B51708B7446B2288C83ABA78AE186F90BC`，未商业签名。
