# Vector Link 外部 AI 与自定义通道

## 连接

打开一个上位机，在「设置 → 外部 AI 接入（MCP）」启用 AI 接入，允许本机 Agent 访问。点击「复制 AI 安装指令」粘贴给当前客户端，或使用「复制配置」合并 JSON。客户端以 stdio 启动同一 EXE 加 --mcp。升级时保持外层 EXE 位置不变，重载客户端。旧哈希路径需迁移一次。详见 [AI Kit 安装指南](../mcp/INSTALL.md)。

AI 接入默认关闭。关闭「允许本机 Agent 访问」会断开客户端，仍可在侧栏查看记录。关闭 AI 总开关会清空记录和待办建议。

在参数、调试或分析页点击右侧黑洞标志打开助手。再次点击标志、右上角的灰色箭头或按 Esc 收起。所有对话均在外部 Agent 中完成。

## 连接和反馈

灰色表示未接入。浅绿色「已连接」表示有活动连接，右侧的深绿色圆形按钮可断开客户端。短连接在进程退出时立即释放，浅绿色「最近访问」会保留 60 秒，显示已断开且没有操作按钮。手动断开或关闭服务会立即清除状态。首次有效工具调用独占上位机。其他客户端仍可读取工具目录和指南，发起工具请求时会收到 CLIENT_BUSY。切换客户端前先结束旧任务，在侧栏或设置中点击连接状态右侧的深绿色圆形按钮。断开连接不停止采集或电机。共用一个 MCP 连接且没有提供会话标识的多个对话无法单独区分。

侧栏底部右侧的扫帚按钮仅清空操作记录，保留最新反馈、诊断和待处理建议。客户端名称优先采用握手信息，缺失时尝试读取本机进程名，模型由客户端上报。未提供模型名时显示「未上报」。名称仅供参考。侧栏自动记录操作结果、采集统计和错误。最新反馈保留最近一次有效操作，状态轮询不会冲掉结论。外部对话正文不在 MCP 中传输，纯文字结论需要 Agent 调用 vl_report_diagnosis 回传。可向外部 Agent 提问：

> 读取现有电流波形，检查时间窗口和数据来源。通过 vl_report_diagnosis 回传结论及依据。不要启动电机或写参数。

## 助手权限

设置和侧栏底部的权限同步，约束当前外部 Agent，切换立即生效。L0、L1、L2 都会在重启、重新连接设备或重新启用 AI 后保留。只有从 L0 或 L1 切换到 L2 时才会显示风险提示。恢复已保存的 L2 时不会弹窗。关闭提示框不会降低权限。切换设备前请核对权限。手动操作上位机不受此设置影响。

- L0 只读访问（新用户默认）允许读取状态、参数、已有波形和扫频数据，以及提交诊断文本。实时采样需 L1。
- L1 辅助操作允许页面操作、通道配置、公式管理、波形采集及提交增益建议。设备写入仍须人工点击红色箭头。降级后清除待采纳建议。
- L2 直接控制为最高权限。选择后，外部 Agent 可直接赋值或按当前页面参数启动下列八种操作，无需逐次确认，电机可能立即转动。断连、设备未停机、故障或不能确认母线电压符合设备限制时不启动。切换页面不等于运行，关闭助手或降低权限也不会自动停机。

### L2 模式赋值

连接设备后选择 L2。在外部 Agent 输入「将电流设为 3 A」「速度设为 2 Turns/s」「位置设为 -0.125 圈」「电机辨识电流设为 2 A」「编码器校准电流设为 2 A」「Id 扫频幅值设为 0.5 A」「Iq 扫频点数设为 30」「速度环扫频终止频率设为 150 Hz」等指令。以上仅为语法示例。每次只修改一个字段，校验通过后直接写入 RAM 并回读。

- `vl_get_mode_fields` 接收下表中的 mode，列出字段、精度、单位和限值信息。实际设备值通过 `vl_get_parameters` 按 ID 读取。
- `vl_set_mode_parameter` 示例 `{"mode":"speed","field":"Speed Ref","value":2.25}`。字段名取自上述查询，按界面单位传值。开关字段使用 0 或 1。
- `vl_set_current_ref` 是电流模式 Current Ref 的快捷入口，参数为 `{"amps":3}`。它与通用接口共用权限、限流、写入和回读逻辑。
- 停机可配置所有列出的字段。运行时仅能调整当前电流、速度、位置模式自己的给定值，写入后可能立即运动。辨识、校准、扫频运行期间不能调整。禁止写入测量结果及未列出的地址。设置不会自动启动、切换电机运行模式或保存 Flash。
- 电流、速度给定同时检查界面限制和设备输出、保护限值。位置为绝对圈数。调节电流带宽会重新读取设备计算的四个增益。电机辨识和编码器校准共用 Calib Current，Id 与 Iq 共用电流扫频的频率和点数设置。写入未确认时请先核实设备值，不自动重试。

### L2 指令

| 外部 Agent 示例 | vl_request_run 的 mode |
|---|---|
| 启动电流模式 | current |
| 启动速度模式 | speed |
| 启动位置模式 | position |
| 运行参数辨识、启动 Motor Identification | motor_identification |
| 启动编码器校准 | encoder_calibration |
| 启动 Id 扫频 | sweep_id |
| 启动 Iq 扫频 | sweep_iq |
| 启动速度环扫频 | sweep_speed |

