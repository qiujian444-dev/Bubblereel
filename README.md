# 大肥鱼录屏

一条圆滚滚的大肥鱼，帮你把屏幕上的画面稳稳录下来，再把大块头视频压小一点。

面向 Windows 10/11 x64 的**本地屏幕录制 + 视频压缩**桌面工具。界面自绘、原生 C++、单文件绿色 exe：不需要安装 .NET / Python / 运行库，也不需要联网下载 FFmpeg。录制、暂停、定时停止、五种格式、声音、后台窗口捕获、压缩和进度展示都集成在同一个程序里。

![录制首页](docs/screenshots/01_record_idle.png)

> 上图来自内置自动化自检：在隐藏窗口中驱动真实界面控件，输出路径是测试用临时目录。你正常使用时看到的是自己的保存路径。

## 直接使用

1. 运行 [大肥鱼录屏.exe](dist/大肥鱼录屏.exe)（28.56 MiB / 29,945,344 字节，Windows 10/11 x64）。
2. 在「录制屏幕」页选好录制来源、格式、画质、声音和时长，点「开始录制」。
3. 录完点「停止并保存」，在结果卡里可以直接打开视频或所在文件夹。需要缩小视频时切到「压缩视频」。

首次开始录制 / 压缩时，程序会把内置的 FFmpeg 引擎解压到本地缓存，通常只需等一小会儿；之后自动复用。无需管理员权限，没有安装步骤，也没有上传或遥测逻辑。

程序未做商业代码签名，Windows SmartScreen 可能会对首次运行的本地 exe 弹出提示；可以从「更多信息」核对文件后运行，或自行用源码重新构建。

### 能做什么

- **三种录制来源**：指定顶层窗口、自定义屏幕区域、主显示器全屏。
- **后台 / 被遮挡窗口也能录**：窗口录制使用 Windows Graphics Capture（WGC），不要求窗口一直在最前面，也不用保持鼠标指针悬停在上面。
- **全局快捷键**：默认 `F9` 开始 / 停止，`F10` 暂停 / 继续；在设置页可以改成 `Ctrl+Alt+R` 等组合。
- **声音可选**：系统播放声音（WASAPI loopback）、麦克风、两者混合，或完全静音。
- **五种视频格式**：MP4、MKV、MOV、WebM、AVI，界面上直接标出编码组合。
- **暂停不偷时间**：暂停时画面和有效时长一起冻结，恢复后连续接着录；停止、到达设定时长或源窗口结束都会完成封装并保存。
- **实时状态**：录制中显示计时、逻辑进度、帧数、已写入大小；压缩中显示百分比、速度和耗时。
- **视频压缩**：三种强度，输出通用 MP4（H.264 + AAC），自动保留音轨；原文件不动，取消 / 失败不留半成品。
- **绿色免安装**：单个 exe 内含界面、资源、图标与压缩后的 FFmpeg 载荷，设置自动记住。

## 界面一览

| 选好录制参数 | 正在录制 |
| --- | --- |
| ![录制空闲](docs/screenshots/01_record_idle.png) | ![录制进行中](docs/screenshots/07_record_busy.png) |
| **三种压缩强度** | **压缩完成** |
| ![压缩首页](docs/screenshots/03_compress_empty.png) | ![压缩结果](docs/screenshots/12_compress_done.png) |

![偏好设置](docs/screenshots/04_settings.png)

## 使用指南

### 1. 录制屏幕

#### 选择来源

| 模式 | 操作 | 说明 |
| --- | --- | --- |
| 窗口录制 | 在「录制对象」下拉列表选择应用窗口 | 只录所选顶层窗口自己的画面，不把别的窗口盖在它上面的内容录进去。目标最小化、被关闭或改变窗口尺寸时自动结束并保存已有内容。 |
| 区域录制 | 点「框选区域」，在覆盖全屏的十字遮罩上按住左键拖动，松开确认；右键或 `Esc` 取消 | 区域按物理像素记录并自动保存。全屏 WGC 覆盖主屏；跨显示器等无法用单显示器 WGC 覆盖的区域自动回退到 GDI。 |
| 全屏录制 | 选「全屏录制」 | 录制主显示器的完整画面（1920×1200 之类的桌面物理分辨率），包含鼠标指针。 |

WGC 的窗口与单屏录制在 GPU 合成层取帧，再拷到 CPU 编码，适合后台、遮挡和区域切片捕获。受系统 DRM 保护的画面、锁屏 / UAC 安全桌面以及某些独占全屏游戏可能无法捕获或呈黑屏，这是系统捕获边界。

