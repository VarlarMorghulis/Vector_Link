# Vector Link 设备业务接口

每个通信端口只创建一个 [DeviceSession](../src/device/devicesession.h)。目前由 MainWindow 持有，调试、参数、波形和扫频页面共享同一个实例。新增业务模块通过构造函数接收这个实例的引用，不需要依赖 MainWindow、控件或第二个串口读取器。

## 调用约定

- 端口由调用方管理，寿命应长于会话。在端口所在的 Qt 线程内调用会话。打开和关闭端口时调用 `resetTransport()`，清除收发残留、待处理轮询及待绘样本。关闭后的界面状态由现有断连流程显式重置。
- `isOpen()` 只表示端口已打开。`available()` 还要求固件升级未占用端口。升级期间使用 `setFirmwareTransferActive(true)` 让出收发权，结束后恢复。
- `mode()`、`error()` 是本地缓存。定时轮询用 `readDeviceStatus()`，状态事件或轮询结果通过 `statusUpdated` 通知。启动和扫频前由 `confirmIdle()` 同步读取本次模式与故障，两者都返回 0 且连接和状态事件序号未变才能继续。
- 主动断开时 `stopForDisconnect()` 请求停机，依次清零电流与速度给定，最后回读模式。停机未确认和给定未确认分别报告。意外断开后的缓存清零只用于复位界面。
- 参数 ID 和单位以 [参数目录](../src/parameters/parameter_catalog.h) 为准。`readParameterValue()` 读取设备实际值。`sendParameterWrite()` 成功只代表帧已提交。`sendParameterWriteConfirmed()` 等待应答并提供设备返回值，调用方仍需检查布尔结果。写入确认不等于独立回读或 Flash 保存。
- 同步读写保留原有事件泵，等待期间可能收到状态变化。业务模块应串行发起事务，避免在信号回调中嵌套发起阻塞读写。故障触发的 `requestSetpointZero()` 会等待最外层参数事务退出，再按设备状态决定是否发送。
- `sendSweepStart()` 和 `sendSweepStop()` 只负责发送命令。试验条件检查、用户确认、切换模式和停止流程仍由现有分析页协调。结果分别订阅 `sweepConfigured`、`sweepPointReceived`、`sweepFinished`。

## 订阅波形

现有界面每 20 ms 调用一次 [WaveformStream](../src/device/waveformstream.h) 的 `publishPending()`。切换通道和导出前也会发布剩余样本。分析模块只需订阅同一个信号，不需要额外启动数据流或定时器。

```cpp
QObject::connect(&session.waveform(), &WaveformStream::batchReady, this,
                 [this](const QVector<WaveformStream::Sample> &samples,
                        const QVector<quint16> &channelIds) {
    // 第 i 列对应本批 channelIds[i]，先检查 validMask 的第 i 位。
    consumeBatch(samples, channelIds);
});
```

样本时间以秒为单位，温度独立于通道。处理数据时跳过无效位及非有限数。丢样计数是累计值，计算某个窗口的丢样量时取前后差值。不要持有回调中的引用，耗时计算应先按值保留数据再交给后台处理。无界面使用时由会话调用方定期发布批次，避免缓存持续增长。

## 边界与回归

这是应用内部接口。调用者仍负责参数权限、范围、运行条件及用户授权。MCP 路径受 [AI 权限](../mcp/SAFETY.md) 限制。离线演示用 [DemoDevice](../src/device/demodevice.h) 响应相同的协议帧，切换模式时重建整个窗口和会话。

[devicesession_test](../tests/devicesession_test.cpp) 使用内存模拟双向设备，不需要接入电机。使用 `BUILD_TESTING=ON` 构建测试目录后，运行 `ctest --preset tests` 验证设备会话和现有界面回归。
