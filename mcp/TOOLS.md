# Vector Link 工具速查

客户端可添加工具前缀。参数为 JSON 对象，括号中的 ? 表示可省略。以当前 tools/list、GUI 版本和工具返回为准。响应 content 中的 text 是 JSON。先检查 JSON-RPC error 和 result.isError，再使用数据。

| 最低权限 | 工具 | 参数和用途 |
| --- | --- | --- |
| L0 | vl_get_ui_state | 空对象。版本、权限、页面、采集、订阅和客户端自报的 agent、model。 |
| L0 | vl_get_status | 空对象。USB、缓存模式与故障、采集、扫频、丢样。 |
| L0 | vl_get_parameters | ids?，省略取目录，传十进制数组取设备值。 |
| L0 | vl_get_mode_fields | mode，取可编辑字段、精度和约束。 |
| L0 | vl_get_channels | 空对象。取物理及数学通道 key。 |
| L0 | vl_query_waveform | channels?、start?、end?（绝对秒）、max_points?（0–128）。最近 60 秒绘图历史。 |
| L0 | vl_get_bode | points? 布尔值，读取已有结果。 |
| L0 | vl_report_diagnosis | summary、evidence?、agent?、model?，回传本轮操作结果或诊断。身份未知则省略。 |
| L1 | vl_navigate | page 为 firmware、parameters、debug、analysis 或 settings，tab?。 |
| L1 | vl_set_debug_tab | tab 为六个调试模式之一，仅切页。 |
| L1 | vl_focus_parameter | id，定位编辑器。 |
| L1 | vl_set_ai_panel | open 布尔值，展开或收起助手。 |
| L1 | vl_configure_channels | action 为 add、remove 或 replace，channels 为物理 key 数组。 |
| L1 | vl_start_stream | channels?，追加物理通道并显示调试波形。 |
| L1 | vl_stop_stream | 空对象，暂停采集，保留历史。 |
| L1 | vl_get_telemetry | channels、duration_ms?（100–10000），获取新统计量并恢复原采集。 |
| L1 | vl_set_viewport | span_s?、auto_scale?，暂停时可给 start 和 end。 |
| L1 | vl_manage_math_channel | action 为 create、edit、show、hide 或 delete。已有通道传 key。按需给 name、unit、axis、right、expression、color。含空格变量用方括号。 |
| L1 | vl_set_channel_style | key 和 name 或 color（#RRGGBB），保持 key。 |
| L1 | vl_propose_parameters | id、before、value、reason，提交单个增益建议。 |
| L2 | vl_set_mode_parameter | mode、field、value，按 UI 单位写入并校验。 |
| L2 | vl_set_current_ref | amps，电流给定快捷入口。 |
| L2 | vl_request_run | mode，使用页面参数直接发起。 |
| L2 | vl_stop_run | target 为 motor 或 sweep。先查当前任务，随后复查状态。 |

## 模式和字段

| mode | 可编辑字段 |
|---|---|
| current | Current Ref, Id Kp, Id Ki, Iq Kp, Iq Ki, Current Bandwidth, Sensorless Enable |
| speed | Speed Ref, Speed Kp, Speed Ki, Ramp Enable, Speed Acc, Speed Dec, Current Output Limit, Sensorless Enable |
| position | Pos Ref, Pos Zero Point, Speed Kp, Speed Ki, Pos Kp, Pos Kd, Pos Acc, Pos Dec, Current Output Limit, Speed Output Limit |
| motor_identification | Calib Current, Max Calib Duty |
| encoder_calibration | Calib Current |
| anticogging_calibration | Calib Current, Speed Kp, Speed Ki |
| sweep_id | Id Ref dc, Id Ref sin, Current Start Freq, Current End Freq, Current Points, Current Settle Periods, Current Integ Periods |
| sweep_iq | Iq Ref dc, Iq Ref sin, Current Start Freq, Current End Freq, Current Points, Current Settle Periods, Current Integ Periods |
| sweep_speed | Speed Ref dc, Speed Ref sin, Speed Start Freq, Speed End Freq, Speed Points, Speed Settle Periods, Speed Integ Periods |

辨识和校准共享 Calib Current。Id、Iq 扫频共享频率、点数和周期参数。开关取 0 或 1。动态限制须另读 limit_id 指向的当前值。字段列表不代表设备实际值。操作前阅读 SAFETY.md。
