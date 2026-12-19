# Vector Link

Vector Mini 电机调试上位机。通过 USB 配置驱动器、观察实时波形、分析电流环和速度环，也可以离线体验。

**[下载 Windows x64 版](https://github.com/VarlarMorghulis/Vector_Link/releases/latest)** · [快速上手](docs/getting-started.md) · [源码构建](docs/build.md) · [更新日志](CHANGELOG.md)

![离线演示中同步显示三相电流、速度给定与反馈、机械位置](docs/images/waveform.png)

## 第一次使用

下载并运行 `Vector_Link.exe`，无需另装 Qt。

- **没有驱动器**　左上角选择「离线演示」，点击旁边的连接图标。六通道波形会自动开始，再次点击即可退出。
- **连接 Vector Mini**　用 USB 数据线连接驱动器，选择 `Vector-COMx` 并连接。先点「读取全部参数」，核对电机、编码器和限值。

## 查看环路响应

在演示模式下进入「分析」，选择 Current Test 或 Speed Test，点击左下角的运行按钮。可查看 Bode 图、闭环带宽和相位裕度，也可导出 CSV。

![离线电流环扫频结果，数据来自演示模型](docs/images/sweep.png)

两图均为模拟数据。实机运行、辨识、校准或扫频前，请确认设备和负载允许动作。

[数学通道与外部 AI](docs/ai-and-math.md) · [MCP 接入](mcp/INSTALL.md) · [操作权限](mcp/SAFETY.md) · [GPLv3](LICENSE)
