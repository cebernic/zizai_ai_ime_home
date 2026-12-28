[自在极意 AI 拼音](../../README.md)　/　推理依赖　/　**Intel**

# Intel 核显、独显与 NPU · OpenVINO

**[下载 openvino.zip（约 60.6 MB）](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/openvino.zip)**　 ·　[查看全部依赖](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies)

> [!TIP]
> **Intel GPU 和 NPU 共用这一份 ZIP。** 只有核显也可以试，不要求同时配备 NPU、独立显卡或独立显存。安装助手已显示「已就绪」时，可以直接跑测试。
> 你也可前往 [GitHub Releases](https://github.com/openvinotoolkit/openvino/releases) 下载对应包，提取其中的所有 DLL 文件并打包命名为 `openvino.zip`，或直接下载此处提供的 `openvino.zip`。

## 这份依赖做什么

OpenVINO 是由 Intel 开发的开源 AI 推理与模型优化工具套件，支持利用 Intel CPU、集成显卡（iGPU）、独立显卡（dGPU）及神经网络处理器（NPU）执行模型推理和张量运算。

## 我的设备能用吗

**最低门槛**为 Windows x64、[Microsoft VC++ x64 运行库](https://aka.ms/vc14/vc_redist.x64.exe)，以及至少一个能被 OpenVINO 的 GPU 或 NPU 插件识别并成功运行模型的 Intel 设备。ZiZAI 没有按 CPU 代数划定统一门槛，当前安装流程不提供纯 CPU 推理。

| 设备 | 代表系列 | 运行条件 |
| --- | --- | --- |
| Intel 核显 | Intel Graphics、UHD、Iris Xe、Arc 核显 | Windows 10 / 11 x64，安装对应的 Intel 图形驱动 |
| Intel 独显 | Arc A 系列、B 系列 | 图形驱动和当前 OpenVINO GPU 插件均支持对应型号 |
| Intel NPU | 配有 Intel AI Boost 的 Core Ultra 机型 | Windows 11 x64 **22H2 或更高版本**，另需 NPU 驱动 |
| 较早的 Intel HD / Iris 系列 | HD Graphics 4/5/6 Series | 用户自行验证 |

**已验证设备**　Core Ultra 9 285K 平台的 Intel Graphics 和 Intel AI Boost 实测通过，核显和NPU均可进行推理。可查阅 [OpenVINO 2026 系统要求](https://docs.openvino.ai/2026/about-openvino/release-notes-openvino/system-requirements.html)。

[检测 Intel 显卡驱动](https://www.intel.cn/content/www/cn/zh/support/detect.html)　 ·　[下载 Intel NPU 驱动](https://www.intel.cn/content/www/cn/zh/download/794734/intel-npu-driver-windows.html)

## 下载后怎么用

1. 点击页首直链，或在发布页的 **Assets** 中选 `openvino.zip`。保持原名，不要解压。
2. 把 ZIP 放在 `ZiZAISetup.exe` 旁边。打开安装助手，进入「环境依赖」，点击「重新检测」。
3. 分别查看 Intel 显卡和 NPU 的状态。只要有一个设备就绪，即可点「下一步」→「确认并开始测试」。
4. 安装后点击候选条左侧 **Z** →「推理配置」。选择 **Intel AI Boost** 或 **Intel Graphics** 等实际设备，也可交给「自动选择」。

```text
下载目录/
├── ZiZAISetup.exe
└── openvino.zip
```

### 实机示例 · 推理测试结果

在「结果与安装」页查看标有 **OpenVINO** 的两行。图中的 Intel 核显和 Intel AI Boost NPU 均通过测试，评级均为 A 级。

<p align="center">
  <a href="../images/intel_device.png"><img src="../images/intel_device.png" width="680" alt="ZiZAISetup 推理测试结果，Intel 核显和 NPU 在 12 个候选下的 P95 延迟分别为 15.63 ms 和 13.01 ms"></a>
</p>

## 如果只看到一台设备

| 现象 | 建议 |
| --- | --- |
| 核显可用，NPU 不在列表里 | 确认处理器带 NPU，检查系统版本、设备是否启用以及 NPU 驱动。可以先用核显。 |
| NPU 可用，核显检测不到 | 检查核显是否在固件设置中停用，以及 Windows 是否已安装 Intel 图形驱动。 |
| 已安装 OpenVINO，仍然提示缺包 | 确认 GPU、NPU 插件和 TBB 运行库完整。单独复制 `openvino.dll` 不够，建议使用页首完整 ZIP。 |
| 20M 通过，大模型切换失败 | 先减小 Token 窗口或换回较小的模型。20M 通过并不保证当前驱动和内存能运行 800M。 |

同目录 ZIP 优先。没有 ZIP 时，安装助手先找 `%ProgramFiles%\ZiZAI AI Pinyin\runtime\openvino`，再尝试由 Windows 加载系统可用副本。损坏的 ZIP 请移走或重新下载。如果显示「可更新」，可以单独点击「更新依赖」，或者在测试通过后随核心安装。

<details>
<summary>核对下载文件 · SHA-256</summary>

在 ZIP 所在文件夹打开 PowerShell，运行以下命令。无需解压。

```powershell
Get-FileHash -Algorithm SHA256 .\openvino.zip
```

编写本文时，[Dependencies](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies) 中该文件的摘要为

```text
018bfeac65a6c726eb1beabcf4277d0ab71c36f0b7619880c7eab133dc670deb
```

如果发布者已更新同名文件，请以 GitHub 对应附件显示的最新摘要为准。与发布页不符时，请重新下载。

</details>

[返回安装指南](../../README.md#install)　·　[NVIDIA cuBLAS](nv_cublas.md)　·　[AMD DirectML](direct_ml.md)