#### 格式与编码

| 格式 | 视频编码 | 音频编码（有声音时） | 适合 |
| --- | --- | --- | --- |
| MP4 | H.264 / libx264，`yuv420p` | AAC 160 kbps | 日常分享、通用播放，默认格式；启用 `faststart` |
| MKV | H.264 / libx264 | AAC 160 kbps | 开放容器，保留高质量 |
| MOV | H.264 / libx264（`avc1`） | AAC 160 kbps | 苹果生态兼容 |
| WebM | VP9 / libvpx-vp9，实时模式 | Opus 128 kbps | 网页、开放 Web 编码 |
| AVI | MPEG-4 Part 2 | MP3 / libmp3lame 192 kbps | 兼容老设备与老软件 |

录制画质的四个档位使用不同 CRF：H.264 为 `原画 17 / 高清 22 / 标准 27 / 小体积 32`，WebM 为 `18 / 30 / 38 / 46`，AVI 使用 MPEG-4 量化档 `2 / 4 / 6 / 9`。高画质档位体积更大；已很简单的画面体积可能相差不大。

界面帧率选项是 `15 / 24 / 30 / 60 FPS`（默认 30），命令行支持 1–120。奇数宽高会在编码前补一个像素到偶数尺寸，保证 `yuv420p` 编码兼容。

#### 声音与时长

- 系统声音和麦克风可各自开关；同时打开时在软件里混为 48 kHz 立体声，再交给编码器。系统声音取默认播放设备，麦克风取默认采集设备。
- 麦克风含环境噪声或采集设备静音时，得到的仍是正常可解码的音轨；需要纯系统声音可关闭麦克风。
- 时长「不限」表示用 `F9` 或按钮手动停止；也可选 15 秒、30 秒、1 分钟或自行增减。到达设定秒数后自动停止保存。
- 暂停时录制时钟停止，画面和音频时间轴一起冻结，期间不推进帧数；恢复后从当前时间点继续。最终文件时长对应有效录制时间，而不是墙上时钟总时间。
- 每次输出使用带日期时间的文件名，不覆盖已有文件。停止时会先关闭视频 / 音频输入，让编码器写完索引并正常退出；只有得到非空的有效文件才报告完成。出错时会清理半成品并保留诊断日志。

### 2. 全局快捷键

程序运行期间（即使正在使用别的窗口、焦点不在录屏软件上）默认：

| 按键 | 动作 |
| --- | --- |
| `F9` | 空闲时按当前设置开始录制；录制或暂停中停止并保存 |
| `F10` | 录制中暂停；暂停中继续 |

在「偏好设置 → 全局快捷键」点对应「修改」，然后直接按下新组合即可，`Esc` 取消。普通字母 / 数字键需要搭配至少一个修饰键；支持 `Ctrl`、`Alt`、`Shift`、`Win`，主键支持 `F1–F24`、`A–Z`、`0–9`、`Space`、`Pause`、`PrintScreen`、`Insert`、`Home`、`End`、`PageUp` / `PageDown`。若系统里别的程序已经占用了某组热键，界面会显示注册状态，换一组即可。

从设置页按 `F9` 开始录制时界面会切回录制页；程序不会缩到托盘，关闭主窗口即退出并注销热键（正在进行的录制会按关闭流程收尾）。

### 3. 压缩视频

在「压缩视频」页点「选择视频」，或直接把视频文件拖进窗口；选一个强度，再点「开始压缩」。

| 预设 | 编码参数 | 长边上限 | 适合 |
| --- | --- | --- | --- |
| 轻度压缩 | `libx264`，CRF 20 | 保持源分辨率 | 几乎无损，适合高码率大文件；对本来就很省的高质量小文件可能不会变小 |
| 均衡（推荐） | `libx264`，CRF 25 | 1920 px | 画质与体积折中，默认选择 |
| 强力压缩 | `libx264`，CRF 29 | 1280 px | 更小的分享 / 归档文件 |

