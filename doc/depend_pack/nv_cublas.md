[自在极意 AI 拼音](../../README.md)　/　推理依赖　/　**NVIDIA**

# NVIDIA RTX · cuBLAS 12

**[下载 nv_cublas.zip（约 567 MB）](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/nv_cublas.zip)**　 ·　[查看全部依赖](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies)

> [!TIP]
> 安装助手已经把 RTX 标为「已就绪」？直接继续测试。想用这张卡、但助手提示缺少 cuBLAS 12 时，再下载这个包。使用 ZiZAI 不需要安装整套 CUDA 开发工具。
> 你也可从 [NVIDIA 官网](https://developer.download.nvidia.com/compute/cuda/redist/libcublas/windows-x86_64/libcublas-windows-x86_64-12.8.4.1-archive.zip) 下载压缩包，提取其中的 `cublas64_12.dll` 和 `cublasLt64_12.dll`，重新打包并命名为 `nv_cublas.zip`。**直接下载**：也可直接下载此处提供的 `nv_cublas.zip`。

## 这份依赖做什么

选择 NVIDIA 设备后，ZiZAI 通过原生 CUDA 后端运行中文模型。cuBLAS 负责矩阵乘法，ZiZAI 的 CUDA 内核还通过 WMMA 调用 RTX 的 Tensor Core，使用半精度数据和单精度累加。候选和上下文都在本机处理。

## 我的显卡能用吗

**最低门槛**为 Windows x64、可用的 NVIDIA 驱动和 **CUDA 计算能力 7.5 或更高**。此外还需要 cuBLAS 12 和 [Microsoft VC++ x64 运行库](https://aka.ms/vc14/vc_redist.x64.exe)。计算能力指显卡硬件规格，和安装的 CUDA 版本号是两回事。

| 显卡系列 | 如何判断 |
| --- | --- |
| GeForce RTX 20 系列 | **已系已验证** |
| GeForce RTX 30 / 40 系列 | **已系已验证** |
| GeForce RTX 50 系列、专业 RTX | **已系已验证** |
| GTX 10 系列及计算能力低于 7.5 的设备 | 可能不支持，具体请实测 |
| 其他达到 7.5 的非 RTX 显卡 | 可能不支持，具体请实测 |

可在 [NVIDIA 计算能力表](https://developer.nvidia.com/cuda/gpus) 按型号查询。若未识别显卡，先安装或更新 [NVIDIA 显卡驱动](https://www.nvidia.com/en-us/drivers/)。

## 下载后怎么用

1. 点击页首直链，或在发布页的 **Assets** 中选 `nv_cublas.zip`。保留原名，直接放在 `ZiZAISetup.exe` 旁边。不要解压。
2. 打开安装助手，进入「环境依赖」。已经打开时，点「重新检测」。
3. 在 NVIDIA 那一行确认显示「已就绪」。点「下一步」→「确认并开始测试」，查看 **CUDA** 对应的结果。
4. 通过测试后安装核心。按 `Win + 空格` 切换到自在极意，点击候选条左侧 **Z** →「推理配置」，可指定这张 RTX。

```text
下载目录/
├── ZiZAISetup.exe
└── nv_cublas.zip
```

## 如果没有通过

| 现象 | 建议 |
| --- | --- |
| 其他 AI 软件能用 CUDA，这里仍然提示缺包 | 其他软件的私有目录可能不在 Windows 搜索路径中。请使用本页的 ZIP。只装了 cuBLAS 11 或 13 也不能替代所需的 12 版。 |
| 检测到「可更新」 | 本地包与已有文件不同。点「更新依赖」可只替换 CUDA 运行库，也可继续测试并随核心一起安装。 |
| 提示文件损坏或空间不足 | 重新下载完整 ZIP，检查有没有被改名为 `nv_cublas (1).zip`。建议临时盘预留至少 1.2 GB。 |

包内包括 `cublas64_12.dll` 和 `cublasLt64_12.dll`。安装助手优先使用同目录 ZIP；没有 ZIP 时，会检查 `%ProgramFiles%\ZiZAI AI Pinyin\runtime\cuda`，再尝试 Windows 能加载的系统副本。遇到损坏的包，请先移走或换好包再检测。

<details>
<summary>核对下载文件 · SHA-256</summary>

在 ZIP 所在文件夹打开 PowerShell，运行以下命令。无需解压。

```powershell
Get-FileHash -Algorithm SHA256 .\nv_cublas.zip
```

编写本文时，[Dependencies](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies) 中该文件的摘要为

```text
6fab0594450048f06f37dbe593e0752740284dbb86df805984fcef972cbb30c3
```

如果发布者已更新同名文件，请以 GitHub 对应附件显示的最新摘要为准。与发布页不符时，请重新下载。

</details>

[返回安装指南](../../README.md#install)　·　[Intel OpenVINO](openvino.md)　·　[AMD DirectML](direct_ml.md)
