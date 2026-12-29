![自在极意 AI 拼音 · 同一串长拼，AI 首选「是我们空间跳跃引擎」，PY 首选「使我们空间跳跃引起」](doc/images/zizai.svg)

# 自在极意 AI 拼音 · ZiZ$`\color{#2F81F7}\text{AI}`$ PINYIN

**让输入法读懂上下文，少打断你的思路。** 在 Windows 上照常打拼音，ZiZAI 会结合你输入的拼音和可读取的光标前后文，在本机的显卡或 NPU 上推理，帮你选字、组词、连打长句。遇到部分自行绘制输入框的应用或游戏，还可以独特的自研空间计算 OCR 技术来排除干扰，拿到上下文。**不联网、完全本地推理 AI 选词。** 生成候选时，ZiZAI AI 输入法完全没有泄密的风险。

[**获取安装包**](https://github.com/cebernic/zizai_ai_ime_home/releases)　·　[安装与更新](#install)　·　[按设备选依赖](#hardware)　·　[实机截图](#screenshots)　·　[长拼选词对比](#efficiency)　·　[离线 AI 对比](#comparison)　·　[架构原理](#architecture)　·　[模型下载](#models)

## 为什么到了 AI 时代，我们还需要输入法？

> [!TIP]
> 说一句「帮我写个方案」，AI 很快就能给出初稿。真正花时间的，往往是把要求说清楚。
> 比如「请帮我核对这张表里的工时」，如果把「工时」打成「公式」，AI 要检查的内容就变了。

语音适合随口记录想法。写提示词、梳理不同意见，或者修改一封重要邮件时，我们常常会停下来，加一个条件，换一个角度。**有些想法，是在反复揣摩和修改的过程中才变清晰的。**

ZiZAI 会参考你刚写下的内容，把更合适的字词放到前面，让你少为选词停下来。

## 简拼、长句连打和句中修改，都能用上语境

| 你正在写 | 接着输入 | 本机实测 AI 首选 | 输入法做了什么 |
| --- | --- | --- | --- |
| 我们现在来一段拼音打字，给出正确的 | `pinf` | **拼法** | 「法」只输入首字母 `f`，也能结合上文补全 |
| 我们还是来谈谈旅游的事吧。今天我们来到海滩边，天气晴朗万里无云， | `laidaozhelidaodishishuinadezhuyi` | **来到这里到底是谁拿的主意** | 在长句里区分「谁拿」「水那」和「主意」「注意」 |
| 总监制王涵今天出席了发布会， | `wanghan` | **王涵** | 找回前文已经写过的人名 |

### 短词也会跟着语境变

打开记事本，输入「经过讨论双方达成了」，再打 `gongshi`。看看蓝色的 **AI** 行和灰色的 **PY** 行。

![新版候选条。左侧蓝底白色 Z 按钮可打开设置，AI 行首选为共识，PY 行首选为公示。](doc/images/dev/shurufa_ss.png)

想选「共识」，按一次空格。想选「公示」，快速连按两次 `1`。**两行候选同时显示，选哪一行都不用切换输入法。**

把前半句换掉，再打同样的 `gongshi`，会发生什么？

| 光标前的文字 | 普通拼音排序 · PY 首选 | 结合语境 · AI 首选 |
| :--- | :---: | :---: |
| 经过讨论双方达成了 | 公示 | **共识** |
| 请在 Excel 中输入求和 | 公示 | **公式** |
| 我们并肩工作多年，曾在一起 | 公示 | **共事** |
| 现将中标结果予以 | 公示 | **公示** |

<a id="efficiency"></a>

## 一口气打完 32 个字母，能直接按空格吗？

接着上面那段海滩游记往下写，连续输入 `laidaozhelidaodishishuinadezhuyi`。同样的 32 个字母，内置 PY 首选是「来到这里到底是**水那的注意**」，AI 首选是「来到这里到底是**谁拿的主意**」。这一次，按空格就能整句上屏。

**在 23 条长拼中，内置 PY 首选命中 4 条，VML_PY v2 20M 超高速模型首选命中 19 条。** 这组拼音每条有 20–32 个字母，共 607 个字母。AI 首选未命中的 4 条，目标答案都在第 2 或第 3 位。

![150 条拼音按字母数分组。20–32 个字母的长拼中，内置 PY 首选命中率为 17.4%，20M 为 82.6%。目标答案未进前三项的样本从 15 条降至 0 条。](doc/images/typing-efficiency.svg)

**再看最长的 4 条。** 每句话都试了两种输入，其中 `yingqing` 比「引擎」的正确拼音 `yinqing` 多了一个 `g`。4 次连打，AI 首选全部命中，PY 首选均未命中。

> [!TIP]
> 当前数据来源首发测试版本，后续的更新将通过算法优化还会提升命中率。


| 连打的拼音 | 字母数 | 20M 首选 |
| :--- | ---: | :--- |
| `shiwomenkongjiantiaoyueyinqing` | 30 | 是我们空间跳跃引擎 |
| `shiwomenkongjiantiaoyueyingqing` | 31 | 是我们空间跳跃引擎 |
| `laidaozhelidaodishishuinadezhuyi` | 32 | 来到这里到底是谁拿的主意 |
| `laidaozhelidaodishisheinadezhuyi` | 32 | 来到这里到底是谁拿的主意 |

<details>
<summary><strong>查看全部 150 条的选词统计和不同模型的同音词表现</strong></summary>

首发测试版（Build 202612291510）使用 128 Token 窗口，回放了 150 条带上下文和预设答案的拼音，共 2,103 个拼音字母、738 个目标汉字。对照组为自在极意内置的普通拼音词库（PY），各组均未使用个人词库。

| 拼音长度 | 样本数 | PY 首选命中 | 20M 首选命中 | PY 前三命中 | 20M 前三命中 |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 1–9 个字母 | 33 | 11 | 28 | 15 | 32 |
| 10–19 个字母 | 94 | 43 | 77 | 74 | 93 |
| **20–32 个字母** | **23** | **4** | **19** | **8** | **23** |
| 合计 | 150 | 58 | 124 | 97 | 148 |

每条输入按完整候选与预设答案是否一致计分。前三命中包含首选命中。同一句话的不同拼法分别计数。图中只比较候选排名，两行收到的拼音完全相同。样本以同音词、简拼和长句为主，结果会随语境和用词习惯变化。

**参数量更大的模型在部分同音词场景中表现更好。** 在另一组 32 条同音词对照记录中，20M、200M 和 800M 的首选分别命中 23、25 和 32 条。回到上面的 150 条混合样本，200M 首选命中 116 条，20M 命中 124 条。800M 暂无这 150 条的完整记录。

</details>

<a id="comparison"></a>

## AI 选词需要联网吗？输入的文字会上传吗？

> **输入法为原生离线推理设计。** 模型和运行库就绪后，生成候选无需联网大模型，也不会把拼音、上下文或截图上传到云端。

你随时可以用抓包工具(如wireshark)检查进程是否访问外网，设置页则为了通用化UI，选择通过本机回环地址访问设置页。安装助手的「检查更新」只会提示打开浏览器访问发布页，缺少的依赖包和可选模型需自行手动下载。

### 搜狗、豆包、自在极意，怎么选？

| 输入法 | 主要优势 | 离线能力 |
| --- | --- | --- |
| **自在极意 AI 拼音** | 可自选 [20M、200M、800M 模型](#models)和[显卡或 NPU](#hardware)。 | **离线也能结合光标前后文推理。** AI 和普通拼音两行候选都可用。 |
| **搜狗输入法** | [专业模式](https://pinyin.sogou.com/changelog.php)和[细胞词库](https://pinyin.sogou.com/dict/)方便输入行业术语、缩写和专有名词。 | 断网后无法请求[云候选](https://pinyin.sogou.com/features/cloud/)和相关AI能力。|
| **豆包输入法** | [语音识别和智能整理](https://ime.doubao.com/pc)适合先口述再成文，键盘输入也支持长句补全和纠错。 | [豆包隐私政策](https://lf3-cdn-tos.draftstatic.com/obj/ies-hotsoon-draft/wave_ime/ime_privacy_policy.html)说明，基础模式的键盘输入在本地处理。智能模式中的云端候选和联想服务完全依赖联网。 |

### 写内部文档时，选词无需上传原文给任何公司或组织

写项目报价时，光标附近可能就有客户名称和金额，如果使用其它需要联网推理的输入法，则有泄密风险。在内网办公或撰写未公开的研发文档时，ZIZAI输入法可以有效降低敏感内容外传的风险的同时还保持AI能力。如果不希望项目名称等词组留在个人词库，可以在「词库配置」中关闭「词组自学习」。关闭后，已保存的词组仍保留在原数据库中。

<a id="architecture"></a>

## 首款集成三端架构，一套输入体验的AI输入法

![架构图。完整拼音分别进入 PY 词库和 AI 生成路径，AI 结合光标前后文，在所选设备上生成候选。](doc/images/architecture.svg)

**同一台电脑，可以按需切换推理设备。** 在配有 Vega 核显和 RTX 独显的笔记本上，你可以在两者之间切换。在配有 Intel AI Boost 的电脑上，你还可以把推理交给 NPU。切换设备后，拼音规则、模型目录和个人词库保持不变。

> **一套安装包集成 CUDA、OpenVINO 和 DirectML 三种推理后端。** 你可以先为常用设备安装所需的依赖包，以后想切换设备时再补齐其他依赖。

> [!TIP]
> 如果电脑自带的 NPU 平时闲置，可以先用它运行 20M 模型，把独显留给游戏、渲染等任务。打开「推理配置」，就能比较不同设备在这台电脑上的表现。

## 极低的推理延迟

推理器采用C语言构建，核心调用使用Go语言完成。通过短小精悍的专属PY优化模型，可以实现在集显(iGPU)上2字词组推理候选时间仅为约12-30ms，6字以上的连续句子推理出候选也可以控制在380ms以内，即便这个集显仅仅为老式的 Intel 770 HD Graphics 亦或者是 Vega 类视频播放集显。

<a id="screenshots"></a>

## 在真实设备上运行

点击候选条最左侧的 <img src="doc/images/candidate-z.png" alt="蓝底白色 Z 设置按钮" width="24" height="24" align="middle"> **蓝色图标**，就能打开下图中的设置页。也可以双击桌面上的设置快捷方式。

**具备完整的热切换能力。** 推理器可以在 NPU、Intel 核显和 RTX 4080 SUPER 之间切换。想比较不同模型的长句选词效果，可以在「推理配置」里即时切换模型，用同一句话试打，无需重启输入法；除此之外，还可以即时切换模型。

![设置页实机截图。可导入和刷新模型，在 NPU、RTX 4080 SUPER 与 Intel 核显之间切换，并调整 Token 窗口](doc/images/settings.png)

<details>
<summary><strong>查看 Ryzen 7 5800H 笔记本的 Radeon 核显检测截图</strong></summary>

这台笔记本同时配有 Radeon 核显和 RTX 3060 Laptop。两张卡均已分别跑通推理。下图为安装助手的依赖检测结果。Radeon 核显的 DirectML 已就绪，RTX 3060 Laptop 在补齐 CUDA 依赖后也可参与测试。

<img src="doc/images/amd_device.png" alt="安装助手检测到 Radeon 核显的 DirectML 已就绪" width="760">

</details>

<a id="hardware"></a>

## 我的电脑该下载哪个包？

准备一台 **Windows x64** 电脑，添加「中文（简体，中国）」语言，安装对应的设备驱动和 [Microsoft VC++ x64 运行库](https://aka.ms/vc14/vc_redist.x64.exe)。建议保留微软拼音，方便随时切换。

先运行安装助手。**只要有一个设备通过推理测试，就可以安装。** 已经就绪的设备无需重复下载。想在多种硬件间切换，再把相应依赖补齐。

| 你的设备 | 推理后端 | 最低要求与使用方法 | 直接下载 |
| --- | --- | --- | --- |
| NVIDIA RTX 台式机或笔记本显卡 | CUDA | [计算能力 ≥ 7.5，查看型号和驱动](doc/depend_pack/nv_cublas.md) | [nv_cublas.zip · 567 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/nv_cublas.zip) |
| Intel 核显、Arc 独显、Intel AI Boost NPU | OpenVINO | [GPU 和 NPU 共用一个包](doc/depend_pack/openvino.md) | [openvino.zip · 60.6 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/openvino.zip) |
| AMD Radeon 核显或独显 | DirectML | [需 Direct3D 12 驱动，查看实测范围](doc/depend_pack/direct_ml.md) | [directml.zip · 9.3 MB](https://github.com/cebernic/zizai_ai_ime_home/releases/download/Dependencies/directml.zip) |

当前版本没有纯 CPU 安装路径。安装助手会先枚举硬件，再检查运行库和驱动。显卡型号在支持范围内，也要以实际测试结果为准。

<a id="install"></a>

## 安装与更新

### 首次安装

1. **下载并运行。** 在 [Releases](https://github.com/cebernic/zizai_ai_ime_home/releases) 中找到 `ZiZAISetup.exe`，保存到一个单独的文件夹，双击启动。需要管理员权限时按 Windows 提示确认。
2. **检查环境。** 点「检查环境依赖」。如果缺包，从上表下载对应 ZIP，**保持原名、不解压、与 EXE 放在同一目录**，然后点「重新检测」。
3. **跑一次本机测试。** 点「下一步」→「确认并开始测试」。助手使用内置的 20M 模型逐个验证可用设备，缺少依赖的设备会跳过。自动选择优先参考 12 个候选的 P95 推理耗时，数值越低越快。
4. **先保存工作，再点「安装核心」。** 安装程序会列出占用旧组件的程序，确认后可能强制关闭应用或重启资源管理器。默认安装目录为 `%ProgramFiles%\ZiZAI AI Pinyin`。
5. **试打第一句。** 按 `Win + 空格` 选择「自在极意 AI拼音输入法」，在记事本输入 `nihao`，按空格选「你好」。接着试试上文的 `gongshi` 示例。

<details>
<summary>5800H 核显和 RTX 3060 Laptop 都想用，文件应该怎么放？</summary>

如果两张卡都缺少运行库，把这三个文件放在一起即可。

```text
ZiZAI/
├── ZiZAISetup.exe
├── directml.zip
└── nv_cublas.zip
```

如果只想先用 Radeon，且系统自带的 DirectML 已经通过测试，两个 ZIP 都可以暂时跳过。如果安装助手旁边有对应的 ZIP，会优先使用包内版本。没有 ZIP 时，助手先检查安装目录，再通过 Windows 查找系统运行库。

</details>

### 更新、修复与卸载

| 你想做的事 | 操作 |
| --- | --- |
| 升级输入法 | 点击安装助手顶部「检查更新」，在浏览器打开[发布页](https://github.com/cebernic/zizai_ai_ime_home/releases)，手动下载新版 `ZiZAISetup.exe`，重新检测和测试，点击「升级核心」。同版本可「重新安装核心」，已安装版本更高时会阻止降级。 |
| 只更新一个运行库 | 把对应 ZIP 放在安装助手旁边。在「环境依赖」页看到「可更新」时，点击该设备旁的「更新依赖」。 |
| 修复安装 | 检测到程序文件或注册信息不完整时，按提示「修复安装」。更新和修复会保留已有模型与用户词库。 |
| 完全卸载 | 在安装目录运行 `uninstall.exe`(这个文件一般在 `C:\Program Files\ZiZAI AI Pinyin`)。先备份个人数据、保存工作，再确认删除。 |

> [!WARNING]
> 卸载会删除整个安装目录及当前用户的 ZiZAI 配置目录。请先关闭词组自学习，将安装目录下的 `db\phrases.sqlite` 及其附属文件、`models` 中自行添加的模型和 `%LOCALAPPDATA%\ZiZAI\settings.json` 备份到删除范围之外。自定义词库路径以「词库配置」页显示为准。

<a id="models"></a>

## 从 20M 开始，按需要换模型

| VML_PY v2 | 权重大小 | 可选窗口（Token） | 获取方式 |
| --- | ---: | --- | --- |
| **20M** | 约 80 MB | 32 / 64 / 128 | 安装助手自带 |
| **200M** | 约 775 MB | 32 / 64 / 128 | [下载 200m.zip · ModelScope](https://www.modelscope.ai/models/cebernic/ZiZAI_PINYIN_models/resolve/master/200m.zip?view=false) |
| **800M** | 约 3.11 GB | 32 / 64 / 128 / 256 / 512 | [下载 800m.zip · ModelScope](https://www.modelscope.ai/models/cebernic/ZiZAI_PINYIN_models/resolve/master/800m.zip?view=false) |

**增强模型请先解压，再导入。** 如果同时下载 200M 和 800M，请分别解压到不同文件夹，避免同名的 `model.pt` 相互覆盖。

点击候选条左侧的 <img src="doc/images/candidate-z.png" alt="蓝底白色 Z 设置按钮" width="24" height="24" align="middle"> 图标，进入「推理配置」→「导入模型」，选择解压出的 `model.pt`。程序会根据文件大小和 SHA-256 识别权重，自动复制到对应目录。文件改名后仍可识别，未知权重会被拒绝。

也可点「打开模型目录」，按下面的结构复制文件，再点「刷新」。切换后可用「测试所选设备」检查运行情况。

```text
models/
├── vml_20m/weights.pt
├── vml_200m/model.pt
└── vml_800m/model.pt
```

Token 是分词后的长度单位。窗口需要同时容纳光标前后文、标点、拼音、模型控制标记和生成结果。128 Token 能容纳的汉字数会随内容变化。建议先试用默认模型，再用自己常写的句子比较不同模型的表现。安装助手的 20M 测试无法保证大模型也能在同一设备上运行。

## 常用键位

| 按键 | 用法 |
| --- | --- |
| `空格` | 立即提交高亮行的首选。AI 暂无候选时，直接选 PY 首项。 |
| `1` ～ `4` | 单按选择对应的 AI 候选。只有 PY 时，单按 `1` ～ `6` 直接选词。 |
| `11`、`22`、`33`、`44`、`55`、`66` | AI 行高亮且 PY 行有对应候选时，在 200 毫秒内连按两次同一数字，选择对应的 PY 候选。 |
| `Tab` | 在 AI 与 PY 行之间切换，切到 PY 后可单按数字选词。 |
| `=`、`+`、`-` | 按 `=` 或小键盘 `+` 翻到下一页，按 `-` 返回上一页。PY 翻页后逐字组词，最后一个字选完才整组上屏。 |
| `Shift` | 暂停中文输入，保留未提交的拼音。留在当前输入框，再按一次继续。 |
| `Ctrl + 空格` | 切换中英文并清空未提交的拼音。 |
| `Caps Lock` | 临时使用大写英文和英文标点，解除后恢复原中英文状态。 |

在「功能配置」中，`Shift` 和 `Ctrl + 空格` 至少保留一个。`Caps Lock` 可单独设置，不改变中英文模式。还可以设置新窗口默认英文、中文标点，并在浅色和深色主题之间切换。

## 问题解决
**只看到「本地拼音」？** 这很可能是核心没有完全启动或文档没有其他可读上下文，应至少先输入至少四个汉字再试。若仍然只有 PY，检查「推理配置」里是否有可用模型和设备，再到「调试诊断」查看状态。

## 输入法切换快捷键
| 快捷键 | 功能 |
|---|---|
| **Win + 空格** | 循环切换输入法 |
| **Win + Ctrl + 空格** | 切换回上一次使用的输入法 |
| Shift | 自在拼音内部中英文切换 |
| Ctrl + 空格 | 自在拼音内部中英文切换 |

---

[查看更新](https://github.com/cebernic/zizai_ai_ime_home/releases)　 ·　[全部依赖](https://github.com/cebernic/zizai_ai_ime_home/releases/tag/Dependencies)　 ·　[反馈问题](https://github.com/cebernic/zizai_ai_ime_home/issues)

反馈时请附上设置页中的版本号（Build）、Windows 版本、硬件型号、模型与能复现问题的拼音和上下文。请先将对话、账号等私人内容替换为示例文字。