- 固定输出为 MP4（H.264 High、`yuv420p`、AAC 128 kbps、`+faststart`），源是竖屏时仍按长边限制，只缩小不放大；缩放用 Lanczos。
- 保留输入里的视频与音频内容（有音轨则保留）；当前输出总是 MP4。
- 新文件默认放在源视频旁边，名为 `原文件名_压缩.mp4`；重名时自动加序号，原文件永远不被改动。也可用命令行显式指定输出路径。
- 先探测源视频再编码，实时显示进度与速度。完成卡会列出压缩前后大小与实际减少百分比；**如果重编码后的文件没有变小，会明确提示「体积未减小」/「未能进一步减小」，不会把它说成变小了**。此时可以换更强的预设，或者保留原文件。
- 取消或失败会删除未完成的输出，不留下伪装成成品的半截文件。

### 4. 设置、缓存与文件位置

| 内容 | 位置 |
| --- | --- |
| 默认录制保存目录 | Windows「视频」库下的 `大肥鱼录屏`（通常是 `%USERPROFILE%\Videos\大肥鱼录屏`），可在首页底部或设置页修改 |
| 设置文件 | 优先 exe 同目录的 `大肥鱼录屏.ini`（便携模式）；exe 所在目录不可写且那里没有现成设置文件时，用 `%LOCALAPPDATA%\DaFeiYuRecorder\settings.ini`，UTF-16 LE 带 BOM |
| 内置引擎缓存 | `%LOCALAPPDATA%\DaFeiYuRecorder\engine\ffmpeg-9.1-essentials.exe`（约 105.5 MiB，首次使用解压一次后复用） |
| 诊断日志 | `%LOCALAPPDATA%\DaFeiYuRecorder\logs\record_*.log` 与 `compress_*.log` |

`settings.ini` 的常用字段（纯数字取值；`;` 注释仅用于下面的说明，写入文件时请去掉注释）：

```ini
[General]
Mode=0
Format=0
Quality=1
Fps=30
DurationSec=0
[Audio]
System=1
Microphone=0
[Output]
Dir=C:\Users\你的用户名\Videos\大肥鱼录屏
[Region]
Valid=0
X=0
Y=0
W=0
H=0
[Hotkeys]
Toggle=F9
Pause=F10
```

字段说明：`Mode` 为 `0` 窗口 / `1` 区域 / `2` 全屏；`Format` 为 `0` MP4 / `1` MKV / `2` MOV / `3` WebM / `4` AVI；`Quality` 为 `0` 原画 / `1` 高清 / `2` 标准 / `3` 小体积；`Fps` 为帧率；`DurationSec` 为 `0` 表示不限时长。`[Audio]` 中 `1` 为开启、`0` 为关闭；`[Output]` 的 `Dir` 是保存目录，`[Region]` 是框选结果（物理像素）；`[Hotkeys]` 是全局热键文本。实际保存的文件只写键值，不写说明注释。

编辑设置文件前建议关闭程序；也可以在图形界面改，所有界面上修改的选项会自动保存。设置页的「恢复默认设置」只重置参数与快捷键，不会删除你的视频。

## 命令行 / 自动化

同一个 exe 带 `--cli*` 参数时不显示窗口，进度和结果按行输出到标准输出，适合脚本或流水线。运行 `大肥鱼录屏.exe --help` 可查看速查。

```powershell
# 查看版本与当前可捕获窗口
.\dist\大肥鱼录屏.exe --cli-version
.\dist\大肥鱼录屏.exe --cli-list-windows

# 按标题关键字录指定窗口 5 秒，H.264 高清 + 真实系统声，无麦克风
.\dist\大肥鱼录屏.exe --cli --mode window --title "记事本" --duration 5 --fps 30 `
  --format mp4 --quality 1 --sysaudio 1 --mic 0 --out .\demo.mp4

# 区域 x,y,w,h 为物理像素；录 3 秒 60 FPS WebM，无声音
.\dist\大肥鱼录屏.exe --cli --mode region --region 100,100,1280,720 --duration 3 `
  --fps 60 --quality 1 --format webm --sysaudio 0 --mic 0 --out .\region.webm

# 全屏录 10 秒 MKV（无音频），输出完整封装后退出 0
.\dist\大肥鱼录屏.exe --cli --mode fullscreen --duration 10 --fps 30 --quality 1 --sysaudio 0 --format mkv --out .\full.mkv

# 压缩：0 轻度 / 1 均衡 / 2 强力，也可写 light / balanced / strong
.\dist\大肥鱼录屏.exe --cli-compress .\demo.mp4 .\demo_压缩.mp4 --preset 1
```

录制参数：

