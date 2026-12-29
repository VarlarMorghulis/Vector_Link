<p align="center">
  <img src="./docs/images/logo.png" alt="Vector Mini" width="400" />
</p>

# Vector Link

Vector Mini 电机驱动器的 Windows 调试工具。通过 USB 虚拟串口连接驱动器，配置电机和编码器，观察实时波形，测量电流环和速度环响应。

**[下载 Windows x64 版](https://github.com/VarlarMorghulis/Vector_Link/releases/latest)**

<p align="center">
  <img src="./docs/images/overview.png" alt="Vector Link 界面分区：设备连接、运行状态与故障、全局参数读写、功能导航、模式控制区、实时波形显示" width="720" />
</p>

## 一、连接与状态监控

用 USB Type-C 数据线连接驱动器和电脑，选择 `Vector-COMx` 并点击连接图标。连接后自动读取参数，不弹出完成提示。需要重新读取时，点击右上角的「读取全部参数」。

查看顶部的运行模式和故障码。确认显示「电机释放」和「无故障」后再调试。如有故障，先排查原因再清除。结束时先停止电机，确认电机释放后再断开连接。

## 二、固件

「固件」页自动加载内置镜像，也可导入本地 HEX 文件。核对目标芯片、起始地址和校验结果，确认电机已停止后点击「刷写」。进入 Bootloader 和重启时 USB 会短暂断开，**刷写期间请勿拔线或断电**。

<details>
<summary>查看固件选择、镜像详情与刷写进度</summary>

<p align="center">
  <img src="./docs/images/firmware.png" alt="固件选择、镜像详情与刷写进度" width="520" />
</p>

</details>

## 三、参数

电机失能后，在 **Motor** 中设置极对数，在 **Encoder** 中按接线启用 On Board 或 External，选择编码器型号和 SPI 波特率。校准后核对 Direction 和 Offset。

输入数值后按回车写入。越界时恢复上一次有效值，错误值不会下发。点击参数旁的向上箭头回读，点击问号查看说明。**「恢复默认参数」只更新界面**，核对后点击「保存全部参数」写入设备并保存到 Flash。

<details>
<summary>查看编码器、抗齿槽补偿、MTPA 和弱磁设置</summary>

<p align="center">
  <img src="./docs/images/encoder.png" alt="板载与外接编码器设置" width="470" />
</p>

无感控制与抗齿槽转矩补偿（Anticogging Enable）、MTPA/弱磁控制均不能同时启用。在 Advanced 中启用 MTPA/Field Weakening 后，若只需 MTPA，将 FW Max Current 设为 0。

<p align="center">
  <img src="./docs/images/advanced.png" alt="抗齿槽补偿、MTPA 及弱磁设置" width="420" />
</p>

</details>

## 四、调试

用标签栏两端的箭头切换模式。控制区下方的三角形按钮启动电机，方形按钮停止电机。实机辨识、校准和试运行前，确认负载和行程允许电机动作。

<details>
<summary>电机辨识、编码器校准与抗齿槽校准</summary>

1. 在 Motor Identification 中设置 Calib Current 和 Max Calib Duty，保持电机**空载**并启动辨识。电机释放后核对极对数、相电阻、d/q 轴电感和磁链。
2. 关闭 Sensorless Enable，启用待校准的编码器。在 Encoder Calibration 中保持电机**轻载**并启动校准。更换或重装编码器、磁铁，或改变电机线序后，应重新校准。
3. 确认有感速度环可稳定正反转，停止电机。保持电机**空载**，转轴可双向连续旋转。在 Anticogging Calibration 中核对主编码器、Calib Current、Speed Kp 和 Speed Ki，启动校准。八趟采集约需 67 秒。
4. 正常完成后，补偿表自动写入独立 Flash 区。确认 Map Valid 为 `valid` 后，在 Advanced 中开启 Anticogging Enable。需要上电后保持开关状态时，点击「保存全部参数」。切换主编码器或重新校准编码器后需重新建立补偿表。

<p align="center">
  <img src="./docs/images/motor-mode.png" alt="电机参数辨识" width="170" />
</p>

<p align="center">
  <img src="./docs/images/anticogging-mode.png" alt="主编码器和抗齿槽补偿表状态" width="320" />
</p>

</details>

| 控制模式 | 操作 |
| --- | --- |
| Current Mode | 调节 Current Ref，给定值和滑条范围受 Current Output Limit 限制。Current Bandwidth 可设为 10～1500 Hz，默认 100 Hz。 |
| Speed Mode | 调节 Speed Ref，给定值和滑条范围受 Speed Output Limit 限制。启用 Ramp Enable 后，用 Speed Acc 和 Speed Dec 设置加减速度。 |
| Position Mode | 电机失能时将转轴移至机械零位，点击 Pos Zero Point 旁的置零按钮。Pos Ref 为相对零点的位置，0.25 表示正向四分之一圈。无感控制不支持位置模式。 |

### 波形采集与保存

点击波形区左上角的「…」选择通道。例如勾选 `speed ref` 和 `speed external`，对比给定转速和外接编码器反馈。三个波形区合计最多 8 路。点击波形区上方的三角形按钮开始或暂停采集，点击保存图标导出 CSV。**暂停波形不会停止电机。**

<details>
<summary>查看位置置零按钮和波形工具栏</summary>

<p align="center">
  <img src="./docs/images/position-mode.png" alt="位置模式与置零按钮" width="175" />
  <img src="./docs/images/waves.png" alt="波形通道与采集工具栏" width="220" />
</p>

</details>

### AI 调试助手

在「设置 → 外部 AI 接入（MCP）」启用接入，点击「复制 AI 安装指令」并粘贴给本机 Agent。建议先用 L0 只读权限询问「当前有哪些故障？」点击调试页右侧的 AI 图标，查看最新反馈、诊断记录、参数建议和操作记录。

<details>
<summary>查看 AI 侧边栏与权限说明</summary>

<p align="center">
  <img src="./docs/images/ai-tour.png" alt="新手引导中高亮的 AI 调试侧边栏" width="640" />
</p>

底部显示当前权限。L2 允许直接启动电机，重启后仍保留。连接设备前请核对权限。[接入指南](mcp/INSTALL.md) · [权限说明](mcp/SAFETY.md) · [数学通道与外部 AI](docs/ai-and-math.md)

</details>

## 五、分析

电机失能且无故障时，选择 **Current Test** 或 **Speed Test**。Ref dc 是直流分量，Ref sin 是叠加的正弦幅值，所选通道的幅值必须大于 0。**Iq 轴扫频前务必锁定电机轴。速度环扫频时电机会转动，请确认转速和行程允许。**

点击左下角的三角形按钮开始扫频。完成后切换 Close Loop 和 Open Loop 查看伯德图，点击保存图标导出 CSV。

<p align="center">
  <img src="./docs/images/analysis-current.png" alt="电流环扫频设置与伯德图显示区域" width="660" />
</p>

<details>
<summary>扫频设置、带宽与相位裕度</summary>

| 电流环 | 速度环 |
| --- | --- |
| 用 Id/Iq Select 选择激励轴，默认 Id。按所选轴设置 Id 或 Iq 的 Ref dc 和 Ref sin。 | 设置 Speed Ref dc 和 Speed Ref sin，后者默认为 0，测试前设为正值。为避免转速过零，可让直流分量的绝对值大于交流幅值。 |

<p align="center">
  <img src="./docs/images/current-test.png" alt="电流环扫频设置" width="192" />
  <img src="./docs/images/speed-test.png" alt="速度环扫频设置" width="192" />
</p>

| 字段 | 含义 |
| --- | --- |
| Start Freq / End Freq | 起止频率（Hz），终止频率应大于起始频率。 |
| Points | 对数等间隔的频点数，含起止频点。 |
| Settle Periods / Integ Periods | 每个频点的等待周期数和积分周期数。例如 0.5 Hz 下等待 5 个周期、积分 10 个周期，共约 30 秒。 |
| Loop fc | 开环增益首次向下穿过 0 dB 的频率。 |
| Loop Bandwidth | 闭环幅值相对首个频点首次下降 3 dB 的频率。 |
| Phase Margin | 由闭环响应反推的开环相位在 fc 处加 180°。 |

结果按对数频率插值计算，切换曲线不改变结果。未找到交越点时，fc 和相位裕度显示为 `--`。闭环幅值未下降 3 dB 时，带宽显示为 `--`。分析页的 Current Loop Bandwidth 是实测结果，调试页的 Current Bandwidth 用于设置电流环增益。

</details>

## 六、典型使用流程

连接并读取参数 → 核对电机、编码器和保护设置 → 辨识电机 → 校准编码器（按需执行抗齿槽校准） → 核对并保存参数 → 选择控制模式试运行。

使用无感控制时跳过编码器校准。按需进行扫频测试。

[源码构建](docs/build.md) · [更新日志](CHANGELOG.md) · [GPLv3](LICENSE)
