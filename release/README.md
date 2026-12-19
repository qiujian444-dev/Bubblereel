# Bubblereel 预编译发布版

这里存放本机 MSVC 构建、可直接下载运行的 Windows x64 单文件成品。下载后不需要解压或安装，也不需要另装 .NET、Python 或运行库。

## 当前版本：v1.0.1（Windows 10/11 x64）

| 项目 | 内容 |
| --- | --- |
| 下载文件 | [Bubblereel-v1.0.1-windows-x64.exe](Bubblereel-v1.0.1-windows-x64.exe) |
| 大小 | 29,967,872 字节（28.58 MiB） |
| SHA-256 | `C3FDED2E64DF65721B12322FA3DC52087DF7491479FC559C6F5FCE90F951D7A9` |
| 程序内版本 | `大肥鱼录屏 1.0.1 · FFmpeg 9.1-essentials` |
| 签名状态 | 未做商业代码签名 |

发布文件使用英文品牌名 `Bubblereel`；exe 内部的界面标题、进程版本、默认保存目录名及便携配置文件仍为「大肥鱼录屏」，程序行为没有改动。保存到本地后可自行重命名 exe。

## 下载与校验

在 GitHub 上打开上表的下载文件，点击 **Download raw file / 下载原始文件**，或者在仓库根目录执行：

```powershell
Invoke-WebRequest -Uri 'https://github.com/qiujian444-dev/Bubblereel/raw/refs/heads/main/release/Bubblereel-v1.0.1-windows-x64.exe' -OutFile '.\Bubblereel-v1.0.1-windows-x64.exe'
Get-FileHash -Algorithm SHA256 -LiteralPath '.\Bubblereel-v1.0.1-windows-x64.exe'
```

下载后的摘要必须与上表 SHA-256 完全一致。仓库根目录的 [README](../README.md#直接下载运行) 也给出直接下载入口；同目录的 [SHA256SUMS.txt](SHA256SUMS.txt) 使用 GNU `sha256sum` 兼容格式（`<摘要> *<文件名>`），列出本目录全部带版本号的发布 exe。

## 运行说明

1. 双击下载的 exe；不需要管理员权限，不需要安装。
2. 在「录制屏幕」页选好窗口、区域或全屏，以及格式、画质、声音和时长，点「开始录制」。默认 `F9` 开始 / 停止，`F10` 暂停 / 继续。
3. 完成录制后可在结果卡打开视频或所在文件夹；要缩小体积时到「压缩视频」页选择预设。

首次开始录制或压缩时，程序会把内嵌的 FFmpeg 引擎释放到 `%LOCALAPPDATA%\DaFeiYuRecorder\engine\ffmpeg-9.1-essentials.exe`（约 105.5 MiB，只需一次，之后复用）。exe 所在目录可写且已有 `大肥鱼录屏.ini` 时使用同目录便携配置；否则设置和诊断日志放在 `%LOCALAPPDATA%\DaFeiYuRecorder\`。

程序没有商业代码签名，Windows SmartScreen 可能在首次运行时显示提示。请确认下载来源并核对 SHA-256；也可审计源码后自行构建。

## v1.0.1 修复与已测边界

- 本版修复 v1.0.0 的定时录制超时、画面追帧与收尾卡住问题：实时阶段写本地视频与独立 PCM/WAV，收尾再无损复制视频并封装音轨；定时录制按有效时钟固定帧槽输出，暂停冻结画面和音频的有效时间轴。
- 最终成品已做八项 CLI 媒体回归（MP4/MKV/MOV/WebM/AVI、有音/静音、30/60 FPS、画质档）、真实系统热键驱动的可见 GUI 暂停/恢复/手动停止（含左右声道实测）以及源窗口最小化/改尺寸/关闭自动保存。完整结果和工具限制见 [测试与验收报告](../docs/TEST_REPORT.md)。
- **保时长不等于恒流畅**：30 FPS 回归样本输出固定的 90 帧 / 3.000 s（AVI 容器取整后解码为 91 帧 / 3.033 s）；4 s / 60 FPS 样本虽输出 240 帧 / 4.000 s，实际只有 131 个新帧，其余为补帧。重度过载时仍可能出现画面重复、卡顿；高帧率或高码率请先在目标机器试录。
- 仓库中的发布 exe 是已验收成品的**逐字节副本**，从构建目录 `dist/` 复制为英文下载名，没有重新编译或修改二进制；发布前后 SHA-256 相同。应用源码和默认界面仍面向中文用户，详细用法与边界见 [根目录 README](../README.md)。

## v1.0.0 历史发布

v1.0.0 的 29,945,344 字节成品已由 v1.0.1 取代，未作为推荐下载放入本目录；其归档摘要和验收数据保留在 [测试报告](../docs/TEST_REPORT.md)。请使用当前 v1.0.1。

## 从源码重新生成发布文件

在仓库根目录执行完整构建并发布：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Release
```

普通构建只写 `dist\大肥鱼录屏.exe`；加 `-Release` 时，[发布脚本](../tools/publish_release.ps1) 从 [应用清单](../src/app.manifest) 读取 `x.y.z` 版本号，将成品复制并校验到 `release/Bubblereel-v<版本>-windows-x64.exe`，随后刷新 `release/SHA256SUMS.txt`。本目录的 exe 随仓库版本化，`dist/`、`build/` 与本机缓存不入库。

## 第三方组件与许可

- 发布 exe 内嵌 **FFmpeg 9.1-essentials**（含 libx264、libvpx、libopus、libmp3lame 等组件），许可为 GNU GPL v3；许可全文见 [FFmpeg-GPLv3.txt](../docs/licenses/FFmpeg-GPLv3.txt)。本程序的应用源码随仓库公开；若再次分发该二进制或将其用于商业发布，请遵守 FFmpeg 及各编解码器的 GPL 等相关许可义务。
- **LZMA SDK**（Igor Pavlov）：只使用公有领域的 LZMA 解码核心，许可见 [third_party/lzma](../src/third_party/lzma/)。