请先在调试或分析页核对本次试验参数。启动指令只接受模式名，设备预检通过后直接执行。返回 start_requested 只表示启动指令已提交，执行结果以设备状态、辨识回读和扫频结果为准。Iq 扫频需锁轴。设备预检需临时读取 vbus，通道满时请先腾出一路或勾选 vbus。

「停止扫频」和「停止电机」对应 vl_stop_run 的 target=sweep 和 target=motor。「停止采集」只停止波形流。需要停机时可直接使用原有调试或分析页的停止按钮。

## 界面与采集工具

| 工具 | 参数与行为 |
| --- | --- |
| vl_get_ui_state | 当前页面、标签、通道、时间窗与采集状态 |
| vl_navigate | page 取 firmware、parameters、debug、analysis、settings，可选 tab。调试标签 current/speed/position，分析标签 current/speed，参数标签按分组英文名填写 |
| vl_set_debug_tab | 选择调试标签，不切换电机运行模式 |
| vl_focus_parameter | 以十进制 id 定位参数编辑器 |
| vl_set_ai_panel | open 布尔值，展开或收起助手 |
| vl_configure_channels | action 取 add、remove、replace，channels 填硬件通道 key 数组。数学通道依赖也计入 8 路上限 |
| vl_start_stream / vl_stop_stream | 启动时切换调试页面，可传 channels 追加物理量。停止采集保留缓存 |
| vl_get_telemetry | channels 指定物理量，duration_ms 为 100～10000 毫秒。仅统计新收到的有效样本，结束后恢复原来的采集状态。已占满 8 路时不抢占其他通道 |
| vl_set_viewport | span_s 调整跟随时长，auto_scale 控制纵轴，暂停后可指定 start 和 end |
| vl_manage_math_channel | action 取 create、edit、show、hide 或 delete。创建需要 name、axis 和 expression，后续使用返回的 key。axis 取 current、speed、position |
| vl_set_channel_style | key 指定固定或数学通道，可更改 name 和 #RRGGBB 格式的 color |

控制接口会修改界面、采集配置及本地保存的公式。设备参数采纳仍需人手点击。查询当前读数应使用 vl_get_telemetry。vl_query_waveform 是图表缓存，注意 data_source、last_sample_age_ms 和各通道的 last_time_s。

## 工具

| 名称 | 参数和结果 |
| --- | --- |
| vl_get_status | 返回连接、缓存的模式和故障、采集和扫频状态，未连接时缓存不能代表设备 |
| vl_get_parameters | 省略 ids 返回目录。传入 1～16 个不同的十进制 ID 读取实际值，例如 Speed Kp 为 298。proposal_max 为可计算时的建议上限 |
| vl_get_channels | 获取通道 key、单位和显示状态，数学通道还包含公式 |
| vl_query_waveform | 默认查询当前可见曲线最近 60 秒的有效数据。channels 为 key 列表，start、end 是波形时间轴秒数。max_points 默认为 0，最多 128，统计量使用降采样前数据 |
| vl_get_bode | 查询现有扫频指标。points 为 true 时附频率、增益和相位序列 |
| vl_report_diagnosis | summary 为必填文本，evidence 为可选依据，可附已知的 agent、model |
| vl_propose_parameters | 单条建议包含 id、before、value、reason。before 使用返回的原始读数，value 按目录小数位填写 |

客户端不能直接提交任意参数写入，L2 可直接按页面配置启动。增益建议仅限 Id/Iq/Speed 的 Kp、Ki 和 Pos 的 Kp、Kd。即使在 L2 下，增益建议仍由用户手动采纳。点击红色箭头会立即写入 RAM，无二次确认，随后独立回读。仅在停机无故障、原值一致且无其他事务时执行。若返回未确认，先重新读取设备，不要直接重试。不会自动写 Flash。电流环建议的上限按 1500 Hz 等效带宽及设备 R、Ld、Lq 计算。该上限不保证闭环稳定，也不改变 Current Bandwidth 的 10～1000 Hz 输入范围。

## 自定义通道

在目标图的通道菜单选择 User defined，填写名称和单位，选择坐标轴和变量，最后点击 Add。可跨图选取物理量。带空格的通道名用方括号，如 `[speed ref] - [speed onboard]`。支持 `sqrt(id^2+iq^2)`、`abs`、`sin`、`cos`、`min`、`max`、`pi`、括号和四则运算。三角函数以弧度为单位。单位由用户填写，不做自动换算。

隐藏源通道仍占硬件采集名额，相同源只计一次。最多 8 路。公式保存在本机，与 AI 开关无关。缺少编码器或通道预算不足的公式暂停。无效样本不按零值计算。点击通道左侧的眼睛可快速显隐。点通道名称打开子菜单，使用 Show 切换显示，使用 Edit 修改名称和颜色。只有自定义通道提供 Delete。Color 行提供预设色和自选颜色，点击色值可以打开颜色选择器，保存后重启仍然生效。

固定通道的名称仅用于显示和 CSV 列标题。修改后，变量列表仍会标明原变量名，原有公式、硬件地址和单位保持不变。单独改名或换色保留历史采样。修改公式或左右坐标轴后，该条曲线从新采样点开始，其他历史曲线保留。
