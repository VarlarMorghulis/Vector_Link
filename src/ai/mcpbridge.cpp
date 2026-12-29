#include "mcpbridge.h"
#include "modefields.h"
#include "aipolicy.h"
#include <QFileInfo>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <QRegularExpression>
#include <cstdio>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#include <io.h>
#include <fcntl.h>
#endif

namespace
{
constexpr int maxMessage = 65536;

QString endpoint()
{
    return qEnvironmentVariable("VECTOR_LINK_PIPE", QStringLiteral("VectorMini.VectorLink.MCP.v1"));
}

QByteArray line(const QJsonObject &obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n'; }

const QStringList guides { "SKILL.md", "INSTALL.md", "TOOLS.md", "SAFETY.md" };
QString uri(const QString &name) { return "vector-link://guide/" + name; }
}

QJsonArray McpServer::catalog()
{
    QJsonArray result;
    auto add = [&](QString name, QString desc, QJsonObject fields = {}, QJsonArray required = {}) {
        QJsonObject schema { { "type", "object" }, { "properties", fields },
            { "additionalProperties", false } };
        if (!required.isEmpty())
            schema.insert("required", required);
        const auto tool = "vl_" + name;
        const int level = AiPolicy::required(tool);
        const bool read = level == AiPolicy::ReadOnly && name != "report_diagnosis";
        const QJsonObject annotations { { "readOnlyHint", read }, { "openWorldHint", false },
            { "destructiveHint", level == AiPolicy::Run || name == "manage_math_channel" } };
        result.append(QJsonObject { { "name", tool }, { "description", QString("L%1 · ").arg(level) + desc },
            { "inputSchema", schema }, { "annotations", annotations } });
    };
    const QJsonObject number { { "type", "number" } }, text { { "type", "string" }, { "maxLength", 1500 } };
    const QJsonObject id { { "type", "integer" }, { "minimum", 0 }, { "maximum", 65535 } };
    add("get_status", "Read USB connection, cached mode, fault and stream counters. Disconnected or stale data cannot establish motor safety.");
    add("get_parameters", "Read device parameters by decimal ID. Omit ids to list catalog.",
        { { "ids",
            QJsonObject { { "type", "array" }, { "items", id }, { "minItems", 1 }, { "maxItems", 16 } } } });
    add("get_channels", "Physical and math wave channels. Use keys for queries.");
    add("query_waveform",
        "Statistics for last 60 s of plotted data. Optional absolute seconds and sampled points.",
        { { "channels", QJsonObject { { "type", "array" }, { "items", text }, { "maxItems", 16 } } },
            { "start", number }, { "end", number },
            { "max_points", QJsonObject { { "type", "integer" }, { "minimum", 0 }, { "maximum", 128 } } } });
    add("get_bode", "Existing sweep metrics, optional measured points.",
        { { "points", QJsonObject { { "type", "boolean" } } } });
    add("report_diagnosis", "Finish a Vector Link task by posting its final outcome or diagnosis to the sidebar. "
        "Give evidence and optional current agent/model names only if known. Never send credentials or private reasoning.",
        { { "summary", text }, { "evidence", text }, { "agent", text }, { "model", text } }, { "summary" });
    add("propose_parameters",
        "Suggest one gain for manual review. Supply the current device value as before. Never writes.",
        { { "id", id }, { "before", number }, { "value", number }, { "reason", text } },
        { "id", "before", "value", "reason" });
    auto options = [](QJsonArray values) { return QJsonObject { { "type", "string" }, { "enum", values } }; };
    const QJsonObject boolean { { "type", "boolean" } };
    const QJsonObject keys { { "type", "array" }, { "items", text }, { "minItems", 1 }, { "maxItems", 8 } };
    add("get_ui_state", "Check first. Returns GUI version, permission_level, page, tab, stream and subscriptions.");
    add("navigate", "Switch GUI only. For waveforms use debug. No motor mode change.",
        { { "page", options({ "firmware", "parameters", "debug", "analysis", "settings" }) },
            { "tab", text } },
        { "page" });
    add("set_debug_tab", "Select a debug tab only. Does not start a motor.",
        { { "tab",
            options({ "current", "speed", "position", "motor_identification", "encoder_calibration",
                "anticogging_calibration" }) } },
        { "tab" });
    add("request_run",
        "Explicit user requests only. Start with current UI settings without a confirmation dialog. "
        "The motor may move. Never retry automatically.",
        { { "mode",
            options({ "current", "speed", "position", "motor_identification", "encoder_calibration",
                "anticogging_calibration", "sweep_id", "sweep_iq", "sweep_speed" }) } },
        { "mode" });
    const auto modeList = options(QJsonArray::fromStringList(ModeFields::modes()));
    add("get_mode_fields",
        "List supported field names, units, decimals and dynamic limits for one debug or sweep mode. Use "
        "exact names for assignments.",
        { { "mode", modeList } }, { "mode" });
    add("set_mode_parameter",
        "Directly write RAM for one editable field of a debug or sweep mode. Use "
        "vl_get_mode_fields names and UI units. No start, no Flash. Only matching refs may change while "
        "running. Never retry automatically.",
        { { "mode", modeList }, { "field", text }, { "value", number } }, { "mode", "field", "value" });
    add("set_current_ref",
        "Directly set Current Ref in amperes (2 decimals) without a GUI prompt. Stopped "
        "or current mode only. No motor start or Flash save. Never retry.",
        { { "amps", number } }, { "amps" });
    add("stop_run", "Stop a motor run or a sweep. Does not stop waveform capture.",
        { { "target", options({ "motor", "sweep" }) } }, { "target" });
    add("focus_parameter", "Locate an editor by decimal parameter ID. Never edits.", { { "id", id } },
        { "id" });
    add("set_ai_panel", "Expand or collapse assistant.", { { "open", boolean } }, { "open" });
    add("configure_channels",
        "Change displayed physical channels by exact keys. Preserves math inputs, max 8 sources.",
        { { "action", options({ "add", "remove", "replace" }) }, { "channels", keys } },
        { "action", "channels" });
    add("start_stream",
        "Show debug and start waveform acquisition, not motor movement. Optional physical keys to ADD first.",
        { { "channels", keys } });
    add("stop_stream", "Pause only waveform collection and keep plotted history.");
    add("get_telemetry",
        "Fresh physical channel or temperature stats in engineering units. Temporarily subscribe then "
        "restore stream. For "
        "current voltage use vbus. To leave display running call vl_start_stream with channels first.",
        { { "channels", keys },
            { "duration_ms",
                QJsonObject { { "type", "integer" }, { "minimum", 100 }, { "maximum", 10000 } } } },
        { "channels" });
    add("set_viewport",
        "Latest window in seconds and vertical auto scale. Optional start/end only on paused data.",
        { { "span_s", number }, { "auto_scale", boolean }, { "start", number }, { "end", number } });
    add("manage_math_channel",
        "Create, edit, show, hide or delete a local formula. Use key for existing. Variables with spaces use "
        "brackets.",
        { { "action", options({ "create", "edit", "show", "hide", "delete" }) }, { "key", text },
            { "name", text }, { "unit", text }, { "axis", options({ "current", "speed", "position" }) },
            { "right", boolean }, { "expression", text }, { "color", text } },
        { "action" });
    add("set_channel_style", "Set label or #RRGGBB color for physical or math channel. Stable key unchanged.",
        { { "key", text }, { "name", text }, { "color", text } }, { "key" });
    return result;
}

namespace
{
QJsonObject rpcError(QJsonValue id, int code, QString message)
{
    return { { "jsonrpc", "2.0" }, { "id", id },
        { "error", QJsonObject { { "code", code }, { "message", message } } } };
}

bool matches(const QJsonValue &value, const QJsonObject &schema)
{
    const auto type = schema.value("type").toString();
    if (type == "integer")
        return value.isDouble() && value.toInt(-1) >= schema.value("minimum").toInt()
            && value.toInt(-1) <= schema.value("maximum").toInt();
    if (type == "number")
        return value.isDouble();
    if (type == "boolean")
        return value.isBool();
    if (type == "string")
        return !value.toString().trimmed().isEmpty() && value.toString().size() <= 1500
            && (!schema.contains("enum") || schema.value("enum").toArray().contains(value));
    if (!value.isArray() || value.toArray().size() > schema.value("maxItems").toInt(16)
        || value.toArray().size() < schema.value("minItems").toInt())
        return false;
    for (const auto &v : value.toArray())
        if (!matches(v, schema.value("items").toObject()))
            return false;
    return true;
}
}

namespace
{
QString displayName(QString value)
{
    static const QRegularExpression controls(QStringLiteral("[\\p{Cc}\\p{Cf}]"));
    return value.remove(controls).simplified().left(64);
}

// Older stdio bridges did not forward initialize.clientInfo. Inspect only the
// executable names in the pipe peer's local process ancestry, never command lines.
QString localAgent(QLocalSocket *socket)
{
#ifdef Q_OS_WIN
    ULONG pid = 0;
    if (!GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &pid))
        return {};
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return {};
    QHash<DWORD, QPair<DWORD, QString>> tree;
    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            tree.insert(entry.th32ProcessID, { entry.th32ParentProcessID,
                QString::fromWCharArray(entry.szExeFile).toLower() });
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    for (int i = 0; pid && i < 6; ++i) {
        const auto item = tree.value(pid);
        const auto name = item.second;
        if (name == "cmd.exe" || name == "pwsh.exe" || name == "powershell.exe" || name == "python.exe")
            break;
        if (name == "antigravity.exe" || name == "agy.exe")
            return "Antigravity";
        if (name == "codex.exe")
            return "Codex";
        if (name == "deepseek harness.exe")
            return "DeepSeek Harness";
        pid = item.first;
    }
#else
    Q_UNUSED(socket);
#endif
    return {};
}
}

