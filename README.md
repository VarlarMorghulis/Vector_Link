# Vector Link

Vector Mini 电机调试上位机，支持 USB CDC 参数管理、实时波形、扫频分析和固件更新。

## AI Agent 接入

启动 Vector_Link.exe，在设置中启用「外部 AI 接入（MCP）」，将「复制 AI 安装指令」的内容粘贴给支持本机 stdio MCP 的客户端。首次测试仅检查权限和连接。对话在外部 Agent 进行，侧栏显示独占连接、权限、操作结果和回传的诊断。

- [AI Kit 和安装步骤](mcp/INSTALL.md)
- [面向 Agent 的使用技能](mcp/SKILL.md)
- [操作权限与安全边界](mcp/SAFETY.md)
- [外部 Agent 与自定义通道](docs/ai-and-math.md)
- [客户端兼容性与验证范围](docs/agent-compatibility.md)

## 构建

使用 Qt 6.5、MinGW 和 CMake 构建 Vector_Link。启用 BUILD_TESTING 后可运行 CTest。Windows 单文件发布使用 scripts/package_single_exe.ps1，打包前先构建 Release。
