# 在 Windows 上构建 Vector Link

## 用 Qt Creator 打开

已验证的组合为 Qt 6.5.3、MinGW 11.2 x64、CMake 3.28 和 Ninja。使用 Qt 安装程序时勾选 **Qt Serial Port** 和匹配的 MinGW 工具链。工程要求 Qt 6.5 及以上、CMake 3.22 及以上和 C++17。

用 Qt Creator 打开仓库根目录的 `CMakeLists.txt`，选择 Desktop Qt 6 MinGW 64-bit Kit，构建并运行 `Vector_Link`。无需连接驱动器，选择「离线演示」即可试用。

项目树中只有 `Vector_Link` 是主程序。`VectorLinkCore` 包含设备通信和数据处理，`VectorLinkUI` 包含界面及资源，`QCustomPlot` 提供绘图功能。构建主程序时 CMake 会自动构建这些依赖。

## 用 PowerShell 编译

从仓库根目录执行。下面假定 Qt 安装在 `C:\Qt`，请将前两行换成本机目录。若已在 Qt 命令行环境中，可直接检查工具路径。

```powershell
$QtRoot = 'C:\Qt'
$env:QTDIR = "$QtRoot\6.5.3\mingw_64"
$env:Path = "$env:QTDIR\bin;$QtRoot\Tools\mingw1120_64\bin;$QtRoot\Tools\CMake_64\bin;$QtRoot\Tools\Ninja;$env:Path"
Get-Command cmake, ninja, g++, windres

cmake --preset release
cmake --build --preset release
.\build\release\Vector_Link.exe --demo
```

编译后的程序从当前环境查找 Qt 和 MinGW 运行库。分发给其他电脑时请使用文末的打包流程。修改 Qt 版本或编译器时建议使用新的构建目录。

## 运行回归测试

确保当前 Qt Kit 包含 Qt Test，并安装 Python 3.10 或更新版本。参数脚本只使用 Python 标准库。测试预设在 `build/regression` 生成 Release 应用和测试程序，使用内存模拟设备，无需串口。

```powershell
cmake --preset tests
cmake --build --preset tests
ctest --preset tests
```

仅检查参数可运行 `python -B -m unittest discover -s tests`。测试会用 [参数快照](../protocol/parameters.json) 重新生成临时目录，并逐字比较 Qt 参数表。

## 修改代码

| 目录 | 内容 |
| --- | --- |
| `src/app` | 主窗体、页面、会话切换及用户操作 |
| `src/device` | [设备会话](device-session.md)、USB 帧、波形流和模拟设备 |
| `src/parameters` | 自动生成的参数目录 |
| `src/waveform`、`src/analysis` | 波形绘制、数学通道、扫频计划及分析 |
| `src/ui`、`src/update` | 共享控件、固件刷写和应用升级 |
| `src/ai`、`mcp` | MCP 服务、权限和嵌入的操作指南 |

### 维护参数目录

- 独立仓库运行 `python scripts/generate_parameter_catalog.py` 从 JSON 重建 Qt 目录。修改协议 ID 前需核对固件映射。
- 维护整套工程时可用下方命令从工作簿刷新快照和 Qt 目录。只有显式提供 `--firmware` 才会写入固件工程。
- `verify_parameter_ids.py` 还需要上一级目录内的工作簿、固件源码和 `Introduction/Vector_User Manual.md`，仅作跨工程校验。

```powershell
python scripts/generate_parameter_catalog.py ..\Vector_Link_参数表.xlsx --firmware ..\Vector_Mini_Firmware\Vector_Mini_ST_Firmware\Communication\parameter_catalog.h
python -B scripts/verify_parameter_ids.py
```

## 打包 Windows x64 单文件版

确认 `CMakeLists.txt` 的项目版本和 [更新日志](../CHANGELOG.md) 一致。需有 Windows .NET Framework 4.x 的 64 位 C# 编译器。使用测试预设配置后执行：

```powershell
cmake --preset tests
.\scripts\package_single_exe.ps1
```

脚本先构建并运行回归，再从该 Kit 收集运行库。通过 MCP 握手、离线响应、退出、内嵌程序哈希及 AI Kit 导出检查后，生成 `outputs/Vector_Link.exe`、`Vector_Link_payload.zip`、`Vector_Link_AI_Kit.zip`、`latest.json` 和 `SHA256SUMS.txt`。解压目录为 `outputs/Vector_Link_Portable`。

默认只在本地生成发布包。发布前核对内置 HEX、目标硬件和实机测试记录。自行维护分支时还需检查 `src/update/appupdater.cpp` 及打包脚本中的更新地址。