| 参数 | 取值 | 说明 |
| --- | --- | --- |
| `--mode` | `window` / `region` / `fullscreen` | 默认 `window` |
| `--hwnd` | 十进制或 `0x` 十六进制句柄 | 窗口模式精确指定句柄 |
| `--title` | 标题关键字 | 先精确匹配再子串匹配；多个匹配会提示并选择最靠前的一个 |
| `--region` | `x,y,w,h` | 区域模式必填，宽高至少 2，物理像素 |
| `--duration` | 整数秒，0 = 不限 | 默认 0 |
| `--format` | `mp4` / `mkv` / `mov` / `webm` / `avi` | 默认 `mp4` |
| `--fps` | 1–120 | 默认 30 |
| `--quality` | `0..3` 或 `original` / `high` / `standard` / `small` | 默认 1 |
| `--sysaudio`、`--no-sysaudio` | `0` / `1`，或关闭开关 | 默认录制系统声音 |
| `--mic` | `0` / `1` | 默认不录麦克风 |
| `--out` | 文件完整路径 | 带对应扩展名时按指定文件保存；路径不含匹配扩展名时当作目录，在下面生成带时间戳的默认文件名 |

命令行会依次输出 `STARTED`、`STATE`、`PROGRESS`、`RESULT` 等行。退出码：`0` 正常完成，`1` 运行失败，`2` 参数错误；内部保留的取消状态映射为 `130`，但当前命令行没有交互式取消键，脚本中请用 `--duration` 指定大于 0 的有限时长。压缩输出 `STATE` / `PROGRESS` / `RESULT`，`--preset` 默认 1；`--no-audio` 目前仅为兼容接受，压缩始终保留源音轨。

## 从源码构建

构建环境：Windows x64、Visual Studio 2022 Build Tools、Python 3。当前脚本按本机默认位置查找 `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` 并自动选最新版 MSVC x64 与 Windows SDK；Python 优先找 `C:\dev-env\python-3.12\python.exe`，否则用 PATH 的 `python`。若工具装在别的盘符或目录，需要先改脚本开头的路径。运行时目标机器**不需要**这些工具。

```powershell
# 在仓库根目录。build.ps1 为 UTF-8 带 BOM 的 PowerShell 脚本
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
# 输出：dist\大肥鱼录屏.exe
```

构建脚本分四步：压缩内置引擎载荷 → 配置 MSVC x64 环境 → 编译资源与全部 C++ 源文件 → 链接为单个 GUI exe。最终产物在 `dist\大肥鱼录屏.exe`；`-NoEngine` 可在已有 `build\ffmpeg_payload.lzma` 时跳过载荷生成，`-DebugInfo` 会打印编译文件。

如果要重新生成内嵌引擎载荷，需要自备合法取得的 FFmpeg 原始程序放到 `.cache\ffmpeg\ffmpeg.exe`（或用 `python tools\embed_ffmpeg.py --ffmpeg <路径>`）；脚本写入 `build\ffmpeg_payload.lzma` 和 `src\payload_info.h`。`.cache/`、`build/` 和测试产物已由 `.gitignore` 排除，不会把本机录屏或私有日志带进版本库。

图标由 `tools/make_icon.py` 生成，预览见 [docs/icon-preview.png](docs/icon-preview.png)。

## 质量验证

本项目按「真的能录、真的能解码、真的能压」验收，而不是只看能否编译：五格式逐个无音 / 有音解码，系统真实播放双声道测试音核对波形，WGC 目标被 topmost 窗口完全遮挡仍能录到目标，真实全局热键合成按键驱动后台录制，以及带真实系统声的 GUI 录制 → 暂停 → 恢复 → 停止 → 压缩全链路。详细环境、原始指标与未覆盖边界见 [docs/TEST_REPORT.md](docs/TEST_REPORT.md)。

模块划分、线程模型、音画时钟与编码参数见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

## 第三方与许可

- **FFmpeg 9.1-essentials**：内嵌引擎包含 libx264、libvpx、libopus、libmp3lame 等组件，随附许可为 GNU GPL v3；许可全文保存在 [docs/licenses/FFmpeg-GPLv3.txt](docs/licenses/FFmpeg-GPLv3.txt)。若把本 exe 对外分发，请自行确保遵守 FFmpeg / 各编解码器的 GPL 及相关许可义务。
- **LZMA SDK**（Igor Pavlov）：仅编译使用公有领域（Public Domain）的 LZMA 解码核心，源码头保留在 `src/third_party/lzma/`。
- 界面、捕获、混音、任务调度与压缩封装均为本项目原生实现。图标、界面及文档未使用未授权第三方素材。
