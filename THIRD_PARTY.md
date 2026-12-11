# Third-party components / 第三方组件

当前 1.3.2 的构建不使用 Interception 后端，也不包含该依赖或驱动安装脚本。以下内容保留说明旧 1.4.x 实验版本的组件边界，不表示当前版需要安装驱动。版本范围见 [版本对照](docs/VERSIONS.md)。

MouseClicker 自有源码使用 MIT 许可证。可选驱动后端通过运行时动态加载上游库；**Interception 的库、驱动和安装器不属于本项目的 MIT 授权范围。**

## Interception

- 上游：[oblitum/Interception](https://github.com/oblitum/Interception)
- 使用的发布版本：[v1.0.1](https://github.com/oblitum/Interception/releases/tag/v1.0.1)，发布于 2017-05-12。
- DLL：上游 `library/x64/interception.dll`。
- 安装器：上游 `command line installer/install-interception.exe`，会安装键盘与鼠标过滤驱动，通常需要系统重启。

项目源码和 GitHub 便携 Release **不捆绑**上游 DLL、驱动、安装器或其源码。`prepare-driver.ps1` 在用户本机从上游下载原始 ZIP，并保留原包内全部许可证。适配层只声明调用所需的接口和报告布局，没有复制上游库实现；不设置输入拦截过滤器，不接管原有硬件输入队列。

上游说明采用双重许可：非商业用途描述为 LGPL 加相关二进制分发条件，商业用途另有授权选项。请直接阅读上游 README 和包内 `licenses/` 的完整文件，按实际用途获得许可。不能把 MouseClicker 的 MIT 许可证当作使用或分发上游组件的额外授权。

## 固定下载校验

| 文件 | SHA-256 |
| --- | --- |
| 上游 `Interception.zip` | `ad038963d6413055765128b0b931f6e765147c9916dba79e65d872b261f9af10` |
| x64 `interception.dll` | `ab88164c11b1b48488772d4c3bfaa4509d5b0ae9dbc5a691dc4f96f0260443c8` |
| `install-interception.exe` | `e137863a79da797f08e7a137280ff2a123809044a888fd75ce9c973198915abe` |

安装器与 DLL 本身未提供 Authenticode 签名。开发主机读取安装器内的 x64 驱动资源时，Windows 返回其签名有效，签名者为 Francisco Lopes da Silva；这不等于当前目标系统一定允许该旧驱动加载。准备和安装脚本不会关闭 Secure Boot、内存完整性或驱动签名强制检查。系统拒绝时停止安装或连接流程，使用普通后端或其他经目标系统支持的设备方案。