QString McpServer::clientName() const
{
    return agent.isEmpty() ? QStringLiteral("未知客户端") : agent;
}

void McpServer::clearOwner(bool remember)
{
    // A stateless client can start a fresh stdio process for every operation.
    // Keep only a display receipt. It grants no access and holds no lease.
    recent.stop();
    recentStatus.clear();
    if (remember && ownerSocket && enabled) {
        recentStatus = "最近访问 · " + clientName() + "\n已断开 · "
            + (model.isEmpty() ? QStringLiteral("等待客户端") : model);
        recent.start();
    }
    ownerSocket = nullptr;
    agent.clear();
    model.clear();
    session.clear();
    emit statusChanged();
}

void McpServer::releaseClient()
{
    if (!ownerSocket)
        return;
    auto *peer = ownerSocket;
    sockets.remove(peer);
    clearOwner();
    peer->abort();
}

QJsonObject McpServer::handle(QLocalSocket *peer, const QJsonObject &request)
{
    return dispatch(request, [&](const QString &tool, const QJsonObject &args) {
        // Claim only on a valid tool request. Idle sockets can discover tools
        // without reserving the GUI. Set ownership before entering nested Qt loops.
        const auto meta = request.value("params").toObject().value("_meta").toObject();
        QString thread = meta.value("sessionId").toString();
        if (thread.isEmpty())
            thread = meta.value("threadId").toString();
        if (thread.isEmpty())
            thread = meta.value("codex/thread-id").toString();
        if (ownerSocket && ownerSocket != peer)
            return QJsonObject { { "error", "CLIENT_BUSY: Vector Link is in use by " + clientName()
                + ". Disconnect the current client in Vector Link before switching. Do not retry." } };
        if (ownerSocket && !session.isEmpty() && thread != session)
            return QJsonObject { { "error", "CLIENT_BUSY (session): another conversation owns this client. "
                "Disconnect the current client in Vector Link before switching. Do not retry." } };

        // A release can arrive while a serial read runs a nested event loop.
        // Finish that call before allowing a new owner, even if its pipe closed.
        if (invoking)
            return QJsonObject { { "error", "CLIENT_BUSY: previous operation still in progress. Do not retry." } };
        QScopedValueRollback<bool> active(invoking, true);
        const auto info = request.value("clientInfo").toObject();
        const bool first = !ownerSocket;
        if (first) {
            ownerSocket = peer;
            recent.stop();
            recentStatus.clear();
            agent = displayName(info.value("title").toString());
            if (agent.isEmpty())
                agent = displayName(info.value("name").toString());
            if (agent.isEmpty())
                agent = localAgent(peer);
            model = displayName(info.value("model").toString());
        }
        if (!thread.isEmpty())
            session = thread;
        const auto reported = tool == "vl_report_diagnosis" ? args : QJsonObject {};
        const auto currentModel = displayName(reported.value("model").toString(meta.value("model").toString()));
        if (!currentModel.isEmpty())
            model = currentModel;
        if (agent.isEmpty())
            agent = displayName(reported.value("agent").toString());
        if (first || !currentModel.isEmpty() || reported.contains("agent"))
            emit statusChanged();
        auto answer = invoke(tool, args);
        if (tool == "vl_get_ui_state" && !answer.contains("error")) {
            answer["agent"] = clientName();
            answer["model"] = model;
        }
        return answer;
    });
}

