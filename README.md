![自在极意 AI 拼音 · 同一串长拼，AI 首选「是我们空间跳跃引擎」，PY 首选「使我们空间跳跃引起」](doc/images/zizai.svg)

# 自在极意 AI 拼音 · ZiZ$`\color{#2F81F7}\text{AI}`$ PINYIN

**真AI输入法** 采用上下文因果自注意力机制，利用自研的空间定位算法实现感知含游戏在内的自绘文字上下文能力。在 Windows 上用你熟悉的拼音打字，让电脑里的显卡或 NPU 帮你挑词组字，随意发挥的超长拼音连打。推理模型在本机运行，无联网调用，保障信息安全。

[**获取安装包**](https://github.com/cebernic/zizai_ai_ime_home/releases)　·　[安装与更新](#install)　·　[按设备选依赖](#hardware)　·　[实机截图](#screenshots)　·　[架构原理](#architecture)　·　[模型下载](#models)

## 为什么到了 AI 时代，我们还需要输入法？

> [!TIP]
> 说一句「帮我写个方案」让AI来出底稿很快。真正花时间的，往往是接下来要补什么。
> 提示词里是否有同音字，是否错误传达了你的意思，直接影响了AI的推理方向和决定。

语音？语音只适合随口交代一件事。写提示词、整理一段不同意见，或者改一封重要邮件时，我们常常要停下来，加一个条件，换一个角度。**有些想法，是在反复揣摩和修改的过程中才变清晰的。**

> [!TIP]
> ZiZAI输入法就是希望减少打断思维和创意的迸发，不用总是浪费时间在恼人的选字、选词，你决定怎么表达，输入法利用你刚写下的内容，把更合适的字词放到手边。写一个规整的AI提示词。

## 快打、长拼、改到半句，都能用上语境

| 你正在写 | 接着输入 | 本机实测 AI 首选 | 输入法做了什么 |
| --- | --- | --- | --- |
| 我们现在来一段拼音打字，给出正确的 | `pinf` | 会自动预测出 **拼法** | 打错了、少打了字母一样预测到你的意图 |
| 今天我们来到海滩边，天气晴朗万里无云， | `laidaozhelidaodishishuinadezhuyi` | **来到这里到底是谁拿的主意** | 在长句里区分「谁拿」「水那」和「主意」「注意」 |
| 总监制王涵今天出席了发布会， | `wanghan` | **王涵** | 找回前文已经写过的人名 |

### 短词也会跟着语境变

打开记事本，输入「经过讨论双方达成了」，再打 `gongshi`。看看蓝色的 **AI** 行和灰色的 **PY** 行。

![实际候选条。AI 首选共识，PY 首选公示，第二项公式，第三项共识](doc/images/dev/shurufa_ss.png)

想选「共识」，按一次空格。想保留「公示」，快速连按两次 `1`。两种选法都在手边，**不用切换输入法，也不用先接受 AI 的判断**。

把前半句换掉，再打同样的 `gongshi`，会发生什么？

| 光标前的文字 | 普通拼音排序 · PY 首选 | 结合语境 · AI 首选 |
| :--- | :---: | :---: |
| 经过讨论双方达成了 | 公示 | **共识** |
| 请在Excel中输入求和 | 公示 | **公式** |
| 我们并肩工作多年，曾在一起 | 公示 | **共事** |
| 现将中标结果予以 | 公示 | **公示** |

<a id="architecture"></a>

## 三端架构，一套输入体验

![架构图。从拼音和光标上下文生成候选，共享核心选用 CUDA、OpenVINO 或 DirectML 进行本地评分，AI 与 PY 分行显示](doc/images/architecture.svg)

**同一个安装程序，三条原生推理路径。** 在 Vega 核显和 RTX 独显的笔记本上，你可以在两者之间切换。在配有 Intel AI Boost 的电脑上，你还可以把推理交给 NPU。切换设备时继续使用同一套拼音规则、模型目录和个人词库。

> **「可能是全球首个3端集成架构AI输入法」** 我们把 CUDA、OpenVINO 和 DirectML 集成在同一款 Windows 输入法中，几乎可以支持所有的现代硬件，用户可以根据当前硬件自由选择推理构架，也可以根据需求来决定只安装哪一种构架的依赖包。

> [!TIP]
> 想想看，你的CPU买来自带NPU，但因为没有生态支持一直在闲置，部署本地模型又要占用显卡资源，打游戏受影响。如果把推理放在闲置的NPU，随时随地调用，最大化榨取你CPU的价值潜力。

<a id="screenshots"></a>

## 在真实设备上运行

**一台电脑，三种可选设备。** 如果你希望长文输入更加准确，还可以当前正在使用 Intel AI Boost，还可以选择 RTX 4080 SUPER 或 Intel 核显。点击候选条左侧的 **Z** 就能打开这个页面，或者点击桌面的快捷方式。

![设置页实机截图。可导入和刷新模型，在 NPU、RTX 4080 SUPER 与 Intel 核显之间切换，并调整 Token 窗口](doc/images/settings.png)

<details>
<summary><strong>查看 Ryzen 7 5800H 笔记本的 Radeon 核显检测截图</strong></summary>

这台笔记本同时配有 Radeon 核显和 RTX 3060 Laptop。两张卡均已分别跑通推理。下图为安装助手的依赖检测结果。Radeon 核显的 DirectML 已就绪，RTX 3060 Laptop 在补齐 CUDA 依赖后也可参与测试。

<img src="doc/images/amd_device.png" alt="安装助手检测到 Radeon 核显的 DirectML 已就绪" width="760">

</details>

<a id="hardware"></a>

## 我的电脑该下载哪个包？

准备一台 **Windows x64** 电脑，添加「中文（简体，中国）」语言，安装对应的设备驱动和 [Microsoft VC++ x64 运行库](https://aka.ms/vc14/vc_redist.x64.exe)。建议保留微软拼音，方便随时切换。

先运行安装助手。**只要一台设备通过真实模型测试，就可以安装。** 已经就绪的设备无需重复下载。想在多种硬件间切换，再把相应依赖补齐。

| 你的设备 | 推理后端 | 最低要求与使用方法 | 直接下载 |
| --- | --- | --- | --- |
| NVIDIA RTX 台式机或笔记本显卡 | CUDA | [计算能力 ≥ 7.5，查看型号和驱动](doc/depend_pack/nv_cublas.md) | [nv_cublas.zip · 567 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/nv_cublas.zip) |
| Intel 核显、Arc 独显、Intel AI Boost NPU | OpenVINO | [GPU 和 NPU 共用一个包](doc/depend_pack/openvino.md) | [openvino.zip · 60.6 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/openvino.zip) |
| AMD Radeon 核显或独显 | DirectML | [需 Direct3D 12 驱动，查看实测范围](doc/depend_pack/direct_ml.md) | [directml.zip · 9.3 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/directml.zip) |

当前版本没有纯 CPU 安装路径。安装助手会先枚举硬件，再检查运行库和驱动。显卡型号在支持范围内，也要以实际测试结果为准。

<a id="install"></a>

## 安装与更新

### 首次安装

1. **下载并运行。** 在 [Releases](https://github.com/cebernic/zizai_ai_ime_home/releases) 中找到 `ZiZAISetup.exe`，保存到一个单独的文件夹，普通双击启动。需要管理员权限时按 Windows 提示确认。
2. **检查环境。** 点「检查环境依赖」。如果缺包，从上表下载对应 ZIP，**保持原名、不解压、与 EXE 放在同一目录**，然后点「重新检测」。
3. **跑一次本机测试。** 点「下一步」→「确认并开始测试」。助手使用内置的 20M 模型逐台验证，缺少依赖的设备会跳过。自动选择优先参考 12 个候选的 P95 推理耗时，数值越低越快。
4. **先保存工作，再点「安装核心」。** 安装程序会列出占用旧组件的程序，确认后可能强制关闭应用或重启资源管理器。默认安装目录为 `%ProgramFiles%\ZiZAI AI Pinyin`。
5. **试打第一句。** 按 `Win + 空格` 选择「自在极意 AI拼音输入法」，在记事本输入 `nihao`，按空格选「你好」。接着试试页面开头的 `gongshi`。

<details>
<summary>5800H 核显和 RTX 3060 Laptop 都想用，文件应该怎么放？</summary>

如果两张卡都缺少运行库，把这三个文件放在一起即可。

```text
ZiZAI/
├── ZiZAISetup.exe
├── directml.zip
└── nv_cublas.zip
```

如果只想先用 Radeon，且系统自带的 DirectML 已经通过测试，两个 ZIP 都可以暂时跳过。安装助手会优先使用同目录对应的 ZIP，缺少时再检查已安装目录及系统能加载的副本。

</details>

### 更新、修复与卸载

| 你想做的事 | 操作 |
| --- | --- |
| 升级输入法 | 点击安装助手顶部「检查更新」，在浏览器打开[发布页](https://github.com/cebernic/zizai_ai_ime_home/releases)，手动下载新版 `ZiZAISetup.exe`，重新检测和测试，点击「升级核心」。同版本可「重新安装核心」，已安装版本更高时会阻止降级。 |
| 只更新一个运行库 | 把对应 ZIP 放在安装助手旁边。在「环境依赖」页看到「可更新」时，点击该设备旁的「更新依赖」。 |
| 修复安装 | 检测到程序文件或注册信息不完整时，按提示「修复安装」。更新和修复会保留已有模型与用户词库。 |
| 完全卸载 | 在安装目录运行 `uninstall.exe`。先备份个人数据、保存工作，再确认删除。 |

> [!WARNING]
> 卸载会删除整个安装目录及当前用户的 ZiZAI 配置目录。请先关闭词组自学习，将 `db\phrases.sqlite` 及其同名附属文件、额外下载的 `models` 和 `%LOCALAPPDATA%\ZiZAI\settings.json` 备份到删除范围之外。自定义词库路径以「词库配置」页显示为准。

<a id="models"></a>

## 从 20M 开始，按需要换模型

| VML_PY v2 | 权重大小 | 可选窗口（Token） | 获取方式 |
| --- | ---: | --- | --- |
| **20M** | 约 80 MB | 32 / 64 / 128 | 安装助手自带 |
| **200M** | 约 775 MB | 32 / 64 / 128 | [下载 200M · model.pt](https://huggingface.co/Voltline/vimeml-zh-v2/resolve/4f2432b38d686d1079ea9cadb0f2d6be539dd995/200m/inference/model.pt) |
| **800M** | 约 3.11 GB | 32 / 64 / 128 / 256 / 512 | [下载 800M · model.pt](https://huggingface.co/Voltline/vimeml-zh-v2/resolve/4f2432b38d686d1079ea9cadb0f2d6be539dd995/800m/inference/model.pt) |

点击候选条 **Z** →「推理配置」→「导入模型」，选择下载的 `.pt`。两个大模型虽然都叫 `model.pt`，程序会根据文件大小和 SHA-256 识别权重，自动复制到对应目录。文件改名后仍可识别，未知权重会被拒绝。

也可点「打开模型目录」，按下面的结构复制文件，再点「刷新」。切换后可用「测试所选设备」检查运行情况。

```text
models/
├── vml_20m/weights.pt
├── vml_200m/model.pt
└── vml_800m/model.pt
```

Token 是分词后的长度单位。窗口要容纳上下文和候选，不等于能读取同样数量的汉字。建议先用默认模型，再用自己的常用句对比不同模型。安装助手的 20M 测试无法保证大模型也能在同一设备上运行。

## 常用键位

| 按键 | 用法 |
| --- | --- |
| `空格` / `1` ～ `9` | 选择高亮首项 / 对应 AI 候选。只有 PY 时，可直接按数字选 PY。 |
| `11`、`22`、`33`、`44` | 快速连按同一数字两次，选下方 PY 行对应候选。 |
| `Tab` | 在 AI 与 PY 行之间切换，切换后可单按数字选词。 |
| 主键盘 `=` 或小键盘 `+` / `-` | 下一页 / 上一页。PY 翻页后逐字组词，最后一个字选完才整组上屏。 |
| `Shift` | 暂停中文输入，保留未提交的拼音。留在当前输入框，再按一次继续。 |
| `Ctrl + 空格` | 切换中英文并清空未提交的拼音。 |
| `Caps Lock` | 临时使用大写英文和英文标点，解除后恢复原中英文状态。 |

切换键可在「功能配置」中勾选。还可以设置新窗口默认英文、中文标点，并在浅色和深色主题之间切换。

**只看到「本地拼音」？** 新文档没有其他可读上下文时，先输入至少四个汉字再试。若仍然只有 PY，检查「推理配置」里是否有可用模型和设备，再到「调试诊断」查看状态。

---

[发布版本](https://github.com/cebernic/zizai_ai_ime_home/releases)　 ·　[全部依赖](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies)　 ·　[反馈问题](https://github.com/cebernic/zizai_ai_ime_home/issues)　 ·　[模型上游来源](https://huggingface.co/Voltline/vimeml-zh-v2)　 ·　[词库来源 雾凇拼音](https://github.com/iDvel/rime-ice)

反馈时请附上设置页 Build、Windows 版本、硬件型号、模型与可复现的拼音和上文。请先将对话、账号等私人内容替换为示例文字。
