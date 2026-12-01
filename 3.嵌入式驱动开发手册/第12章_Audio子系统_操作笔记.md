# ATK-DLRV1126B 嵌入式驱动开发手册 第12章 — Audio子系统 操作笔记

> **来源**（正点原子语雀）：[第十二章 Audio子系统](https://alientek.yuque.com/nfzuim/tsl6qb/ypbugwp1toei998d)
> **整理日期**：2026-11-27　**标注**：【原文】=手册；【✅实测】=2026-11-27 板端/内核核对
> **本章性质**：✅ **纯板端测试**（aplay/arecord），不写驱动、不编译。板载 ES8390 codec + 麦克风 + 喇叭 + 耳机口

---

## 0. 一句话看懂

板载 **ES8390** 音频 codec（ADC 录音 + DAC 放音），通过 I2S 接 SoC、I2C 做配置。本章用 ALSA 的标准工具做两件事：`aplay` 放音（喇叭/耳机）、`arecord` 录音（板载 MIC）。

---

## 1. Audio 子系统组成【原文速记】

| 组件 | 说明 |
|---|---|
| **ALSA 核心** | PCM 接口（采集/回放）、控制接口、Mixer（混音/音量） |
| **ASoC 框架** | ALSA System on Chip：专为 SoC 设计，三层结构（见解析 5.1） |
| 用户态库 | libasound |
| 命令行工具 | aplay / arecord / alsamixer / amixer |
| 调试 | /proc/asound、alsa-info.sh、alsabat（环回） |

---

## 2. 开发板音频硬件【原文 + ✅实测】

### 2.1 硬件实物【原文】

- 1 个 3.5mm 耳机口（LOUT1/ROUT1 驱动，支持热插拔）
- 1 个驻极体麦克风 MIC（录音输入）
- 1 个板载扬声器喇叭
- **ES8390** codec：双 ADC + 双 DAC（24bit），支持 8K~96K 采样率，**I2C 配置 + I2S 数据**

ES8390 引脚分组（原理图 ATK-DLRV1126B V1.0.pdf 搜 ES8390）：
- I2S：SAI1_MCLK（主时钟）/ SAI1_SCLK（位时钟）/ SAI1_LRCK（左右声道）/ SAI1_SDI（收）/ SAI1_SDO0（发）
- I2C0：SCL/SDA（寄存器配置）
- 输入：LIN1/LIN2、MIC2P/N；输出：LOUT1/2、ROUT1/2

### 2.2 板端声卡现状【✅实测】

```bash
aplay -l
# → card 0: rockchipes8390, device 0: dailink-multicodecs ES8389 HiFi-0
arecord -l        # → 同一张卡（同 codec，录放一体）
cat /proc/asound/cards
# → 0 [rockchipes8390]: rockchip-es8390
```

【✅实测】声卡 0 = rockchipes8390，录放都在这张卡上，链路活着。

### 2.3 设备树与驱动（内核源码核对）【✅实测】

`rv1126b-alientek.dtsi`：
```dts
es8390_sound: es8390-sound {
    compatible = "rockchip,multicodecs-card";    /* 驱动: sound/soc/rockchip/rockchip_multicodecs.c */
    rockchip,card-name = "rockchip-es8390";
    rockchip,format = ...;
    rockchip,codec = <&es8390>;
    /* 16~22 行：音频路由 routing（mic→ADC，DAC→hpout/spk） */
};
es8390: es8390@11 {
    compatible = "everest,es8389", "everest,es8390";   /* I2C 地址 0x11 */
};
```

---

## 3. 实验操作（TARGET，板端）【原文】

### 3.1 播放测试

```bash
# TARGET
aplay /usr/share/audio/test.wav      # 出厂自带测试音频（路径以板上实际文件为准，可 find / -name "*.wav"）
# 插耳机或听板载喇叭；⚠️ 手册提醒：戴耳机前先靠近耳边试音量
# Ctrl+C 终止
alsamixer                            # 调音量/选输出通道（F6 选卡）
```

### 3.2 录音测试

```bash
# TARGET
arecord -f cd -d 5 mic.wav           # cd 质量(16bit 44.1k 立体声)录 5 秒；对准板上 MIC 喊话
aplay mic.wav                        # 回放刚录的
```

---

## 4. 深度解析：ASoC 三层与 dts 节点【对齐第 3 章规格】

### 4.1 ASoC 三层架构——为什么音频驱动分三个

```
Machine 驱动（rockchip_multicodecs.c，匹配 es8390-sound 节点）
   └── 把下面两层"焊"在一起，声明数据链路（dailink）和路由
Platform 驱动（SoC 的 I2S/SAI 控制器）
Codec 驱动（es8390：经 I2C 配置，管 ADC/DAC/混音/增益）
```

为什么拆三层？因为 **I2S 控制器（SoC 侧）和 codec（板级芯片）是独立器件**，同一颗 SoC 可配不同 codec、同一 codec 可换 SoC。Machine 层只描述"这个板子上它们怎么连"——换 codec 只改 codec+machine 层，Platform 层复用。这就是 dts 里 `es8390_sound`（machine）和 `es8390@11`（codec）是**两个节点**的原因。

### 4.2 `es8390@11` 的 `@11`：I2C 从属关系

节点名后缀 `@11` = codec 挂在 **I2C 总线地址 0x11**（对应第 7 章 I2C 的"适配器-地址"编号法，你在 i2cdetect 里会看到 `0-0011` 这样的设备）。**codec 的采样率/音量/通道全部由 SoC 通过 I2C 写寄存器完成**；I2S 只搬音频数据。两条总线各司其职：

| 总线 | 搬什么 | 方向 |
|---|---|---|
| I2C | 控制命令（音量/采样率/开关通道） | SoC → codec |
| I2S | 音频采样数据流 | 双向（录/放） |

### 4.3 卡名为什么显示 ES8389 而不是 ES8390

实测 `aplay -l` 显示 `ES8389 HiFi-0`。看 dts：`compatible = "everest,es8389", "everest,es8390"`——ES8389 是兼容芯片（寄存器兼容的姊妹型号），驱动 probe 时按第一个 compatible 匹配，卡片名里带了它。**硬件是 ES8390，软件描述兼容 8389，显示哪个都正常**，不是错误。

### 4.4 `arecord -f cd` 参数拆解

| 参数 | 含义 |
|---|---|
| `-f cd` | 预设：16bit 小端、44100Hz、2 声道 |
| `-d 5` | 录 5 秒 |
| `-r 16000 -c 1 -f S16_LE`（可替换） | 16k 单声道——语音场景更常用 |
| `-D plughw:0,0`（可加） | 指定卡 0 设备 0（plughw 会自动做格式转换） |

### 4.5 音频数据流全景

```
aplay mic.wav
  → ALSA lib → /dev/snd/pcmC0D0p（PCM 回放设备）
  → DMA 把采样数据送 I2S 控制器 → SAI1 串行发给 codec
  → ES8390 DAC 解码 → 耳机放大 → LOUT1/ROUT1 → 喇叭/耳机
arecord（录音路径相反：MIC → ADC → I2S → DMA → pcmC0D0c）
```

### 4.6 心智模型一句话

> ASoC = Machine 描述"谁连谁"，Platform（I2S）搬数据，Codec（ES8390，I2C@0x11 配置）转换模拟/数字；aplay/arecord 只是这整条流水线的用户态开关。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| `aplay -l`/`arecord -l` | card 0 rockchipes8390 | ✅ 实测 |
| `/proc/asound/cards` | 0 [rockchipes8390] | ✅ 实测 |
| aplay 放音 | 喇叭/耳机出声 | ⏳ 待板测 |
| arecord 录音 + 回放 | 能听到录音 | ⏳ 待板测 |

## 6. 已知注意点【补充】

- **耳机先小音量试**（手册原话）
- **`aplay` 的测试文件路径**以板上实际为准：`find / -name "*.wav" 2>/dev/null | head`
- **录音时对准板上 MIC 孔**，环境安静
- **alsamixer 里 mute 状态会导致"有声卡但没声音"**——没声音先查 mixer

## 7. 待办清单

- [ ] 板端 aplay 放音（贴 alsamixer 截图/音量设置）
- [ ] arecord 录 5 秒 → aplay 回放，贴结果
- [ ] 把实测现象发我回填笔记