McpServer::McpServer(QObject *owner, Handler handler)
    : QObject(owner)
    , invoke(std::move(handler))
{
    recent.setSingleShot(true);
    recent.setInterval(60000);
    connect(&recent, &QTimer::timeout, this, [this] {
        recentStatus.clear();
        emit statusChanged();
    });
    server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server, &QLocalServer::newConnection, this, [this] {
        while (auto *peer = server.nextPendingConnection()) {
            if (!enabled || sockets.size() >= 8) {
                peer->abort();
                peer->deleteLater();
                continue;
            }
            sockets.insert(peer);
            // Bound idle legacy discovery pipes and malformed requests.
            QTimer::singleShot(10000, peer, [this, peer] {
                if (ownerSocket != peer)
                    peer->abort();
            });
            peer->setReadBufferSize(maxMessage + 1);
            connect(peer, &QLocalSocket::disconnected, this, [this, peer] {
                sockets.remove(peer);
                if (ownerSocket == peer)
                    clearOwner(true);
                peer->deleteLater();
            });
            auto pump = [this, peer] {
                QPointer<QLocalSocket> alive(peer);
                while (enabled && sockets.contains(peer) && peer->canReadLine()) {
                    auto msg = QJsonDocument::fromJson(peer->readLine()).object();
                    const auto response = handle(peer, msg);
                    if (!alive || !sockets.contains(peer))
                        return;
                    if (!response.isEmpty()) {
                        auto packet = response;
                        if (ownerSocket != peer)
                            packet.insert("_closePipe", true);
                        peer->write(line(packet));
                    }
                    if (ownerSocket != peer) {
                        peer->disconnectFromServer();
                        return;
                    }
                    if (peer->bytesToWrite() > 1024 * 1024) {
                        peer->abort();
                        return;
                    }
                }
                if (peer->bytesAvailable() > maxMessage)
                    peer->abort();
            };
            connect(peer, &QLocalSocket::readyRead, this, pump);
            pump();
        }
    });
}

