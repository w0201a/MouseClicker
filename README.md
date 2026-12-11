# MouseClicker · 鼠标连点器

原生 C / Win32 编写的 Windows x64 鼠标连点器，中文图形界面、单 EXE 便携运行，无需额外安装应用运行时。

[下载 1.3.2](https://github.com/w0201a/MouseClicker/releases/tag/v1.3.2) · [版本区别](docs/VERSIONS.md) · [注册表路径](docs/REGISTRY.md) · [更新细则](docs/RELEASE-1.3.2.md) · [使用说明](docs/USAGE.md) · [English](README.en.md)

> **v1.3.2 单 EXE 预览版，2026-12-11 发布。** 本版从 v1.3.0 重新开发，增加登录自启、启动隐藏和当前用户设置保存。它的发布日期晚于 v1.4.0，属于普通输入路线，不提供旧实验版的驱动/窗口消息后端。用户反馈三组合计约 1000 次/秒；**每组实际 1000 次/秒、CPU ≤2% 和长期稳定性尚未验收**。详见 [版本区别](docs/VERSIONS.md) 和 [更新细则](docs/RELEASE-1.3.2.md)。

## 功能

- 仅输出鼠标左、中、右键；三组独立设置，可同时运行。
- 每组支持单键或组合绑定，包括鼠标侧键 X1/X2、键鼠组合；允许多组使用相同绑定。
- 三种触发模式：按一下切换、按住运行、绑定键加对应鼠标键。
- 清除绑定即停用该组，无绑定时不启动。
- 自定义速度/间隔、时间随机浮动、X/Y 固定偏移与随机范围；偏移点击后回位。
- 隐藏到托盘、保存本地配置、全局停止和进程级重启恢复。
- 点击“×”、Alt+F4 或“退出软件”直接退出；独立隐藏按钮与最小化继续后台运行。
- 默认分开发送按下、抬起，可切换回单个点击批量发送；高频运行期间请求 1ms 计时精度，空闲时释放。
- 顶部区分本机完整提交与 Raw Input 回读，不把内部计数当作目标接收速度。
- 开机自启与启动隐藏独立设置；程序目录只需一个 EXE，修改后的设置保存在当前 Windows 用户中。

## 下载与开始使用

在 [v1.3.2 发布页](https://github.com/w0201a/MouseClicker/releases/tag/v1.3.2) 下载 `MouseClicker.exe` 即可使用；`MouseClicker-v1.3.2-windows-x64.zip` 另带完整说明，`SHA256SUMS.txt` 用于校验。无需驱动、安装或同目录配置文件。第一次可读取旁边的同名旧 INI，迁移后配置保存在当前账号中。

公开 EXE 内置通用默认值，不含个人绑定；本地个人构建可以内嵌初始配置，哈希与公开版可能不同。之后修改的设置仍保存在当前账号中，不随复制 EXE 自动迁移。升级步骤见 [版本说明](docs/VERSIONS.md#从旧版升级)。

支持 Windows 10 1803 及更新的 64 位系统。公开发布包包含默认配置，不包含开发过程中的个人绑定或诊断日志。

| 项目 | 默认设置 |
| --- | --- |
| 左键 / 中键 / 右键 | F6 / F7 / F8 |
| 触发模式 | 按一下切换 |
| 速度 | 每组 10 次/秒 |
| 全部停止 | F12 |
| 启动状态 | 三组均停止 |
| 登录自启 / 启动隐藏 | 全新用户默认关闭 / 显示主窗口 |

“绑定键 + 鼠标”模式需要同时按住两者。例如左键组绑定 X2：只按 X2 不会启动左键连点，还需要按住左键。完整操作见 [使用说明](docs/USAGE.md)。

## 注册表与日志

| 用途 | 路径 | 值名称与类型 |
| --- | --- | --- |
| 当前用户设置 | `HKEY_CURRENT_USER\Software\MouseClicker\Restart` | `Settings`，`REG_BINARY` |
| 当前用户登录自启 | `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run` | `NativeMouseClicker.Restart`，`REG_SZ` |
| 诊断日志 | `%LOCALAPPDATA%\MouseClicker\MouseClicker.diagnostic.log` | 文件，最大约 512KiB |

自启值形如 `"D:\Tools\MouseClicker.exe" --autostart`，只在启用自启时创建。启动隐藏由个人设置中的 `start_hidden` 独立控制；三组启动后保持停止。字段单位、迁移顺序及备份方法见 [注册表说明](docs/REGISTRY.md)。

## 从源码构建

准备 PowerShell 和 Windows x64 MinGW-w64 GCC（包含 `windres.exe`）：

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe' -NoDeploy
.\package.ps1 -Version '1.3.2'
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
examples/     旧 INI 格式的默认示例，运行不依赖此文件
tests/        已有状态机检查源码
build.ps1     编译脚本
package.ps1   干净便携包与校验文件生成
```

## 许可证

本项目采用 [MIT License](LICENSE)。欢迎提交 Issue 和 Pull Request，参与方式见 [CONTRIBUTING.md](CONTRIBUTING.md)。
