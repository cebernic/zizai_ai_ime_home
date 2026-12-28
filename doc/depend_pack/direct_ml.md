[自在极意 AI 拼音](../../README.md)　/　推理依赖　/　**AMD**

# AMD Radeon · DirectML

**[下载 directml.zip（约 9.3 MB）](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/directml.zip)**　 ·　[查看全部依赖](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies)

> [!TIP]
> **Ryzen 笔记本可以先试核显。** 我们在 Ryzen 7 5800H 的 Radeon Graphics 上跑通了本地推理。系统中已有可用 DirectML 时可以直接测试，无需重复下载。

## 这份依赖做什么

DirectML 让模型通过 Direct3D 12 在 Radeon 上计算。ZiZAI 按设备标识选择显卡，所以一台同时配有 Radeon 核显和 NVIDIA 独显的笔记本，可以选 Radeon 跑 DirectML，也可以另备 [cuBLAS 12](nv_cublas.md) 切换到 RTX。

## 我的显卡能用吗

**最低门槛**为 Windows x64、AMD 硬件显卡、可工作的 Direct3D 12 驱动，以及能执行模型所需算子的 DirectML。ZiZAI 创建 D3D12 设备时要求功能级别至少为 `11_0`，仅支持 DirectX 11 的驱动无法满足要求。还需安装 [Microsoft VC++ x64 运行库](https://aka.ms/vc14/vc_redist.x64.exe)。

[微软 DirectML 说明](https://learn.microsoft.com/en-us/windows/ai/directml/dml) 给出的系统内置起点为 Windows 10 1903。整套输入法的兼容性还取决于驱动、运行库和系统组件。建议优先在 Windows 11 x64 上运行安装助手。

| Radeon 硬件 | 代表型号 | 验证情况 |
| --- | --- | --- |
| Vega 核显 | **已验证** |
| Vega 核显 | **已验证** |
| Ryzen AI NPU | XDNA 和 XDNA 2 将视情况更新 Vitis 推理端来获得支持 |
| RDNA 2 / 3 / 3.5 系列核显 | Radeon 680M、780M | 可检测，按实际模型测试确认 |
| RDNA 2 / 3 / 4 独显 | Radeon RX 6000、7000、9000 系列中的对应架构型号 | **已验证** |
| 其他 AMD 核显或独显 | 具备 D3D12 驱动的其他 Radeon | 可由安装助手枚举，具体型号需实测 |

可参阅 [AMD RDNA 架构说明](https://www.amd.com/en/technologies/rdna.html)。仅有 AMD 处理器不代表机器上有可用的 Radeon。当前正式版的 DirectML 通道只枚举 AMD 硬件显卡，不使用软件模拟设备或 Ryzen AI NPU。

## 下载后怎么用

1. 点击页首直链，或在发布页的 **Assets** 中选 `directml.zip`，保持原名和压缩状态。
2. 把 ZIP 放在 `ZiZAISetup.exe` 旁边。打开安装助手，在「环境依赖」中点「重新检测」。
3. 找到 AMD Radeon 对应行，点「下一步」→「确认并开始测试」。如显示「待实测」，仍可继续。
4. 通过测试后安装核心。点击输入法候选条左侧 **Z** →「推理配置」，选标有 **DirectML** 的 Radeon，点击「测试所选设备」。

```text
下载目录/
├── ZiZAISetup.exe
└── directml.zip
```

### 实机示例 · 环境依赖检测

图中的 **AMD Radeon 核显已就绪**，可以点击「下一步」测试 DirectML。上方 RTX 3060 Laptop 缺少 cuBLAS，只影响这张独显的测试。

<p align="center">
  <a href="../images/amd_device.png"><img src="../images/amd_device.png" width="680" alt="ZiZAISetup 环境依赖检测，AMD Radeon 核显的 DirectML 已就绪，RTX 3060 Laptop 显示待处理"></a>
</p>

## 「待实测」和「待处理」有什么区别

| 提示 | 下一步 |
| --- | --- |
| **已就绪** | 直接进行 20M 模型测试。 |
| **待实测** | 已找到 DirectML 和对应显卡，但小算子预检没有通过。点击「检测详情」查看来源和错误码，最终看实际模型测试结果。 |
| **待处理** | 检查核显是否启用，安装 [AMD 显卡驱动](https://www.amd.com/en/support/download/drivers.html) 和 VC++ x64，再重新检测。 |
| **可更新** | 本地 ZIP 与现有文件不同。可点击「更新依赖」单独更新，或在该设备测试通过后随核心安装。 |

> [!IMPORTANT]
> 不要从 `System32` 单独复制 `DirectML.dll`。Windows 自带的版本可能还依赖系统资源，需要在原位置加载。

同目录 ZIP 优先。没有 ZIP 时，安装助手会先找 `%ProgramFiles%\ZiZAI AI Pinyin\runtime\directml`，再尝试由 Windows 从系统目录或 PATH 加载。若 ZIP 损坏，请移走后重新检测或重新下载。发布包包含 `DirectML.dll` 及配套许可文件。

<details>
<summary>核对下载文件 · SHA-256</summary>

在 ZIP 所在文件夹打开 PowerShell，运行以下命令。无需解压。

```powershell
Get-FileHash -Algorithm SHA256 .\directml.zip
```

编写本文时，[Dependencies](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies) 中该文件的摘要为

```text
623e46a7ba277e405693059352c1b5956796abd619d05374ab6c7b43a25a5ba6
```

如果发布者已更新同名文件，请以 GitHub 对应附件显示的最新摘要为准。与发布页不符时，请重新下载。

</details>

[返回安装指南](../../README.md#install)　·　[Intel OpenVINO](openvino.md)　·　[NVIDIA cuBLAS](nv_cublas.md)
