![自在极意 AI 拼音 · 同一串长拼，AI 首选「是我们空间跳跃引擎」，PY 首选「使我们空间跳跃引起」](doc/images/zizai.svg)

# 自在极意 AI 拼音 · ZiZAI AI Pinyin

**真AI输入法** 在 Windows 上用你熟悉的拼音打字，让电脑里的显卡或 NPU 帮你挑词组字，随意发挥的超长拼音连打。模型在本机运行，日常输入无需联网调用 AI 服务，保障信息安全。

[**获取安装包**](https://github.com/cebernic/zizai_ai_ime_home/releases)　·　[安装与更新](#install)　·　[按设备选依赖](#hardware)　·　[实机截图](#screenshots)　·　[架构原理](#architecture)　·　[模型下载](#models)

## 为什么到了 AI 时代，我们还需要输入法？

说一句「帮我写个方案」很快。真正花时间的，往往是接下来要补的几句。

> 给第一次使用这款产品的人看。先说成本，再说收益。<br>
> 把实测数据和估算分开。预算减半的话，哪些功能还能保留？

语音适合随口交代一件事。写提示词、整理一段不同意见，或者改一封重要邮件时，我们常常要停下来，回到半句前，加一个条件，换一个角度。**有些想法，是在打字和修改的过程中才变清楚的。**

自在极意希望少打断这段思考。你决定怎么表达，输入法利用你刚写下的内容，把更合适的字词放到手边。

## 快打、长拼、改到半句，都能用上语境

| 你正在写 | 接着输入 | 本机实测 AI 首选 | 输入法做了什么 |
| --- | --- | --- | --- |
| 我们现在来一段拼音打字，给出正确的 | `pinf` | 会自动预测出 **拼法** | 打错了、少打了字母一样预测到你的意图 |
| 今天我们来到海滩边，天气晴朗万里无云， | `laidaozhelidaodishishuinadezhuyi` | **来到这里到底是谁拿的主意** | 在长句里区分「谁拿」「水那」和「主意」「注意」 |
| 总监制王涵今天出席了发布会， | `wanghan` | **王涵** | 找回前文已经写过的人名 |

![我们的](doc/images/zizai.svg)

> [!TIP]
> 上下文只要满足4字即可开始预测和纠错，可以大段拼音输入直接出现短语

## 一口气打完「是我们空间跳跃引擎」

先写下「我们到达这颗星球，靠的」，再连续输入 `shiwomenkongjiantiaoyueyinq`，最后一个音节只打了一个 `q`。



首图按这次实测绘制。「靠的是」和「空间跳跃引擎」在一轮选词里同时选对，按一次空格就能把整段送进文档。

### 短词也会跟着语境变

打开记事本，输入「经过讨论双方达成了」，再打 `gongshi`。看看蓝色的 **AI** 行和灰色的 **PY** 行。

![实际候选条。AI 首选共识，PY 首选公示，第二项公式，第三项共识](shurufa_ss.png)

想选「共识」，按一次空格。想保留「公示」，快速连按两次 `1`。两种选法都在手边，**不用切换输入法，也不用先接受 AI 的判断**。

把前半句换掉，再打同样的 `gongshi`，会发生什么？

| 光标前的文字 | 普通拼音排序 · PY 首选 | 结合语境 · AI 首选 |
| :--- | :---: | :---: |
| 经过讨论双方达成了 | 公示 | **共识** |
| 请在Excel中输入求和 | 公示 | **公式** |
| 我们并肩工作多年，曾在一起 | 公示 | **共事** |
| 现将中标结果予以 | 公示 | **公示** |

以上长拼和短词示例取自同一套 ZiZAI 核心的实测，设备为 Intel AI Boost NPU，模型为 VML_PY v2 20M，窗口为 128 Token。对照列采用自身 PY 基础词库的首选。结果展示了语境如何改变排序，不能代表所有输入法的准确率。


<a id="architecture"></a>

## 三端架构，一套输入体验

![架构图。从拼音和光标上下文生成候选，共享核心选用 CUDA、OpenVINO 或 DirectML 进行本地评分，AI 与 PY 分行显示](doc/images/architecture.svg)

**同一个安装程序，三条原生推理路径。** 在带 Radeon 核显和 RTX 独显的笔记本上，你可以在两者之间切换。在配有 Intel AI Boost 的电脑上，还可以把推理交给 NPU。切换设备时继续使用同一套拼音规则、模型目录和个人词库。

> **「全球首个3端集成架构AI输入法」** 是项目团队的产品定位。我们把 CUDA、OpenVINO 和 DirectML 集成在同一款 Windows 输入法中，每次推理使用其中一台设备。“全球首个”尚未经独立验证。

### 从拼音到首选，中间发生了什么？

1. **先找出可能的写法。** 解析全拼、简拼和混拼，结合词库与前文补充候选。遇到模糊音、漏键、邻键误触或字母颠倒时，也会尝试有限数量的纠错组合。
2. **把候选放回原句。** 模型比较的是「上文 + 候选 + 紧邻的后文」。同一批候选可以复用相同上文的计算结果，这就是设置里的「共享前缀 KV Cache」。
3. **由模型排序，单独复核首选。** 模型给整句打分，再把首选放回光标附近的句子里复核。长拼还会参考最近的分句，尝试同时纠正两个字。改选后自动去重。PY 行保留独立的词库排序。

模型只能比较进入候选池的写法，偶尔也会选错。看见不合适的首选，可以直接选 PY，也可以翻页逐字组合。

<details>
<summary><strong>输入法能读到什么？哪些内容会保存？</strong></summary>

- 优先从当前输入控件或 TSF 读取原文，再尝试 UI Automation、Win32。普通应用无法提供文字时，才按需在本机用 OCR 补读光标附近的编辑区。不同应用能提供的上下文不同。
- 微信桌面版默认会在本机预读可见的输入区和聊天区，用于空草稿时的参考。候选条提示「F8 单次系统取图」时，按 F8 会请求一次系统窗口取图。
- 窗口上下文缓存在内存中，应用退出或系统重启后不会作为历史文档恢复。手动开启的个人词组学习会写入本地 SQLite 数据库，关闭学习会停止读写并保留已有数据。
- 对已识别的密码、PIN 和隐私输入框会限制取文与学习。自绘控件可能没有正确声明敏感字段，输入敏感信息前请留意当前应用和输入模式。

</details>

<a id="screenshots"></a>

## 在真实设备上运行

**一台电脑，三种可选设备。** 下图是开发机的「推理配置」。当前正在使用 Intel AI Boost，还可以选择 RTX 4080 SUPER 或 Intel 核显。点击候选条左侧的 **Z** 就能打开这个页面。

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
