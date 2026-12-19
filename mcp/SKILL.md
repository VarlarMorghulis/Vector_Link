---
name: vector-link
description: 通过 Vector Link MCP 安装和使用 Vector Mini 电机调试助手，检查 USB、设备状态与故障，读取参数和波形，分析环路、提出增益建议，在明确授权下赋值或运行。适用于上位机操作和测量，不用于开发 Qt、协议或固件代码。
---

# Vector Link

## 先判断能做什么

1. 找到名为 vector-link 的 stdio 服务和 vl_ 工具。客户端可能添加命名空间。未发现时按 [INSTALL.md](INSTALL.md) 配置。安装验证仅查询 vl_get_ui_state 和 vl_get_status。
2. 读取 GUI 版本、permission_level、connected、mode、fault、streaming 和 sweeping。服务可枚举、GUI 可达、USB 已连接是三件事。未连接时忽略设备缓存值。客户端和 GUI 版本不符时只读并重连。不要直接打开串口或启动第二个 GUI。
3. 用 [TOOLS.md](TOOLS.md) 和实时 tools/list 核对参数。L0 可读已有数据，L1 可采集并提交建议，L2 可以直接写 RAM 和运行。执行前先读 [SAFETY.md](SAFETY.md)。权限不等于授权。不要代用户升级权限、点击确认或保存 Flash。
4. 用户只问状态时到此为止。回答说明读取时间或样本年龄、数据来源、单位、异常和未验证项。收到 CLIENT_BUSY 立即停止，不自动重试，提示用户先结束旧任务并在上位机断开原客户端。
5. 完成操作、测量或分析后，在最终答复前调用一次 vl_report_diagnosis，把实际结果简明回传上位机。summary 写结论，evidence 写测量依据、限制或失败原因。可附 agent 和 model，仅填写确知的当前客户端和模型名称。不要猜测或发送密钥、内部推理、完整聊天记录。安装验证、仅查询状态、用户限定工具或禁止回传时跳过。回传失败不得重复设备操作。

## 波形和测量

- 先用 vl_get_channels 获取物理 key。查历史用 vl_query_waveform，核对 data_source、last_sample_age_ms、last_time_s 和丢样。先取摘要，需要形状时再要采样点，不从稀疏点推断峰值。
- “现在母线电压多少”用 vl_get_telemetry，channels 为 ["vbus"]，duration_ms 为 500，检查样本数和统计量。临时订阅后核对原采集状态。“打开波形并告诉我”先用 vl_start_stream 追加同一通道，再核对 streaming 和 sources，测量后按要求保留采集。最多 8 路物理源，含公式依赖。超限时先让用户选择保留项。
- 诊断跟踪误差时在同一有效时窗比较给定和反馈，注明编码器来源、稳态偏差、过冲和限幅。静态点、陈旧缓存或仅 USB 供电不能证明带载性能。先排查传感器、饱和和采样缺口。
- 已有扫频先看 vl_get_bode，区分环路与响应类型、频率覆盖、交越点和相位展开。缺交越、激励不足、削顶、保护动作或负载变化时说明局限，不从闭环幅值直接推算开环相位裕度。不要为了分析自动发起扫频。

## 参数和操作

- vl_get_parameters 省略 ids 查目录，按十进制 ID 分组回读设备值，每组 1 至 16 个不同 ID。用界面单位，速度 Turns/s、位置绝对 Turns、电流 A。勿重复换算 2π。
- 建议与写入分开。先回读原值，用 vl_propose_parameters 每次提交一个增益和依据，用户自行采纳。电流环增益上限按设备实测 R、对应轴 L 和 1500 Hz 计算，Kp 上限为 2π×1500×L(H)，Ki 上限为 2π×1500×R(Ω)。上限并非整定目标，先核对单位和测量可信度。
- 明确要求赋值才查 vl_get_mode_fields，按实际 field、unit、decimals、limit_id 和 running_adjustment 校验目标值和输出限制。一次一个字段，核实 verified 和回读值。改带宽后重读四个电流增益。定位、赋值和启动分别授权。
- 辨识、校准、运行和扫频遵守 [SAFETY.md](SAFETY.md)。超时或回读不符时停止后续动作并检查现场，严禁自动重试写入或启动。