McpServer::~McpServer()
{
    for (auto *peer : std::as_const(sockets))
        peer->disconnect(this);
    server.close();
}

void McpServer::enable(bool on)
{
    enabled = on;
    if (on) {
        if (!server.isListening())
            server.listen(endpoint());
    } else {
        server.close();
        const auto peers = sockets;
        sockets.clear();
        for (auto *peer : peers) {
            if (peer == ownerSocket)
                ownerSocket = nullptr;
            peer->abort();
        }
        clearOwner();
        return;
    }
    emit statusChanged();
}

QString McpServer::status() const
{
    if (!enabled)
        return QStringLiteral("未启用");
    if (!server.isListening())
        return QStringLiteral("服务启动失败");
    if (recentlyActive())
        return recentStatus;
    if (!hasClient())
        return QStringLiteral("等待客户端");
    return QStringLiteral("已连接 · ") + clientName() + QStringLiteral("\n模型 · ")
        + (model.isEmpty() ? QStringLiteral("未上报") : model);
}

QString McpServer::executable()
{
    const QFileInfo outer(qEnvironmentVariable("VECTOR_LINK_LAUNCHER_EXE"));
    if (outer.isAbsolute() && outer.isFile() && outer.isExecutable())
        return QDir::toNativeSeparators(outer.absoluteFilePath());
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

QString McpServer::installPrompt()
{
    return QStringLiteral(
        "请在当前 AI 客户端为当前用户配置 Vector Link MCP（Windows，本地 stdio）。\n"
        "服务名 vector-link，command 为下列绝对路径，args 仅含一个参数 --mcp。路径按字面值处理，不拼接 shell 命令。\n"
        "%1\n"
        "先检查已有配置，按客户端实际格式合并，仅新增或更新同名项，保留其他服务、权限和环境变量。"
        "若路径相同则无需重复添加。旧的 Vector_Link_Package 哈希路径应替换为上面的稳定路径。"
        "不要另装运行时或启动第二个 GUI。需要重载时说明步骤，不能访问配置时给出可直接合并的片段。\n"
        "读取 MCP 资源 vector-link://guide/SKILL.md 和 vector-link://guide/SAFETY.md。"
        "若客户端支持技能或无法读取资源，可用同一程序加两个独立参数 --export-ai-kit 和一个尚不存在的绝对 ZIP 路径，"
        "离线导出 AI Kit。解压后阅读 mcp/INSTALL.md，按客户端规则安装 mcp 目录中的 vector-link 使用技能，"
        "不要覆盖已有自定义技能。\n"
        "安装验证只执行握手、工具发现、文档读取和 vl_get_ui_state、vl_get_status。"
        "禁止提权、写参、启动采集、电机或扫频。分别报告工具可用性、GUI 版本和权限、USB 连接状态。"
        "遇到 CLIENT_BUSY 请停止并提示用户先断开原客户端。后续操作或诊断完成后请用 vl_report_diagnosis 回传结果及已知模型名。"
        "未连通时提示打开一个 GUI 并启用 AI 接入，不要把工具可枚举当成已连接。").arg(executable());
}

bool McpServer::exportKit(const QString &path)
{
    QFile archive(":/agent/Vector_Link_AI_Kit.zip");
    QSaveFile out(path);
    return archive.open(QIODevice::ReadOnly) && archive.size() > 0 && out.open(QIODevice::WriteOnly)
        && out.write(archive.readAll()) == archive.size() && out.commit();
}

QString McpServer::configuration()
{
    const QJsonObject app { { "command", executable() },
        { "args", QJsonArray { "--mcp" } } };
    return QString::fromUtf8(
        QJsonDocument(QJsonObject { { "mcpServers", QJsonObject { { "vector-link", app } } } }).toJson());
}

QJsonObject McpServer::dispatch(const QJsonObject &request, const Handler &handler)
{
    const auto id = request.value("id");
    const auto method = request.value("method").toString();
    if (request.value("jsonrpc") != "2.0" || method.isEmpty())
        return rpcError({}, -32600, "Invalid request");
    if (id.isUndefined())
        return {};
    const auto params = request.value("params").toObject();
    static const auto catalog = McpServer::catalog();
    QJsonObject result;
    if (method == "initialize") {
        const QString version = params.value("protocolVersion").toString();
        result = { { "protocolVersion",
                       QStringList { "2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25" }.contains(
                           version)
                           ? version
                           : QString("2025-11-25") },
            { "capabilities", QJsonObject { { "tools", QJsonObject {} }, { "resources", QJsonObject {} } } },
            { "instructions", "Read vector-link://guide/SKILL.md. Check vl_get_ui_state and vl_get_status first. "
              "One active connection only. Stop on CLIENT_BUSY. After operations or analysis, send a concise "
              "final summary via vl_report_diagnosis including agent and model if known, unless restricted by user. "
              "L2 can move hardware immediately. Only execute explicitly requested actions. Never retry writes." },
            { "serverInfo", QJsonObject { { "name", "Vector Link" }, { "version", VECTOR_LINK_VERSION } } } };
    } else if (method == "resources/list") {
        QJsonArray list;
        for (const auto &name : guides)
            list.append(QJsonObject { { "uri", uri(name) }, { "name", name }, { "mimeType", "text/markdown" } });
        result.insert("resources", list);
    } else if (method == "resources/templates/list") {
        result.insert("resourceTemplates", QJsonArray {});
    } else if (method == "resources/read") {
        const auto requested = params.value("uri").toString();
        for (const auto &name : guides) {
            if (requested != uri(name))
                continue;
            QFile guide(":/agent/" + name);
            if (guide.open(QIODevice::ReadOnly))
                result.insert("contents", QJsonArray { QJsonObject { { "uri", requested },
                    { "mimeType", "text/markdown" }, { "text", QString::fromUtf8(guide.readAll()) } } });
        }
        if (result.isEmpty())
            return rpcError(id, -32002, "Resource not found");
    } else if (method == "tools/list")
        result.insert("tools", catalog);
    else if (method == "tools/call") {
        const auto name = params.value("name").toString();
        QJsonObject schema;
        for (const auto &tool : catalog)
            if (tool.toObject().value("name") == name)
                schema = tool.toObject().value("inputSchema").toObject();
        if (schema.isEmpty())
            return rpcError(id, -32602, "Unknown tool");
        const auto args = params.value("arguments").toObject();
        if (params.contains("arguments") && !params.value("arguments").isObject())
            return rpcError(id, -32602, "Invalid arguments");
        for (const auto &key : schema.value("required").toArray())
            if (!args.contains(key.toString()))
                return rpcError(id, -32602, "Missing " + key.toString());
        const auto fields = schema.value("properties").toObject();
        for (auto it = args.begin(); it != args.end(); ++it)
            if (!fields.contains(it.key()) || !matches(it.value(), fields.value(it.key()).toObject()))
                return rpcError(id, -32602, "Invalid " + it.key());
        if (!handler)
            return rpcError(id, -32603, "No active handler");
        const auto answer = handler(name, args);
        result = { { "isError", answer.contains("error") },
            { "content",
                QJsonArray { QJsonObject {
                    { "type", "text" }, { "text", QString::fromUtf8(line(answer).trimmed()) } } } } };
    } else if (method != "ping")
        return rpcError(id, -32601, "Method not found");
    return { { "jsonrpc", "2.0" }, { "id", id }, { "result", result } };
}

int McpServer::stdio()
{
#ifdef Q_OS_WIN
    // A GUI subsystem executable can inherit redirected handles without CRT streams.
    const int in = _open_osfhandle(intptr_t(GetStdHandle(STD_INPUT_HANDLE)), _O_RDONLY | _O_BINARY);
    const int out = _open_osfhandle(intptr_t(GetStdHandle(STD_OUTPUT_HANDLE)), _O_WRONLY | _O_BINARY);
    if (in < 0 || out < 0)
        return 1;
    FILE *input = _fdopen(in, "rb"), *output = _fdopen(out, "wb");
#else
    FILE *input = stdin, *output = stdout;
#endif
    if (!input || !output)
        return 1;
    QJsonObject clientInfo;
    QLocalSocket pipe;
    auto connectGui = [&] {
        if (pipe.state() != QLocalSocket::ConnectedState) {
            pipe.abort();
            pipe.connectToServer(endpoint());
            return pipe.waitForConnected(750);
        }
        return true;
    };
    char buffer[maxMessage + 2];
    while (std::fgets(buffer, sizeof(buffer), input)) {
        QByteArray bytes(buffer);
        const bool oversized = !bytes.endsWith('\n') && !std::feof(input);
        if (oversized) {
            while (!bytes.endsWith('\n') && std::fgets(buffer, sizeof(buffer), input))
                bytes = buffer;
        }
        auto msg = QJsonDocument::fromJson(bytes).object();
        const auto method = msg.value("method").toString();
        QJsonObject reply;
        if (oversized || msg.isEmpty())
            reply = rpcError({}, -32700, "Invalid JSON or message too large");
        else if (method == "tools/call" && msg.contains("id")) {
            msg.insert("clientInfo", clientInfo);
            // A long-lived stdio client may still hold the pipe from before a
            // GUI restart. Only the two connection probes are safe to replay.
            const auto tool = msg.value("params").toObject().value("name").toString();
            const bool probe = tool == "vl_get_ui_state" || tool == "vl_get_status";
            const int attempts = probe && pipe.state() == QLocalSocket::ConnectedState ? 2 : 1;
            for (int i = 0; i < attempts; ++i) {
                if (!connectGui())
                    break;
                if (pipe.write(line(msg)) > 0) {
                    pipe.flush();
                    while (!pipe.canReadLine() && pipe.waitForReadyRead(25000)) { }
                    if (pipe.canReadLine())
                        reply = QJsonDocument::fromJson(pipe.readLine()).object();
                }
                if (!reply.isEmpty())
                    break;
                pipe.abort();
            }
            if (reply.take("_closePipe").toBool())
                pipe.abort();
            if (reply.isEmpty()) {
                pipe.abort();
                reply = dispatch(msg, [](const QString &, const QJsonObject &) {
                    return QJsonObject { { "error",
                        "Vector Link unavailable. Open the GUI and enable AI access." } };
                });
            }
        } else {
            if (method == "initialize") {
                const auto info = msg.value("params").toObject().value("clientInfo").toObject();
                for (const auto &key : { "name", "title", "model" })
                    clientInfo[key] = displayName(info.value(key).toString());
                if (clientInfo.value("title").toString().isEmpty())
                    clientInfo.remove("title");
            }
            reply = dispatch(msg, {});
        }
        if (reply.isEmpty())
            continue;
        const auto encoded = line(reply);
        if (std::fwrite(encoded.constData(), 1, encoded.size(), output) != size_t(encoded.size()))
            break;
        std::fflush(output);
    }
    return 0;
}
