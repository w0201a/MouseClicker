# 从源码构建

## 环境

- Windows x64。
- PowerShell，推荐 PowerShell 7。
- Windows x64 MinGW-w64 GCC 和同目录的 `windres.exe`。

可以使用 [MSYS2 UCRT64](https://www.msys2.org/) 提供的工具链。在 MSYS2 UCRT64 终端安装：

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-binutils
```

程序直接使用 Win32/GDI，不需要 Qt、Electron 或 .NET。工具链只在构建时需要，不随便携版分发。

## 编译

在项目根目录的 PowerShell 中执行：

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe'
```

也可以把 `gcc.exe` 所在目录加入 PATH，直接执行：

```powershell
.\build.ps1
```

脚本依次使用 `-Compiler` 参数、`CC` 环境变量、PATH 和常见本地工具链目录。`CC` 应是编译器可执行文件或命令名，不包含额外编译参数。只接受 Windows x64 MinGW 目标，并要求同目录存在 `windres.exe`。

构建结果：

| 路径 | 内容 |
| --- | --- |
| `artifacts/MouseClicker.exe` | 本次编译产物 |
| `dist/鼠标连点器.exe` | 默认复制的本地便携程序 |
| `artifacts/MouseClicker.map` | 本地链接映射，默认不提交 |

使用 `-NoDeploy` 只生成 `artifacts` 下的产物，避免替换正在使用的程序：

```powershell
.\build.ps1 -Compiler 'C:\msys64\ucrt64\bin\gcc.exe' -NoDeploy
```

脚本启用严格编译警告和尺寸优化。编译成功只代表构建通过，不代表真实鼠标、目标程序和长时间运行已经验证。

## 打包发布

```powershell
.\build.ps1 -NoDeploy
.\package.ps1 -Version '1.3.2'
```

`artifacts/release` 下生成便携 ZIP、独立的 `MouseClicker.exe` 和 `SHA256SUMS.txt`。默认配置已内置，ZIP 不再包含运行必需的 INI；另含许可证、README、使用说明和已知限制。打包明确列出文件，不包含诊断日志、内存快照或其他本地构建文件。

重复打包同一输出文件时脚本会停止，避免覆盖旧包；可以指定新的输出目录：

```powershell
.\package.ps1 -Version '1.3.2' -OutputDirectory '.\artifacts\release-local'
```

## 个人初始配置

只在本地个人构建中，可把选定旧配置作为 RCDATA 资源嵌入 EXE：

```powershell
.\build.ps1 -NoDeploy -EmbeddedSettings 'H:\path\鼠标连点器.ini'
```

这只是初始配置，不是让运行中的程序改写 EXE；后续参数保存到当前用户注册表。普通构建不传该参数，使用源码中的默认值。公共包必须使用未内嵌个人设置的构建；不要将带个人绑定的 EXE 当作默认公开包。

## 检查与 CI

默认构建和 GitHub Actions 只编译，不运行连点器或注入桌面输入。GitHub Actions 会上传可下载的便携构建产物。

已有状态机检查可显式执行：

```powershell
.\build.ps1 -Test -NoDeploy
```

它不覆盖实际硬件、所有输入通道、性能上限和长时间稳定性。当前开源发布未重新执行这些检查；历史数字不作为当前版验证记录。
