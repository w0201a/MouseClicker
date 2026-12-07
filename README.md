# MouseClicker · 鼠标连点器

原生 C / Win32 编写的 Windows x64 鼠标连点器，中文图形界面、单 EXE 便携运行，无需额外安装应用运行时。

[下载预览版](https://github.com/w0201a/MouseClicker/releases) · [使用说明](docs/USAGE.md) · [构建说明](docs/BUILDING.md) · [已知问题](docs/KNOWN_ISSUES.md) · [English](README.en.md)

> 当前为 **v1.4.1 预览版**，修复驱动准备/安装入口的脚本策略报错，避免重复安装已经存在的驱动。每组最高可设置 1000 次/秒，稳定期工作集上限设置为 10MiB。**实际频率、CPU ≤2% 和所有硬件下的长期稳定性尚未全部验证达标**，请先阅读已知问题。

## 功能

- 仅输出鼠标左、中、右键；三组独立设置，可同时运行。
- 每组支持单键或组合绑定，包括鼠标侧键 X1/X2、键鼠组合；允许多组使用相同绑定。
- 三种触发模式：按一下切换、按住运行、绑定键加对应鼠标键。
- 清除绑定即停用该组，无绑定时不启动。
- 自定义速度/间隔、时间随机浮动、X/Y 固定偏移与随机范围；偏移点击后回位。
- 可调按下时长，区分快速成对输出和独立按下/松开的节奏；顶部显示本机提交频率、累计与调度跳过次数。
- 隐藏到托盘、保存本地配置、全局停止和进程级重启恢复。
- 点击“×”、Alt+F4 或“退出软件”直接退出；独立隐藏按钮与最小化继续后台运行。
- 输出接口可在普通 SendInput 和可选 Interception 驱动之间切换；驱动状态与鼠标设备单独显示，安装和许可见 [驱动说明](docs/DRIVER.md)。

## 下载与开始使用

在 [Releases](https://github.com/w0201a/MouseClicker/releases) 下载 `MouseClicker-v1.4.1-windows-x64.zip`，解压到可写目录，运行 `MouseClicker.exe`。普通模式不需驱动；首次使用驱动模式时，先运行 `prepare-driver.cmd`，再运行 `install-driver.cmd` 并重启。已经安装并重启后，只需检测连接，不必重复安装。也可单独下载 EXE，它会使用内置默认设置。

支持 Windows 10 1803 及更新的 64 位系统。公开发布包包含默认配置，不包含开发过程中的个人绑定或诊断日志。

| 项目 | 默认设置 |
| --- | --- |
| 左键 / 中键 / 右键 | F6 / F7 / F8 |
| 触发模式 | 按一下切换 |
| 速度 | 每组 10 次/秒 |
| 全部停止 | F12 |
| 启动状态 | 三组均停止 |

“绑定键 + 鼠标”模式需要同时按住两者。例如左键组绑定 X2：只按 X2 不会启动左键连点，还需要按住左键。完整操作见 [使用说明](docs/USAGE.md)。

## 可选驱动增强

底部“输出接口”可选择驱动模式。依赖从上游单独下载，准备脚本核对固定 SHA-256，再按说明安装与重启；公开源码和便携包不捆绑第三方二进制。程序只有在库、驱动上下文和鼠标设备都可连接时才显示接口已连接，未就绪时阻止驱动模式启动。

驱动通过系统鼠标设备路径提交报告，**不等于真实 USB 鼠标固件，不保证被所有目标程序接受，也不承诺绕过限制**。上游许可独立于项目 MIT 许可证，商业用途尤其需要阅读上游条款。见 [驱动安装与使用](docs/DRIVER.md) 和 [第三方说明](THIRD_PARTY.md)。

## 从源码构建

准备 PowerShell 和 Windows x64 MinGW-w64 GCC（包含 `windres.exe`）：

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe' -NoDeploy
.\package.ps1 -Version '1.4.1'
```

构建脚本也支持从 PATH 或 `CC` 查找编译器。`artifacts/release` 下会生成干净的便携包、独立 EXE 和 SHA-256 校验文件。详细步骤见 [构建说明](docs/BUILDING.md)。

GitHub Actions 在 Windows 上编译并上传构建产物，不启动连点器或向桌面注入输入。编译通过不代表已经完成真实鼠标和长期稳定性验证。

## 当前边界

- 1000 次/秒是配置上限，不能当作已达到的输出速度。
- 工作集上限设置为 10MiB；启动和编辑允许临时超限，实际峰值仍需测量。
- CPU 始终低于 2% 尚无保证，旧版测试出现过超限。
- 侧键接收已提供多通道，但鼠标驱动重映射、目标程序权限和输入限制仍可能影响行为。
- “重启恢复”会保存设置并重新初始化整个进程；恢复后从停止状态开始。

查看 [已知问题](docs/KNOWN_ISSUES.md) 和 [更新记录](CHANGELOG.md)。遇到故障可通过 [Issues](https://github.com/w0201a/MouseClicker/issues) 按模板反馈，不要上传个人配置或内存快照。

## 项目结构

```text
src/          连点状态机、输入监听与原生图形界面
assets/       图标、Windows 资源和应用清单
docs/         使用、构建与已知问题说明
examples/     可公开分发的默认配置
tests/        已有状态机检查源码
build.ps1     编译脚本
package.ps1   干净便携包与校验文件生成
prepare-driver.cmd 可选驱动依赖的准备入口
prepare-driver.ps1  下载与哈希核对实现
install-driver.cmd 管理员安装入口（不自动重启）
```

## 许可证

本项目自有源码采用 [MIT License](LICENSE)，可选驱动组件另受 [上游许可](THIRD_PARTY.md) 约束。欢迎提交 Issue 和 Pull Request，参与方式见 [CONTRIBUTING.md](CONTRIBUTING.md)。
