# 安装与升级

Vector Link 负责连接 USB 设备，对话在外部 Agent 中进行。无需在上位机填写 API Key，也无需额外安装 Python、Node 或后台服务。

## 快速接入

1. **启用接入**　将 Vector_Link.exe 放在固定、可写的目录。只打开一个上位机，在「设置 → 外部 AI 接入（MCP）」启用接入，允许本机 Agent 访问，核对权限为 L0。
2. **配置客户端**　点击「复制 AI 安装指令」，粘贴给本机 Agent。完成后按客户端提示重新加载 MCP 服务或新建会话。
3. **只读验证**　请 Agent 只查询界面权限与 USB 连接状态。未连接下位机也可以验证上位机是否可达。验证期间不要写入参数、启动电机、扫频、切换权限或采集。

## 手动配置

点击「复制配置」，优先使用客户端的 MCP 管理功能。参照 examples 仅合并同名服务，保留现有配置和审批策略。不同客户端和 IDE 的配置作用域可能独立。

| 配置项 | 填写内容 |
| --- | --- |
| 服务名 | vector-link |
| 传输方式 | stdio |
| command | 外层 Vector_Link.exe 的绝对路径。不要使用解压目录、快捷方式或拼接的命令字符串。 |
| args | 单个参数 --mcp |

Antigravity CLI 可先运行 agy mcp list，再用 agy mcp add vector-link -- "D:\\Apps\\Vector_Link.exe" --mcp。请换成实际路径。

验证时先检查 initialize、notifications/initialized 和 tools/list。只调用 vl_get_ui_state 和 vl_get_status，报告 GUI version、permission_level 和 connected。

## 离线安装技能

需要安装技能时，将本目录内容复制到客户端识别的技能目录下名为 vector-link 的子目录，确保 SKILL.md 在其根部。也可直接阅读 Markdown 或 MCP 资源 vector-link://guide/SKILL.md、INSTALL.md、TOOLS.md、SAFETY.md（均使用相同 URI 前缀）。不要覆盖本地定制。

使用设置页的「导出 AI Kit」或运行外层 EXE，传入两个独立参数 `--export-ai-kit` 和一个不存在的绝对 ZIP 路径。命令行导出不启动 GUI、不覆盖文件。请等待进程退出，返回码 0 表示导出成功。

解压后可选用 `mcp/scripts/install.ps1`。指定 `-Executable` 为外层 EXE 的绝对路径。它只输出通用 JSON 配置，供客户端合并。若同时指定 `-SkillRoot` 为客户端的技能父目录，还会新建 vector-link 使用技能。已存在的技能会保留。脚本不修改客户端配置，不需要管理员权限。

## 独占连接与切换

握手和工具发现不会占用上位机。第一个有效工具请求获得独占连接。浅绿色「已连接」表示持有独占连接，USB 状态需另查。优先使用客户端原生 MCP 工具。同一任务尽量复用一个 stdio 进程，避免每次调用后退出。短连接结束立即释放占用，浅绿色「最近访问」保留 60 秒，仅表示已断开的访问记录。其他客户端收到 CLIENT_BUSY 时立即停止，不要自动重试或抢占。切换时先结束旧任务，在侧栏或设置中点击连接状态右侧的深绿色圆形按钮断开，再让目标客户端查询状态。退出桥接进程也会释放连接。断开客户端不会停止采集或电机。

独占单位是 stdio 连接。共用进程的多个对话只有在客户端持续提供不同会话标识时才能区分。客户端可用 tools/call 的 _meta.sessionId 或 _meta.threadId 传递稳定会话标识。模型名来自客户端的 clientInfo.model、_meta.model 或结论中的 model，未提供时显示「未上报」。身份信息仅供展示，不用于授权。

## 升级与排查

- 无工具时检查路径、参数、客户端本机 stdio 支持、审批和进程重载。纯远程客户端不能直接启动本机 EXE。
- 工具存在但 unavailable 时核对 GUI 和 AI 开关、Windows 用户、是否有多个实例。若状态显示未连接，核对 USB 和 GUI 中的端口，勿猜测 COM 号。
- 同路径替换外层 EXE 后重启 MCP 客户端即可加载新工具。旧配置若含 Vector_Link_Package 下的哈希目录，或移动了 EXE，需重新复制安装指令并更新同名项一次。不要强杀控制电机的进程。
- 移除时仅删除该服务和自行安装的技能，按需关闭 GUI 接入。关闭接入不会停机。
