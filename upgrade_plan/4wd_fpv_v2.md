# 4WD 麦克纳姆轮 FPV 智能小车完整升级实施方案书 v2（双审计安全闭环版）

> **版本状态**：v2.0（融合《`embedded-hardware-soa` 极限电气与代码审计》与《电气安全审计汇总》全部硬软件整改要求）  
> **安全准入原则**：在完成「第零章：实物准入核查」与「第七章：分级受控放行 SOP」测量记录前，**严禁直接接入 3S 30C 锂电整车满载上电**。

---

## 零、 v1 → v2 双审计问题闭环总表（装车前必读）

本 v2 方案书针对 v1（`4wd_fpv.md`）在两轮独立审计中暴露的硬件过流/过压隐患、固件安全状态机漏洞及代码级崩溃缺陷，进行了如下彻底闭环重构：

| 审计编号 | v1 原始隐患 / 失效路径 | v2 工程闭环整改措施 |
| :--- | :--- | :--- |
| **HW-01**<br>驱动板形态与板级降额 | 1. 未区分市面「16 针 PWM 直驱型」与「4 针串口闭环型」两种四路 AT8236 板；<br>2. 误将芯片首页峰值（4A/6A）当作四路同时连续工作能力（AT8236 V1.1 推荐工作条件为 **3.0A 连续 / 4.5A 峰值**）。 | 1. 设立实物准入门禁：核对 16 针 PWM/编码器接口、芯片丝印（`AT8236` vs `AT8236N`）、`R_ISEN` 与 `VREF` 接法，按 $I_{\text{trip}} = V_{\text{REF}} / (10 R_{\text{ISEN}})$ 实测单路硬件斩波阈值；<br>2. 按四路同时工作温升核定板级持续电流包络。 |
| **HW-02**<br>`PH2.0-6P` 端子过载 | 标准 JST `PH2.0` 额定仅 **2.0A（24AWG）**，无法长期反复承受 520 电机 `3.2A～4.5A` 堵转电流。 | **首选**将 2 根电机动力线（`M+/M-`）与 4 根编码器线物理分离，动力走独立端子（`KF301/XH2.54/VH3.96` 或 `20AWG` 直焊焊盘）；若受限于成品板 `PH2.0` 出口，强制启用 `config.h` 中的 `CONNECTOR_DERATE_2A_MODE = 1` 按 2A 最弱环节降额并加速卡滞切断。 |
| **HW-03**<br>总保险丝盲区与支路起火 | 1. `15A` 汽车插片保险丝在 135%（`20.25A`）下熔断时间长达 `0.75～600s`，**不能保护单路电机/芯片**，且 4kg 重载四轮齐起瞬态易误熔或欠保护；<br>2. `20AWG` 弱电 DC-DC 支路无独立过流保护；总开关未限定**直流分断能力**。 | 1. 明确总保险丝（距电池正极 `<5cm`，首调 `15A` / 重载按实测启动电流配 `15A～20A`）仅保护 `16AWG` 主干线束短路；单路过流完全由 `AT8236` 硬件斩波 + 固件双层卡滞锁止承担；<br>2. `20AWG` DC-DC 输入支路独立串接 **`3A` 插片/自恢复保险丝**；<br>3. 总开关强制要求 **DC 24V/32V $\ge 20\text{A}$** 直流额定（或直接插拔 `XT60`）。 |
| **HW-04**<br>再生制动 `VM` 泵升与 TVS/电容击穿 | 1. `PWM/0` 快衰减在减速时向 `VM` 回灌能量；<br>2. `SMBJ15A` 的 `15V` 为关断电压（`16.7V` 即导通易过热烧短路），脉冲钳位高达 **`24.4V`**，紧贴原 `25V` 电解电容上限；<br>3. 未限定 DC-DC 模块输入耐压（廉价 UBEC 仅耐 16V）。 | 1. 驱动运行期改为 **慢衰减（Slow Decay，`1 / 1-PWM`）**，换向过渡采用下管短接动态制动耗能于绕组内阻，从源头抑制 `VM` 回灌；<br>2. 母线吸收升级为 **`2× 1000μF/35V` 低 ESR 电解 + `100nF/50V` 瓷片 + `SMBJ20A`（或 `1.5KE22A`）单向 TVS**（钳位 `32.4V < 35V` 电容 `< 36V` 降压 `< 40V` AT8236）；<br>3. DC-DC 强制指定输入耐压 **$\ge 36\text{V}$**（如 `TPS5450` / `XL4015`），并在 `5V` 逻辑侧补 `470μF/16V` 储能电容。 |
| **HW-05**<br>线序、5V 上拉与双电源反灌 | 1. 6P 胶壳可插合不代表线序一致；<br>2. 编码器 `VCC` 接 `3.3V` 仍可能因驱动板预焊 `5V` 上拉电阻损坏 GPIO；<br>3. 单靠 `SS54` 不能证明外部 5V 与 USB `VBUS` 同时接入绝对安全。 | 1. 断电逐针核对 `M+/GND/VCC/A/B/M-`；<br>2. 接 ESP32 前悬空实测编码器 `A/B` 高电平严格 `≤ 3.3V`（若有板载 5V 上拉必须挑除）；<br>3. 确立 **USB 与外部 5V 物理二选一**规程（接电脑 USB 时拔开 `5V` 供电跳线或使用剪断 `VBUS` 红线的专用数据线）。 |
| **HW-06**<br>无保护板 3S 单节过放 | ADC 仅测总压、`BB 响` 仅报警不断电；当电芯失衡（如 `3.0V + 3.8V + 3.8V = 10.6V > 10.5V`）时单节已过放却未切断。 | 装车首选加装 **`3S 25A～30A` 带逐节过放切断与均衡的动力 BMS 保护板**（或带保护板成品 3S 电池，验证 BMS 切断时 `VM` 吸收波形）；若台架期暂用无保护板航模电，强制上调软件预警至 `10.80V`、切断至 `10.50V`、`BB 响` 设 `3.60V/片`，且每次上电前测三节压差 `< 0.05V`。 |
| **FW-01 (P0)**<br>ISR 读 Flash 崩溃 | `IRAM_ATTR` 编码器中断读取了位于 Flash `.rodata` 的 `QEM_LUT` 与引脚常量数组，Wi-Fi 写 NVS 关 Cache 时触发 `Guru Meditation` 崩溃重启。 | 所有 ISR 访问的查找表与引脚/极性数组全部显式添加 **`DRAM_ATTR`** 驻留内部 SRAM。 |
| **FW-02 (P0)**<br>`≤5.5V` 旁路欠压后门 | 原固件将 `Vbat ≤ 5.5V` 当作 USB 调试自动旁路欠压保护；一旦实车分压上臂虚焊/断线读到 `0V`，保护彻底失效。 | **彻底废除运行时低电压自动旁路**！实车固件只要 `Vbat < 6.50V` 立即触发 `MOTOR_FAULT_VBAT_SENSOR`（故障码 `6`）锁死电机且禁止复位；纯 USB 桌面逻辑验证必须编译期显式开启 `BENCH_USB_NO_BATTERY_MODE = 1`，且该宏物理强制锁死 PWM 输出为 `0`。 |
| **FW-03 (P0)**<br>自动解锁飞车与同批 UDP 竞态 | 1. 欠压回弹自动清故障、失联置 `sticksCentered=true` 后 1.5s 自动解锁；<br>2. 同一轮 UDP 队列若同时含 `R\n` 与 `C:` 会先清零又立刻写回非零速度。 | 1. 引入 **`DISARMED` / `ARMED` / `FAULT_LATCHED` 三态安全状态机**，取消一切自动恢复动力；<br>2. `R\n` 复位仅退回 `DISARMED` 待命态，必须随后连续收到 **5 帧真实新鲜回中帧**才进入 `ARMED`；<br>3. 新增显式急停帧 `E\n`；同一轮 UDP 轮询只要收到 `E\n` 或 `R\n`，当轮所有运动包 `C:` 全部丢弃。 |
| **FW-04 (P1)**<br>低占空比闷流、反接暴冲与硬反打 | 1. `<35%` PWM 持续卡滞与编码器 `±2` 抖动漏判堵转；<br>2. 电机/编码器极性接反导致 PID 正反馈满速暴冲；<br>3. 无逐轮过零换向互锁。 | 1. 改用 **160ms 滑动窗口净位移** 判定，叠加 **高占空比快速堵转（240ms）+ 低占空比闷流卡滞（800ms）+ 极性反接正反馈保护（160ms）** 三重监测；<br>2. 增加 **逐轮过零换向互锁**（反向前强制慢衰减制动至少 `60ms` 并确认 `|v| < 0.08 m/s`）。 |
| **APP-01 & SOP**<br>触控/死区与捏轮危险操作 | 1. 环绕键多指误触中断、8% 死区无重映射跳变、测试漏重置 `devicePixelRatio`；<br>2. 原 SOP 第 4 步要求“戴手套捏转轮测堵转”。 | 1. 环绕键绑定 `_activePointer`、死区平滑线性重映射、App 新增 `E\n` 急停帧与故障码 `6` 告警并补全测试清理；<br>2. **严禁肢体接触旋转轮**，改为无动力信号注入 + 固定夹具限流台架验收，并输出量化放行记录表。 |

---

## 一、 基础参数与四维极限电气包络（Worst-Case SOA）核算

### 1. 整车基础参数汇总

| 类别 | 参数项 | 设定规格 / 核算值 | 说明 |
| :--- | :--- | :--- | :--- |
| **底盘机械** | 驱动构型与轮径 | 4WD 麦克纳姆轮（俯视顶面 X 型），轮径 $D = 80\text{ mm}$（$R = 0.04\text{ m}$） | 单轮周长 $\pi D \approx 251.3\text{ mm}$ |
| | 轴距 / 轮距 | 前后轴距 $2l_x = 125\text{ mm}$，左右轮距 $2l_y = 190\text{ mm}$ | 几何旋转力臂 $L = l_x + l_y = 0.1575\text{ m}$ |
| | 预估总重与负载 | 整车 **2～4 kg**（含后期雷达 / 独立图传 / 传感器） | 按 4 kg 重载上限核算热耗与电流 |
| **动力电机** | 电机型号 | 4× **GM37-520**（DC 12V，320RPM，减速比 `1:30`） | 标称 12V 堵转 `3.2～3.5A`，**满电 12.6V 堵转 `3.7～4.5A`/路** |
| | 编码器规格 | 11 线 AB 相霍尔编码器（`3.3V` 供电，核查无 5V 上拉） | 4 倍频分辨率：$11 \times 4 \times 30 = \mathbf{1320\text{ 计数/圈}}$ |
| **供电电源** | 电池与保护 | 3S1P 11.1V 30C 2400mAh 锂电 + **3S 30A 逐节均衡过放保护板（BMS）** | 满电 $V_{\text{bat,max}} = 12.6\text{V}$；配平衡口 `BB 响` 双重兜底 |
| **主控与驱动** | 主控板与环境 | **ESP32-S3-N16R8**（16MB Flash / 8MB OPI PSRAM，PlatformIO Arduino） | IO 严格 `3.3V`（绝对上限 `3.6V`）；板载 RGB 位于 `GPIO 48`（v1.1 板为 `38`） |
| | 驱动板准入规格 | **四路 AT8236 PWM 直驱驱动板**（4 颗独立芯片，独立动力端子优先） | AT8236 推荐连续 `3.0A` / 峰值 `4.5A`（极限 `6.0A`），耐压 `40V` |
| **通信与操控** | 网络与端口 | SoftAP `ESP32_S3_CAR`（`192.168.4.1`），UDP `8888` + HTTP `81` | 保持现有网络架构；本板 `ENABLE_CAMERA=0`，图传走独立 CAM 模块 |

### 2. `embedded-hardware-soa` 强制四维极限电气核验表

| SOA 维度 | 最坏极限工况计算（Worst-Case） | v2 硬件与控制保护边界 | 核验结论 |
| :--- | :--- | :--- | :--- |
| **① 瞬态峰值电流**<br>*(Stall & Reversal)* | • 单轮 12.6V 硬堵转：$I_{\text{stall}} \approx 3.7\text{～}4.5\text{A}$<br>• 按 AT8236 V1.1 手册：$I_{\text{trip}} = \frac{V_{\text{REF}}}{10 R_{\text{ISEN}}}$（如 $V_{\text{REF}}=3.3\text{V}, R_{\text{ISEN}}=0.11\,\Omega \Rightarrow 3.0\text{A}$；若用 `PH2.0` 建议配 $R_{\text{ISEN}}=0.15\,\Omega \Rightarrow 2.2\text{A}$）<br>• 换向反打：经固件 60ms 慢衰减过零互锁后，消灭 $2\times I_{\text{stall}}$ 尖峰 | • 单路靠 **AT8236 逐周期硬件斩波**（钳位 $\le 3.0\text{～}3.3\text{A} < 4.5\text{A}$ 推荐峰值）+ 固件 `240ms/800ms` 双层卡滞断电<br>• 主干配 `16AWG` 硅胶线 + 距电池 `<5cm` `15A/20A` 主保险丝；DC-DC 支路独立配 `3A` 保险丝 | **闭环通过**<br>需在 Stage 0 实测确认每路 $I_{\text{trip}}$ |
| **② 耐压与反电动势**<br>*($V_{\max} \ge 1.35 V_{\text{bat,max}}$)* | • 3S 满电 $12.6\text{V}$，`1.35x` 最低耐压红线：**$17.01\text{V}$**<br>• 重载急减速或 BMS 保护切断瞬态母线能量释放 | • **耐压阶梯对齐**：电池满电 `12.6V` < TVS `SMBJ20A` 关断 `20.0V`（击穿 `22.2V`、最大钳位 **`32.4V`**）< 储能电容 **`35V`** < 同步降压输入耐压 **`36V～40V`** < `AT8236` 极限耐压 **`40V`**<br>• ADC 分压 `47kΩ+10kΩ`（`5.7:1`）：`12.6V → 2.21V`（耐受母线 `20.5V` 不超 `3.6V`） | **闭环通过**<br>消除 `SMBJ15A` + `25V` 电容临界击穿隐患 |
| **③ 持续功耗与热降额**<br>*(Mecanum `1.8x` Scrub)* | • 4kg 直行单轮 `0.7～0.9A`；**麦轮持续横移（`1.8x` 摩擦倍增）单轮 `1.3～1.8A`**<br>• 单颗 AT8236 导通热耗：$P \approx 1.8^2 \times 0.5\,\Omega = 1.62\text{W}$（四路总计 `~6.5W`） | • 4 颗独立 SOP-8-EP 芯片分摊热量（$< 3.0\text{A}$ 推荐连续值），芯片顶面贴微型铝散热片并保持空气对流<br>• 动力线与编码器线分离（或启用 `2A` 端子软件降额模式） | **闭环通过**<br>Stage 5 实测芯片 `<85°C`、端子温升 `<+25°C` 放行 |
| **④ 供电轨隔离与抗跌落**<br>*(≥1.5x Rail Margin)* | • 数字 `5V` 轨峰值：ESP32-S3 Wi-Fi `0.45A` + 蜂鸣器/编码器/预留雷达与独立 CAM `0.85A` = **`1.30A`** | • 独立输入耐压 $\ge 36\text{V}$ 的 **`5V / 5A` DC-DC 稳压模块**（余量 **`3.8x`**）+ 逻辑端 `470μF/16V + 100nF` 就近储能<br>• 后续若加装树莓派 5 / RDK X5，从总开关后另拉第二路独立 5.1V/6A 降压 | **闭环通过**<br>强弱电分离、星型单点共地 |

---

## 二、 实物准入门禁与 v2 可靠设备清单（BOM）

### 1. Stage 0 实物准入红线（不满足则换件，禁止带病装车）

由于配件已备齐，动手焊接前请对照实物逐项核验以下 4 条红线：

1. **核对驱动板接口形态与限流电阻**：
   - 确认驱动板引出了 **8 个 PWM 输入脚（`M1~M4` 各 2 脚）和 8 个编码器输出脚（`E1~E4` 各 A/B）**。若板载有 STM32 且仅引出 `TX/RX/SDA/SCL`，属于串口闭环板，不可刷入本直驱固件。
   - 查看 4 颗驱动芯片丝印（`AT8236` 或 `AT8236N`）及芯片旁大封装采样电阻 `R_ISEN` 丝印（常见 `R100`=`0.10Ω`、`R150`=`0.15Ω`、`R050`=`0.05Ω`）：
     - 若 `R_ISEN` 处贴的是 **`0Ω` 跳线（丝印 `000`）**：**硬件限流已被厂家短接失效！严禁上电！** 必须改焊 `0.10Ω～0.15Ω / 1W`（2512 封装）采样电阻。
     - 若标准版 `AT8236` 的 `VREF` 脚直连 `5V` 且 `R_ISEN = 0.05Ω`，则 $I_{\text{trip}} = 5.0 / (10 \times 0.05) = 10\text{A}$（超过芯片 6A 极限，等同无限流！），必须将 `VREF` 分压至 `1.5V～2.0V` 或增大 `R_ISEN` 使实测 $I_{\text{trip}} \in [2.2\text{A}, 3.3\text{A}]$。
2. **核对电机动力端子（关闭 `PH2.0` 过热风险）**：
   - 若驱动板配有独立绿色螺钉端子（`KF301`）或 `XH2.54/VH3.96` 2P 动力座：电机 `M+/M-` 必须走独立动力座（`20AWG～22AWG`），编码器 4 线单独走 `PH2.0`。
   - 若驱动板仅有 `PH2.0-6P` 一体座：优先用镊子挑出电机 `M+/M-` 两根插针直接焊在驱动板背面对应的电机输出大焊盘上；若暂不改焊，**必须**将 `config.h` 中 `CONNECTOR_DERATE_2A_MODE` 设为 `1`。
3. **核对 DC-DC 模块芯片丝印（关闭 16V 击穿风险）**：
   - 查看 5V 降压板主芯片丝印：`XL4015`（耐压 36V）、`TPS5450`（耐压 36V）、`LM2596HV`（耐压 60V）、`MP1584EN`（耐压 28V，需配 `SMBJ18A`）均可；若为无丝印廉价航模 `2-3S UBEC`（常见 `MP2307` 耐压仅 `23V` 甚至 `16V`），必须更换为 **36V 输入耐压** 的 DC-DC 模块。
4. **核对 TVS 与母线电容耐压**：
   - 若手头备件是 v1 清单中的 `SMBJ15A` + `25V` 电解电容：**请更换为 `SMBJ20A`（或 `1.5KE22A / SMBJ24A`）+ `35V` 低 ESR 电解电容**后再做 3S 满电急减速测试。

### 2. v2 完整物料核对表（BOM）

| 序号 | 物料名称与推荐规格 | 数量 | 安全职责与审计整改说明 |
| :--- | :--- | :---: | :--- |
| **1** | **四路 AT8236 PWM 直驱驱动板**（确认已焊 `R_ISEN`，实测 $I_{\text{trip}} \le 3.3\text{A}$，独立动力口优先） | 1 块 | 四颗独立 H 桥芯片，提供逐周期硬件限流、TSD 过温与 UVLO 保护 |
| **2** | **主干熔断包**：`16AWG` 硅胶线 + 车用插片保险丝座（距电池正极 `<5cm`）+ **`15A` 与 `20A` 插片保险丝**各 3 片 | 1 套 | 保护主干线束与电池短路（首调用 `15A`，4kg 重载按实测启动电流选配） |
| **3** | **支路熔断包**：`20AWG` 硅胶线 + **`3A` 支路保险丝（或 30V/3A 自恢复保险丝）** | 1 套 | 独立保护较细的 DC-DC 输入支路，防止主保险丝未断而细线起火 |
| **4** | **直流大电流总开关**：额定 **DC 24V/32V $\ge 20\text{A}$** 开关（或 XT60 防打火插拔断路） | 1 个 | 严禁使用仅标 `AC 250V` 无直流分断能力的廉价小船型开关 |
| **5** | **宽压独立 DC-DC 降压模块**：输入 `9V～36V` → 输出 **`5.0V`（持续 $\ge 5\text{A}$）**（如 `TPS5450` / `XL4015`） | 1 块 | 输入耐压 $\ge 36\text{V}$，隔离电机拉低电压，专供主控与 5V 传感器 |
| **6** | **母线与逻辑储能吸收包**：<br>• `VM` 端：`1000μF / 35V` 低 ESR 电解电容 ×2 + `100nF / 50V` 瓷片电容 ×1 + **`SMBJ20A`（或 `1.5KE22A`）单向 TVS** ×1<br>• `5V` 端：`470μF / 16V` 低 ESR 电解电容 ×1 + `100nF` 瓷片电容 ×1 | 1 套 | 吸收减速/换向/BMS 切断时的母线能量尖峰（钳位 `<32.4V < 35V`），防止主控欠压复位 |
| **7** | **电池单节保护与监测包**：<br>• **3S 25A～30A 锂电均衡过放保护板（BMS）**（或带保护板成品 3S 电池）<br>• 平衡口 **BB 响低压报警器**（设为 `3.50V～3.60V`/片）+ 3S LiPo 专用平衡充电器 | 1 套 | 关闭无保护板 3S 电池单节失衡过放风险（`BB 响` 仅做声学辅助，停用必拔） |
| **8** | **电池总压 ADC 分压包**：`47kΩ` + `10kΩ`（1% 金属膜电阻）各 1 颗 + `100nF` 瓷片滤波电容 1 颗 | 1 套 | `5.7:1` 分压接入 `GPIO 1 (ADC1_CH0)`，同时具备断线锁止检测能力 |
| **9** | **声光告警外设**：`3.3V` 有源蜂鸣器模块（高电平触发，输入电流 `<15mA` 或带三极管驱动） | 1 个 | 故障锁止、采样异常、欠压实时声学告警 |

---

## 三、 双轨保护电气拓扑与 ESP32-S3-N16R8 零冲突引脚表

### 1. v2 电气连接拓扑图

```text
[3S 锂电池 11.1V/满12.6V + 3S 30A 逐节过放BMS] ──(平衡口)──> [BB响报警器 (设3.55V, 不用必拔)]
        │
        │ (16AWG 红线, 长度 < 5cm)
        ▼
  [15A/20A 主插片保险丝] ──> [DC 32V/20A 直流总开关 (或 XT60 主断路口)]
                                      │
        ┌─────────────────────────────┼──────────────────────────────┐
        │ (16AWG 动力主干)             │ (20AWG + 3A 支路保险丝!)      │ (电压采样高阻支路)
        ▼                             ▼                              ▼
  [就近并接于驱动板 VM/PGND:     [9~36V转5V/5A 宽压DC-DC]      [47kΩ ──┬── 10kΩ ── 单点GND]
   2×1000uF/35V + 100nF/50V           │ (先空载调准 5.05V)             │ (并 100nF 滤波电容)
   + SMBJ20A 单向TVS(阴极接VM+)]       │                              ▼
        │                             ▼ (USB烧录时断开此5V跳线!)  [ESP32-S3 GPIO 1 (ADC1_CH0)]
        ▼                       [并 470uF/16V + 100nF]         (断线<6.5V 固件立即锁死动力!)
 [四路 AT8236 PWM 直驱板]              │
  ├── 4× 电机动力 M+/M- (独立端子/20AWG)┴──> [ESP32-S3 5V 引脚] (预留雷达/独立CAM接此5V轨)
  ├── 4× 霍尔编码器 (VCC 严禁接5V! 统一接 3.3V, 上电前悬空实测 A/B 高电平 ≤ 3.3V)
  └── 8路PWM + 8路编码器A/B ──────────────> [ESP32-S3 安全 GPIO]
  
  ★ 星型共地铁律：电池负(B-/P-) ──(16AWG)──> 驱动板 PGND 汇流点 <── 降压板 GND <── ESP32-S3 GND
    （严禁让电机大电流经由 ESP32 开发板上的排针 GND 绕行回流！）
```

### 2. 上电前必守 6 条防烧铁律

1. **断电逐针核对 6P 线序**：不同批次 GM37-520 尾线颜色顺序不同，常见顺序为 `M+(红) / GND(黑) / C1(黄) / C2(绿) / VCC(蓝) / M-(白)`，但也有镜像反序版！必须对照电机尾部 PCB 丝印与驱动板丝印逐针核通，**绝不按颜色盲插**。
2. **编码器 `3.3V` 供电与上拉核验**：编码器 `VCC` 统一接 `3.3V`。首次接入 ESP32 GPIO 前，先不插 GPIO 杜邦线，通电转动车轮用万用表测驱动板编码器 `A/B` 排针高电平：若测出 `~5.0V`，说明驱动板上有接往 `5V` 的上拉电阻，必须移除该上拉或串电平转换后方可接入 ESP32-S3！
3. **动力回流不走主控板**：电池负极 `16AWG` 主线直接进驱动板 `PGND`（或 WAGO 221 汇流排），再从汇流点单根引出逻辑 `GND` 到 DC-DC 与 ESP32-S3，杜绝电机几安培回流烧断 ESP32 板载覆铜从而抬高 IO 地电位击穿芯片。
4. **USB 与外部 5V 严格二选一**：插电脑 USB 烧录或看日志时，**断开外部 5V 进入 ESP32-S3 `5V` 引脚的跳线**（或关闭总开关并确认无反灌）。注意：保持仓库 `platformio.ini` 默认配置时，串口日志从开发板标有 **`UART / COM`** 的 Type-C 口输出。
5. **TVS 与电解电容极性双人/复测核对**：单向 TVS（`SMBJ20A` / `1.5KE22A`）**带色环（阴极）接 `VM+`**，无色环端接 `PGND`（接反即等同主电源直接短路！）；`35V` 电解电容白条负极端接 `PGND`。
6. **麦轮俯视顶面严格呈 `X` 型**：从车顶向下俯视，四轮**最顶端可见滚子**斜向必须为：左前 `\`、右前 `/`、左后 `/`、右后 `\`（此时底面着地滚子呈菱形 `◇`）。

### 3. ESP32-S3-N16R8 零冲突引脚分配表

> **禁区核验通过**：零占用 Octal PSRAM `35/36/37`、SPI Flash `26～32`、Strapping `0/3/45/46`、USB `19/20`、UART0 `43/44`；`ADC1` 避开 Wi-Fi 冲突的 `ADC2 (11～20)`。  
> **外设边界声明**：8 路电机 PWM 已用满 ESP32-S3 全部 8 个 LEDC 硬件通道（`Channel 0～7`），本主控板 **`ENABLE_CAMERA` 必须永久保持 `0`**；后续 FPV 摄像头统一采用独立 `ESP32-S3-CAM` 模块接入同一热点。

| 分组 | 信号宏名 | GPIO | 硬件外设 / 电平安全说明 |
| :--- | :--- | :---: | :--- |
| **安全监测与声光** | `PIN_VBAT_ADC` | **GPIO 1** | `ADC1_CH0`（`47k+10k` 分压，`12.6V→2.21V`；`<6.5V` 判采样断线锁止） |
| | `PIN_BUZZER` | **GPIO 2** | `3.3V` 有源蜂鸣器控制（高电平鸣响，启动初态强制拉低） |
| | `PIN_ONBOARD_RGB` | **GPIO 48** | 板载 WS2812（DevKitC-1 v1.1 原厂板若不亮可改为 `38`） |
| **左前轮 (FL, 0)** | `PIN_M1_IN1` / `IN2` | **GPIO 4** / **5** | LEDC `CH0`, `CH1`（20kHz 10-bit，运行慢衰减 / 锁止双低高阻） |
| | `PIN_ENC1_A` / `B` | **GPIO 10** / **11** | 3.3V 数字输入上拉，4 倍频 `DRAM_ATTR` 安全中断 |
| **右前轮 (FR, 1)** | `PIN_M2_IN1` / `IN2` | **GPIO 6** / **7** | LEDC `CH2`, `CH3` |
| | `PIN_ENC2_A` / `B` | **GPIO 12** / **13** | 3.3V 数字输入上拉（仅作纯数字 IO，不使用 ADC2 功能） |
| **左后轮 (RL, 2)** | `PIN_M3_IN1` / `IN2` | **GPIO 15** / **16** | LEDC `CH4`, `CH5` |
| | `PIN_ENC3_A` / `B` | **GPIO 14** / **21** | 3.3V 数字输入上拉 |
| **右后轮 (RR, 3)** | `PIN_M4_IN1` / `IN2` | **GPIO 17** / **18** | LEDC `CH6`, `CH7`（占满 8 路 LEDC） |
| | `PIN_ENC4_A` / `B` | **GPIO 39** / **40** | 3.3V 数字输入上拉（`pinMode` 自动释放默认 JTAG 复用） |
| **感知扩展预留** | `I2C_SDA` / `SCL` | **GPIO 8** / **9** | 预留 `TCA9548A` + `3×VL53L5CX` 激光复眼 + 9 轴 IMU |
| | `UART1_TX` / `RX` | **GPIO 41** / **42** | 预留激光雷达或上位机串口通信 |

---

## 四、 安全解锁状态机与双端向后兼容通信协议 v2（UDP 8888）

### 1. 车端三态安全状态机（彻底根除自启动与带杆飞车）

```text
                  ┌────────────────────────────────────────────────┐
                  │         [FAULT_LATCHED 故障锁死态]              │
                  │  触发源: 堵转/闷流/极性反接/欠压(<10.5V)/采样断线(<6.5V) │
                  │  动作: IN1=IN2=0 高阻断电 + 声光告警 + 永久锁存   │
                  └───────────────────────┬────────────────────────┘
                                          │ 仅当收到 App 手动复位帧 "R\n"
                                          │ 且电压恢复安全阈值(>=10.9V)时退回待命!
                                          ▼
  (上电初始 / 300ms失联 / 急停"E\n") ──> [DISARMED 待命未使能态]
                                          │ 电机保持 IN1=IN2=0 锁定;
                                          │ 必须连续收到 5 帧真实新鲜回中帧
                                          │ (thr=0, str=0, strafe=0, macro=0)
                                          ▼
                                 [ARMED 闭环使能运行态]
                                 (慢衰减闭环 + 60ms过零换向互锁)
```

### 2. UDP 8888 通信协议规范（100% 向后兼容旧版 4 字段）

| 方向与帧类型 | 协议格式 | 安全与兼容性规则 |
| :--- | :--- | :--- |
| **App → ESP32**<br>运动控制帧 | `C:<thr>,<str>,<light>,<mode>,<strafe>,<macro>\n`<br>• `thr`: `-100..100`（`+` 前进）<br>• `str`: `-100..100`（`+` 右转）<br>• `light`: `0/1`；`mode`: `0` 经济 / `1` 狂暴<br>• `strafe`: `-100..100`（`-` 左移，`+` 右移）<br>• `macro`: `0` 普通，`1` 左环绕，`2` 右环绕 | • 兼容旧版 4 字段 `C:t,s,l,m`（自动补 `strafe=0, macro=0`）；<br>• 同一轮 UDP 接收队列中若伴随收到 `E\n` 或 `R\n`，**当轮所有 `C:` 帧强制丢弃**，杜绝复位竞态覆盖。 |
| **App → ESP32**<br>显式急停帧 | `E\n`（点击 `急停 STOP` 或切后台时突发 3 帧） | 立即切断 PWM（`IN1=IN2=0`）、清零斜坡/积分并退回 `DISARMED` 待命态，需重新回中 5 帧方可再次使能。 |
| **App → ESP32**<br>故障复位帧 | `R\n`（点击顶部红色故障胶囊时突发 3 帧） | 仅在故障源已消除（含电压 `>= 10.90V`）时清除故障锁存并退回 `DISARMED` 待命态（**绝不直接启动电机**）。 |
| **ESP32 → App**<br>状态遥测帧 | `T:<volt>,<rssi>,<faultCode>\n`<br>• `0`: 正常<br>• `1`～`4`: 左前/右前/左后/右后轮故障（堵转/卡滞/极性反接）<br>• `5`: 3S 电池欠压保护锁死<br>• `6`: **动力未接或电压采样断线锁止**（`<6.5V`） | 旧版 App 只读前 2 项不受影响；新版 App 解析 `faultCode` 驱动顶部红色告警胶囊与一键复位交互。 |

---

## 五、 ESP32-S3 完整固件升级代码 (`firmware/esp32_car/`)

* 保持不变的文件：`firmware/platformio.ini`、`firmware/esp32_car/camera_stream.h`、`firmware/esp32_car/camera_stream.cpp`。
* 以下 **6 个完整源文件**直接覆盖替换对应路径，零省略号，同时兼容 Arduino-ESP32 Core 2.x 与 3.x / 4.x。

### 1. `firmware/esp32_car/config.h`

```cpp
#pragma once
// ESP32-S3-N16R8 4WD 麦克纳姆轮 FPV 机甲遥控系统集中配置 (v2 双审计安全闭环版)
// 硬件: 4x GM37-520 (12V 320RPM-i30, 11PPR霍尔) + 四路 AT8236 PWM直驱 + 3S 锂电(配BMS)

// ======================== 0. 调试与端子降额安全编译门禁 ========================
// 严禁在实车运行时开启! 设为 1 仅用于纯 USB 无电池桌面验证通信状态机(此时物理PWM被硬锁为0)
#define BENCH_USB_NO_BATTERY_MODE  0

// 若驱动板电机动力未分离、仍走 2A 额定的 PH2.0-6P 插座，必须设为 1 启用最弱环节降额!
// 若电机 M+/M- 已走独立大电流端子(KF301/XH2.54/焊盘直焊)且实测散热达标，可设为 0。
#define CONNECTOR_DERATE_2A_MODE   1

// Stage 3 单轮/四轮架空开环极性校准开关: 设为 1 时跳过 PID 闭环，直接按摇杆比例开环输出
#define OPEN_LOOP_CALIB_MODE       0

// ======================== 1. Wi-Fi SoftAP 与网络端口 ========================
#define AP_SSID                    "ESP32_S3_CAR"
#define AP_PASS                    "12345678"
#define AP_CHANNEL                 6
#define AP_MAX_CONN                4
#define AP_IP_ADDR                 192, 168, 4, 1
#define AP_GW_ADDR                 192, 168, 4, 1
#define AP_SUBNET_ADDR             255, 255, 255, 0

#define UDP_PORT                   8888
#define STREAM_HTTP_PORT           81
#define CMD_TIMEOUT_MS             300     // 超过 300ms 未收到有效控制包立即掉电退回 DISARMED
#define ARM_NEUTRAL_FRAMES         5       // 待命态需连续收到 5 帧真实回中指令才解锁 ARMED
#define CONTROL_DEADZONE           8       // ±8% 中心死区
#define SERIAL_BAUD                115200

// ======================== 2. 底盘机械与编码器参数 ========================
#define WHEEL_DIAMETER_M           0.080f  // 80mm 麦克纳姆轮
#define WHEELBASE_M                0.125f  // 前后轴距 125mm
#define TRACK_WIDTH_M              0.190f  // 左右轮距 190mm
#define ENC_BASE_PPR               11      // 11 线霍尔编码器
#define MOTOR_GEAR_RATIO           30      // 减速比 1:30 (i30)
#define ENC_QUAD_MULT              4       // AB 相 4 倍频正交解码 (1320 ticks/rev)

// ======================== 3. 四路 AT8236 驱动与编码器安全引脚 ========================
// 轮序: 0=FL(左前), 1=FR(右前), 2=RL(左后), 3=RR(右后)
#define PIN_M1_IN1                 4
#define PIN_M1_IN2                 5
#define PIN_M2_IN1                 6
#define PIN_M2_IN2                 7
#define PIN_M3_IN1                 15
#define PIN_M3_IN2                 16
#define PIN_M4_IN1                 17
#define PIN_M4_IN2                 18

// 铁律: 编码器 VCC 必须接 3.3V，且上电接入前须悬空实测 A/B 高电平 <= 3.3V (无板载5V上拉)!
#define PIN_ENC1_A                 10
#define PIN_ENC1_B                 11
#define PIN_ENC2_A                 12
#define PIN_ENC2_B                 13
#define PIN_ENC3_A                 14
#define PIN_ENC3_B                 21
#define PIN_ENC4_A                 39
#define PIN_ENC4_B                 40

// 装车极性校准（Stage 3 架空校准时，若某轮转向或编码器正负相反则改为 -1）
#define M1_DIR_SIGN                1
#define M2_DIR_SIGN                1
#define M3_DIR_SIGN                1
#define M4_DIR_SIGN                1

#define ENC1_DIR_SIGN              1
#define ENC2_DIR_SIGN              1
#define ENC3_DIR_SIGN              1
#define ENC4_DIR_SIGN              1

// ======================== 4. PWM 调制、换向互锁与全向闭环参数 ========================
#define CTRL_PERIOD_MS             20      // Core 1 独立 50Hz 确定性控制周期
#define MOTOR_PWM_FREQ_HZ          20000   // 20kHz 静音慢衰减驱动
#define MOTOR_PWM_RES_BITS         10      // 0 ~ 1023

#if CONNECTOR_DERATE_2A_MODE
  #define PWM_SAFE_LIMIT           0.68f   // PH2.0 2A 降额模式最大占空比上限 68%
  #define MAX_VX_MPS               0.72f   // 降额模式狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.52f   // 降额模式狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             2.80f   // 降额模式狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            0.85f   // 单轮饱和线速度上限 (m/s)
#else
  #define PWM_SAFE_LIMIT           0.85f   // 独立动力端子模式最大占空比上限 85%
  #define MAX_VX_MPS               0.90f   // 狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.65f   // 狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             3.50f   // 狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            1.05f   // 单轮饱和线速度上限 (m/s)
#endif

#define ECO_SPEED_SCALE            0.50f   // 经济模式限速比例 (50%)

// 目标环绕（Orbit）专属参数
#define ORBIT_TANGENT_MPS          0.40f   // 狂暴档环绕切向速度 (经济档自动×0.5)
#define ORBIT_RADIUS_M             0.55f   // 目标环绕中心距车体中心半径 (m)

// 三轴非对称斜坡限幅（平滑起步与减速，配合慢衰减抑制母线电压抬升）
#define ACCEL_VX_LIMIT             0.90f
#define DECEL_VX_LIMIT             2.00f
#define ACCEL_VY_LIMIT             0.65f
#define DECEL_VY_LIMIT             1.60f
#define ACCEL_WZ_LIMIT             3.20f
#define DECEL_WZ_LIMIT             5.00f

// 逐轮过零换向互锁参数（杜绝高速反打 2x 堵转电流冲击）
#define REVERSAL_HOLD_CYCLES       3       // 换向强制慢衰减制动最少保持 3 周期 (60ms)
#define REVERSAL_SAFE_MPS          0.08f   // 实测轮速降至 0.08 m/s 以下才允许施加反向驱动

// 四轮独立速度闭环 PI + 前馈参数（匹配 20kHz 慢衰减线性区）
#define PID_KFF                    0.82f
#define PID_KP                     0.50f
#define PID_KI                     1.50f
#define PID_INT_LIMIT              0.32f

// 三重电机故障锁死保护（160ms 滑动窗口净位移，免疫编码器边界抖动）
#define STALL_WINDOW_CYCLES        8       // 8 周期 (160ms) 滑动窗口
#define STALL_WINDOW_MAX_TICKS     12      // 160ms 内净位移 <= 12 ticks 判定为未有效转动
#define STALL_HIGH_PWM_RATIO       0.32f   // 高占空比快速堵转监测阈值 (32%)
#define STALL_HIGH_CONFIRM_CYCLES  12      // 高占空比卡死 240ms 立即四轮同步断电锁存
#define STALL_LOW_PWM_RATIO        0.15f   // 低占空比闷流卡滞监测阈值 (15%, 保护端子与绕组)
#define STALL_LOW_CONFIRM_CYCLES   40      // 低占空比卡滞 800ms 同步断电锁存
#define POLARITY_FAULT_PWM_RATIO   0.25f   // 极性反接自检阈值 (25%)
#define POLARITY_FAULT_MIN_MPS     0.10f   // 实测反向速度超过 0.10 m/s
#define POLARITY_CONFIRM_CYCLES    8       // 连续 160ms 正反馈反转立即锁死防暴冲

// ======================== 5. 外设与 3S 锂电采样/欠压锁存保护 ========================
#define PIN_ONBOARD_RGB            48      // DevKitC-1 板载 WS2812 RGB（v1.1 板可改为 38）
#define PIN_HEADLIGHT              -1      // 外接车灯 MOSFET 引脚（-1 未接）
#define PIN_BUZZER                 2       // 3.3V 有源蜂鸣器（高电平响；未接设为 -1）
#define PIN_VBAT_ADC               1       // ADC1_CH0，47kΩ+10kΩ (5.7:1) 分压采样
#define VBAT_DIVIDER_RATIO         5.70f   // (47 + 10) / 10 = 5.70

// 废除 <=5.5V 自动旁路! 实车模式下低于 6.50V 一律判为采样断线或未接动力电并锁死驱动
#define VBAT_SENSOR_MIN_V          6.50f
#define VBAT_SENSOR_FAULT_CYCLES   10      // 连续 200ms < 6.50V 锁存采样异常/未接动力故障

// 兼顾无保护板单节压差余量的保守 3S 阈值（装车仍强烈建议配 3S 逐节 BMS）
#define VBAT_WARN_V                10.80f  // 3.60V/片 间歇声光预警
#define VBAT_CUTOFF_V              10.50f  // 3.50V/片 强制欠压停机并永久锁存(不自动恢复!)
#define VBAT_RECOVER_V             10.95f  // 手动复位 R 允许放行的最低安全电压 (3.65V/片)
#define VBAT_CUTOFF_CYCLES         40      // 持续 0.8s 低于 10.50V 切断锁死

// ======================== 6. 图传开关（本板 8 路 LEDC 已满，必须保持 0） ========================
#define ENABLE_CAMERA              0
```

### 2. `firmware/esp32_car/peripherals.h`

```cpp
#pragma once
#include <Arduino.h>

enum SafetyAlertLevel : uint8_t {
  ALERT_NONE = 0,
  ALERT_LOW_VOLT_WARN,
  ALERT_STALL_FAULT,
  ALERT_LOW_VOLT_CUTOFF,
  ALERT_SENSOR_OR_POWER_FAULT
};

void headlightInit();
void headlightSet(bool on);
bool headlightIsOn();

void buzzerInit();
void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz);

void batteryInit();
float batterySampleRawVoltage();
void batterySetFilteredVoltage(float v);
float batteryReadVoltage();

int wifiGetClientRssi();
```

### 3. `firmware/esp32_car/peripherals.cpp`

```cpp
#include "peripherals.h"
#include "config.h"
#include <esp_wifi.h>
#include <esp_arduino_version.h>

static volatile bool g_lightState = false;
static uint8_t lastRgbR = 255, lastRgbG = 255, lastRgbB = 255;
static bool lastBuzzerOn = false;

static portMUX_TYPE g_vbatMux = portMUX_INITIALIZER_UNLOCKED;
static float g_filteredVbat = 0.0f;

static void writeRgbIfChanged(uint8_t r, uint8_t g, uint8_t b) {
#if PIN_ONBOARD_RGB >= 0
  if (r == lastRgbR && g == lastRgbG && b == lastRgbB) return;
  lastRgbR = r;
  lastRgbG = g;
  lastRgbB = b;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(PIN_ONBOARD_RGB, r, g, b);
#else
  neopixelWrite(PIN_ONBOARD_RGB, r, g, b);
#endif
#else
  (void)r;
  (void)g;
  (void)b;
#endif
}

static void writeBuzzerIfChanged(bool on) {
#if PIN_BUZZER >= 0
  if (on == lastBuzzerOn) return;
  lastBuzzerOn = on;
  digitalWrite(PIN_BUZZER, on ? HIGH : LOW);
#else
  (void)on;
#endif
}

static void applyNormalHeadlight() {
  bool on = g_lightState;
  uint8_t level = on ? 180 : 0;
  writeRgbIfChanged(level, level, level);
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

void headlightInit() {
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, LOW);
  pinMode(PIN_HEADLIGHT, OUTPUT);
#endif
  g_lightState = false;
  applyNormalHeadlight();
}

void headlightSet(bool on) {
  g_lightState = on;
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

bool headlightIsOn() {
  return g_lightState;
}

void buzzerInit() {
#if PIN_BUZZER >= 0
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_BUZZER, OUTPUT);
  lastBuzzerOn = false;
#endif
}

void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz) {
  switch (level) {
    case ALERT_STALL_FAULT: {
      // 堵转/卡滞/极性故障: 红灯 + 蜂鸣器 5Hz 急促双闪鸣响
      bool phase = ((tick50Hz / 5) % 2) == 0;
      writeRgbIfChanged(phase ? 220 : 0, 0, 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_LOW_VOLT_CUTOFF: {
      // 欠压锁死: 紫红灯 + 蜂鸣器 ~2Hz 持续告警
      bool phase = ((tick50Hz / 12) % 2) == 0;
      writeRgbIfChanged(phase ? 200 : 0, 0, phase ? 140 : 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_SENSOR_OR_POWER_FAULT: {
      // 采样断线或未接 12V 动力电: 琥珀黄灯慢闪，蜂鸣器仅每 3 秒短提示 1 声避免桌面吵闹
      bool ledPhase = ((tick50Hz / 25) % 2) == 0;
      bool shortPip = (tick50Hz % 150) < 4;
      writeRgbIfChanged(ledPhase ? 180 : 0, ledPhase ? 90 : 0, 0);
      writeBuzzerIfChanged(shortPip);
      break;
    }
    case ALERT_LOW_VOLT_WARN: {
      // 低电量预警: 每 2 秒短鸣一次并闪橙光
      bool beep = (tick50Hz % 100) < 8;
      writeBuzzerIfChanged(beep);
      if (beep) {
        writeRgbIfChanged(200, 110, 0);
      } else {
        applyNormalHeadlight();
      }
      break;
    }
    case ALERT_NONE:
    default:
      writeBuzzerIfChanged(false);
      applyNormalHeadlight();
      break;
  }
}

void batteryInit() {
#if PIN_VBAT_ADC >= 0
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);
#endif
}

float batterySampleRawVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  uint32_t mvSum = 0;
  for (int i = 0; i < 4; ++i) {
    mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
  }
  return ((mvSum / 4.0f) / 1000.0f) * VBAT_DIVIDER_RATIO;
#endif
}

void batterySetFilteredVoltage(float v) {
  portENTER_CRITICAL(&g_vbatMux);
  g_filteredVbat = v;
  portEXIT_CRITICAL(&g_vbatMux);
}

float batteryReadVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  portENTER_CRITICAL(&g_vbatMux);
  float v = g_filteredVbat;
  portEXIT_CRITICAL(&g_vbatMux);
  return v;
#endif
}

int wifiGetClientRssi() {
  wifi_sta_list_t staList;
  memset(&staList, 0, sizeof(staList));
  if (esp_wifi_ap_get_sta_list(&staList) == ESP_OK && staList.num > 0) {
    return (int)staList.sta[0].rssi;
  }
  return 0;
}
```

### 4. `firmware/esp32_car/motor.h`

```cpp
#pragma once
#include <Arduino.h>

enum MotorFault : uint8_t {
  MOTOR_FAULT_NONE        = 0,
  MOTOR_FAULT_STALL_FL    = 1,
  MOTOR_FAULT_STALL_FR    = 2,
  MOTOR_FAULT_STALL_RL    = 3,
  MOTOR_FAULT_STALL_RR    = 4,
  MOTOR_FAULT_LOW_VOLT    = 5,
  MOTOR_FAULT_VBAT_SENSOR = 6   // 动力未接或电压分压采样线断路 (< 6.5V)
};

enum OrbitMacro : uint8_t {
  MACRO_NONE        = 0,
  MACRO_ORBIT_LEFT  = 1,
  MACRO_ORBIT_RIGHT = 2
};

struct MotorTelemetry {
  float      wheelRpm[4];      // FL, FR, RL, RR 实测转速 (RPM)
  int        wheelPwmPct[4];   // FL, FR, RL, RR 输出占空比 (-100 ~ +100)
  float      batteryVolt;
  bool       lowVoltWarn;
  bool       watchdogTripped;
  bool       armed;            // 是否已完成回中握手处于使能态
  bool       moving;
  MotorFault fault;
};

void motorInit();

// 显式急停锁止（退回 DISARMED 待命态，切断 H 桥激励，须重新连续回中才可使能）
void motorEmergencyDisarm();

// 新版 3-DOF + 宏指令入口（每次调用携带新鲜控制帧序号用于回中解锁握手）
void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro);

// 物理速度入口（供后续串口 / 类脑导航 / ROS2 直接调用）
void motorSetVelocity(float vxMps, float vyMps, float wzRadps);

// 响应 App 手动「复位」按钮：仅在安全前提满足时清故障退回 DISARMED 待命态（不直接启动电机）
void motorRequestFaultReset();

bool motorIsMoving();
bool motorIsArmed();
MotorFault motorGetFault();
const char* motorFaultToString(MotorFault fault);
void motorGetTelemetry(MotorTelemetry& out);
```

### 5. `firmware/esp32_car/motor.cpp`

```cpp
#include "motor.h"
#include "config.h"
#include "peripherals.h"
#include <esp_arduino_version.h>

static constexpr float WHEEL_CIRCUMFERENCE_M = PI * WHEEL_DIAMETER_M;
static constexpr float KINEMATIC_L           = (WHEELBASE_M * 0.5f) + (TRACK_WIDTH_M * 0.5f);
static constexpr float TICKS_PER_REV         = (float)(ENC_BASE_PPR * MOTOR_GEAR_RATIO * ENC_QUAD_MULT);
static constexpr float CTRL_DT_S             = CTRL_PERIOD_MS / 1000.0f;
static constexpr uint32_t PWM_MAX_VAL        = (1UL << MOTOR_PWM_RES_BITS) - 1UL;

static constexpr uint8_t MOTOR_IN1_PIN[4] = {PIN_M1_IN1, PIN_M2_IN1, PIN_M3_IN1, PIN_M4_IN1};
static constexpr uint8_t MOTOR_IN2_PIN[4] = {PIN_M1_IN2, PIN_M2_IN2, PIN_M3_IN2, PIN_M4_IN2};
static constexpr int8_t  MOTOR_DIR_SIGN[4] = {M1_DIR_SIGN, M2_DIR_SIGN, M3_DIR_SIGN, M4_DIR_SIGN};

// ★ P0 修复: 所有被 IRAM_ATTR 编码器中断读取的数组必须标记 DRAM_ATTR 驻留内部 SRAM，
// 防止 Wi-Fi 写 NVS / Flash 关闭 Cache 期间触发 Guru Meditation 崩溃!
static DRAM_ATTR const uint8_t ENC_A_PIN[4]    = {PIN_ENC1_A, PIN_ENC2_A, PIN_ENC3_A, PIN_ENC4_A};
static DRAM_ATTR const uint8_t ENC_B_PIN[4]    = {PIN_ENC1_B, PIN_ENC2_B, PIN_ENC3_B, PIN_ENC4_B};
static DRAM_ATTR const int8_t  ENC_DIR_SIGN[4] = {ENC1_DIR_SIGN, ENC2_DIR_SIGN, ENC3_DIR_SIGN, ENC4_DIR_SIGN};
static DRAM_ATTR const int8_t  QEM_LUT[16]     = {
   0,  1, -1,  0,
  -1,  0,  0,  1,
   1,  0,  0, -1,
   0, -1,  1,  0
};

static volatile int32_t g_encTicks[4]     = {0, 0, 0, 0};
static volatile uint8_t g_encPrevState[4] = {0, 0, 0, 0};
static portMUX_TYPE g_encMux = portMUX_INITIALIZER_UNLOCKED;

struct SharedControl {
  float    targetVx        = 0.0f;
  float    targetVy        = 0.0f;
  float    targetWz        = 0.0f;
  uint32_t neutralFrameSeq = 0;     // 收到真实回中帧时递增
  uint32_t lastCmdMs       = 0;
  bool     hasEverGotCmd   = false;
  bool     disarmReq       = false;
  bool     manualResetReq  = false;

  MotorTelemetry telem = {};
};

static SharedControl g_ctrl;
static portMUX_TYPE g_ctrlMux = portMUX_INITIALIZER_UNLOCKED;

// ======================== 编码器 4x 正交中断 (全驻留 IRAM + DRAM) ========================
static inline void IRAM_ATTR updateEncoderISR(uint8_t idx) {
  uint8_t a = (uint8_t)digitalRead(ENC_A_PIN[idx]);
  uint8_t b = (uint8_t)digitalRead(ENC_B_PIN[idx]);
  uint8_t curr = (a << 1) | b;
  uint8_t lutIdx = (g_encPrevState[idx] << 2) | curr;
  g_encTicks[idx] += (int32_t)QEM_LUT[lutIdx] * (int32_t)ENC_DIR_SIGN[idx];
  g_encPrevState[idx] = curr;
}

static void IRAM_ATTR isrEnc0() { updateEncoderISR(0); }
static void IRAM_ATTR isrEnc1() { updateEncoderISR(1); }
static void IRAM_ATTR isrEnc2() { updateEncoderISR(2); }
static void IRAM_ATTR isrEnc3() { updateEncoderISR(3); }

static void initEncoders() {
  void (*isrs[4])() = {isrEnc0, isrEnc1, isrEnc2, isrEnc3};
  for (int i = 0; i < 4; ++i) {
    pinMode(ENC_A_PIN[i], INPUT_PULLUP);
    pinMode(ENC_B_PIN[i], INPUT_PULLUP);
    g_encPrevState[i] = ((uint8_t)digitalRead(ENC_A_PIN[i]) << 1) | (uint8_t)digitalRead(ENC_B_PIN[i]);
    attachInterrupt(digitalPinToInterrupt(ENC_A_PIN[i]), isrs[i], CHANGE);
    attachInterrupt(digitalPinToInterrupt(ENC_B_PIN[i]), isrs[i], CHANGE);
  }
}

static void readAndClearEncoders(int32_t outDelta[4]) {
  portENTER_CRITICAL(&g_encMux);
  for (int i = 0; i < 4; ++i) {
    outDelta[i] = g_encTicks[i];
    g_encTicks[i] = 0;
  }
  portEXIT_CRITICAL(&g_encMux);
}

// ======================== AT8236 底层 PWM 与安全关断 ========================
static void writePwmPin(uint8_t motorIdx, uint8_t subCh, uint32_t duty) {
#if BENCH_USB_NO_BATTERY_MODE
  (void)motorIdx;
  (void)subCh;
  (void)duty;
  return; // 纯 USB 桌面验证模式物理硬锁驱动为 LOW
#else
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  uint8_t pin = (subCh == 0) ? MOTOR_IN1_PIN[motorIdx] : MOTOR_IN2_PIN[motorIdx];
  ledcWrite(pin, duty);
#else
  ledcWrite(motorIdx * 2 + subCh, duty);
#endif
#endif
}

static void initMotorPwmHardware() {
  // 先强制拉低锁死 GPIO 输出电平，再挂载 LEDC 防止启动瞬态毛刺
  for (int i = 0; i < 4; ++i) {
    digitalWrite(MOTOR_IN1_PIN[i], LOW);
    digitalWrite(MOTOR_IN2_PIN[i], LOW);
    pinMode(MOTOR_IN1_PIN[i], OUTPUT);
    pinMode(MOTOR_IN2_PIN[i], OUTPUT);
#if !BENCH_USB_NO_BATTERY_MODE
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttachChannel(MOTOR_IN1_PIN[i], MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS, i * 2);
    ledcAttachChannel(MOTOR_IN2_PIN[i], MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS, i * 2 + 1);
#else
    ledcSetup(i * 2,     MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS);
    ledcSetup(i * 2 + 1, MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS);
    ledcAttachPin(MOTOR_IN1_PIN[i], i * 2);
    ledcAttachPin(MOTOR_IN2_PIN[i], i * 2 + 1);
#endif
    writePwmPin(i, 0, 0);
    writePwmPin(i, 1, 0);
#endif
  }
}

// IN1=0, IN2=0: 高阻滑行并使 AT8236 进入禁用休眠态 (用于待命、急停与故障切断)
static void stopAllMotorsCoast() {
  for (int i = 0; i < 4; ++i) {
    writePwmPin(i, 0, 0);
    writePwmPin(i, 1, 0);
  }
}

// IN1=1, IN2=1: 下管双导通慢衰减动态制动 (换向过零互锁过渡专用，动能耗散于内阻，不抬升 VM!)
static void brakeSingleMotorSlowDecay(uint8_t i) {
  writePwmPin(i, 0, PWM_MAX_VAL);
  writePwmPin(i, 1, PWM_MAX_VAL);
}

// 正常闭环运行采用 AT8236 慢衰减调制 (1 / 1-PWM)，电流连续、低速扭矩线性且抑制减速 VM 回灌
static void setSingleMotorSlowDecay(uint8_t i, float dutyNorm) {
  float d = constrain(dutyNorm, -PWM_SAFE_LIMIT, PWM_SAFE_LIMIT) * (float)MOTOR_DIR_SIGN[i];
  uint32_t pwm = (uint32_t)(fabsf(d) * (float)PWM_MAX_VAL);
  if (pwm < 16) {
    writePwmPin(i, 0, 0);
    writePwmPin(i, 1, 0);
  } else if (d > 0.0f) {
    writePwmPin(i, 0, PWM_MAX_VAL);
    writePwmPin(i, 1, PWM_MAX_VAL - pwm);
  } else {
    writePwmPin(i, 0, PWM_MAX_VAL - pwm);
    writePwmPin(i, 1, PWM_MAX_VAL);
  }
}

static float slewLimitAsym(float current, float target, float accelLimit, float decelLimit, float dt) {
  float diff = target - current;
  bool isAccelerating = (current * target >= 0.0f) && (fabsf(target) > fabsf(current));
  float maxDelta = (isAccelerating ? accelLimit : decelLimit) * dt;
  if (diff > maxDelta)  return current + maxDelta;
  if (diff < -maxDelta) return current - maxDelta;
  return target;
}

static int applyDeadzoneRemap(int val) {
  val = constrain(val, -100, 100);
  int a = abs(val);
  if (a <= CONTROL_DEADZONE) return 0;
  int mapped = ((a - CONTROL_DEADZONE) * 100 + (100 - CONTROL_DEADZONE) / 2) / (100 - CONTROL_DEADZONE);
  mapped = constrain(mapped, 1, 100);
  return (val > 0) ? mapped : -mapped;
}

// ======================== Core 1: 50Hz 确定性闭环与安全状态机任务 ========================
static void motorControlTask(void* pvParameters) {
  (void)pvParameters;
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t periodTicks = pdMS_TO_TICKS(CTRL_PERIOD_MS);

  float rampVx = 0.0f, rampVy = 0.0f, rampWz = 0.0f;
  float pidIntegral[4]        = {0, 0, 0, 0};
  int   highStallCounter[4]   = {0, 0, 0, 0};
  int   lowStallCounter[4]    = {0, 0, 0, 0};
  int   polarityCounter[4]    = {0, 0, 0, 0};
  int8_t  activeWheelDir[4]   = {0, 0, 0, 0};
  uint8_t reversalHoldCnt[4]  = {0, 0, 0, 0};

  int32_t tickWindow[4][STALL_WINDOW_CYCLES] = {};
  uint8_t winHead = 0;

  MotorFault activeFault = MOTOR_FAULT_NONE;
  bool     isArmed              = false;
  uint32_t lastSeenNeutralSeq   = 0;
  uint8_t  freshNeutralCount    = 0;

  float filteredVbat       = 0.0f;
  bool  vbatInitialized    = false;
  int   lowVoltCounter     = 0;
  int   sensorFaultCounter = 0;

  bool     prevWatchdogLogged = false;
  uint32_t tick50Hz           = 0;

  auto resetMotionStates = [&]() {
    rampVx = rampVy = rampWz = 0.0f;
    for (int i = 0; i < 4; ++i) {
      pidIntegral[i]      = 0.0f;
      highStallCounter[i] = 0;
      lowStallCounter[i]  = 0;
      polarityCounter[i]  = 0;
      activeWheelDir[i]   = 0;
      reversalHoldCnt[i]  = 0;
      for (int k = 0; k < STALL_WINDOW_CYCLES; ++k) {
        tickWindow[i][k] = 0;
      }
    }
  };

  while (true) {
    vTaskDelayUntil(&lastWakeTime, periodTicks);
    tick50Hz++;
    uint32_t now = millis();

    // 1. 读取编码器增量并维护 160ms 滑动窗口净位移
    int32_t deltaTicks[4];
    readAndClearEncoders(deltaTicks);
    float actualMps[4];
    float actualRpm[4];
    int32_t windowNetTicks[4] = {0, 0, 0, 0};

    for (int i = 0; i < 4; ++i) {
      tickWindow[i][winHead] = deltaTicks[i];
      for (int k = 0; k < STALL_WINDOW_CYCLES; ++k) {
        windowNetTicks[i] += tickWindow[i][k];
      }
      float revPerSec = ((float)deltaTicks[i] / TICKS_PER_REV) / CTRL_DT_S;
      actualMps[i] = revPerSec * WHEEL_CIRCUMFERENCE_M;
      actualRpm[i] = revPerSec * 60.0f;
    }
    winHead = (winHead + 1) % STALL_WINDOW_CYCLES;

    // 2. 电池电压滤波、采样断线锁止与 3S 欠压永久锁存 (绝不自动恢复!)
    float rawVbat = batterySampleRawVoltage();
    if (!vbatInitialized) {
      filteredVbat = rawVbat;
      vbatInitialized = true;
    } else {
      filteredVbat = filteredVbat * 0.88f + rawVbat * 0.12f;
    }
    batterySetFilteredVoltage(filteredVbat);

    bool lowVoltWarn = false;
#if !BENCH_USB_NO_BATTERY_MODE
    if (filteredVbat < VBAT_SENSOR_MIN_V) {
      lowVoltCounter = 0;
      if (++sensorFaultCounter >= VBAT_SENSOR_FAULT_CYCLES) {
        sensorFaultCounter = VBAT_SENSOR_FAULT_CYCLES;
        if (activeFault != MOTOR_FAULT_VBAT_SENSOR) {
          stopAllMotorsCoast();
          activeFault = MOTOR_FAULT_VBAT_SENSOR;
          isArmed = false;
          freshNeutralCount = 0;
          resetMotionStates();
          Serial.printf("[保护] 动力未接或电压采样断线 (V=%.2fV < %.2fV)，已锁止驱动!\n",
                        filteredVbat, VBAT_SENSOR_MIN_V);
        }
      }
    } else {
      sensorFaultCounter = 0;
      if (filteredVbat < VBAT_WARN_V) {
        lowVoltWarn = true;
      }
      if (filteredVbat < VBAT_CUTOFF_V) {
        if (++lowVoltCounter >= VBAT_CUTOFF_CYCLES) {
          lowVoltCounter = VBAT_CUTOFF_CYCLES;
          if (activeFault != MOTOR_FAULT_LOW_VOLT) {
            stopAllMotorsCoast();
            activeFault = MOTOR_FAULT_LOW_VOLT;
            isArmed = false;
            freshNeutralCount = 0;
            resetMotionStates();
            Serial.printf("[保护] 3S 电池欠压锁死 (V=%.2fV < %.2fV)，请立即停机充电!\n",
                          filteredVbat, VBAT_CUTOFF_V);
          }
        }
      } else {
        lowVoltCounter = 0;
      }
    }
#endif

    // 3. 拉取共享指令与急停/复位请求
    float cmdVx, cmdVy, cmdWz;
    uint32_t neutralSeq, lastCmdMs;
    bool hasEverGotCmd, disarmReq, manualResetReq;

    portENTER_CRITICAL(&g_ctrlMux);
    cmdVx          = g_ctrl.targetVx;
    cmdVy          = g_ctrl.targetVy;
    cmdWz          = g_ctrl.targetWz;
    neutralSeq     = g_ctrl.neutralFrameSeq;
    lastCmdMs      = g_ctrl.lastCmdMs;
    hasEverGotCmd  = g_ctrl.hasEverGotCmd;
    disarmReq      = g_ctrl.disarmReq;
    manualResetReq = g_ctrl.manualResetReq;
    g_ctrl.disarmReq      = false;
    g_ctrl.manualResetReq = false;
    portEXIT_CRITICAL(&g_ctrlMux);

    // 4. 显式急停与 300ms 看门狗失联检查 (失联立即退回 DISARMED，绝不伪造回中!)
    if (disarmReq) {
      stopAllMotorsCoast();
      isArmed = false;
      freshNeutralCount = 0;
      lastSeenNeutralSeq = neutralSeq;
      resetMotionStates();
      Serial.println("[安全] 收到急停指令，已切断输出并退回待命态 (DISARMED)");
    }

    bool watchdogTripped = (!hasEverGotCmd) || ((now - lastCmdMs) > CMD_TIMEOUT_MS);
    if (watchdogTripped) {
      if (hasEverGotCmd && !prevWatchdogLogged && (isArmed || fabsf(rampVx) > 0.01f)) {
        Serial.println("[安全] 300ms 看门狗失联触发，切断输出并退回待命态");
        prevWatchdogLogged = true;
      }
      stopAllMotorsCoast();
      isArmed = false;
      freshNeutralCount = 0;
      lastSeenNeutralSeq = neutralSeq;
      cmdVx = cmdVy = cmdWz = 0.0f;
      resetMotionStates();
    } else {
      prevWatchdogLogged = false;
    }

    // 5. 手动复位请求处理: 仅在安全前提满足时清故障退回 DISARMED 待命态，不直接使能电机!
    if (manualResetReq && activeFault != MOTOR_FAULT_NONE) {
#if BENCH_USB_NO_BATTERY_MODE
      bool powerSafeToClear = true;
#else
      bool powerSafeToClear = false;
      if (activeFault == MOTOR_FAULT_LOW_VOLT || activeFault == MOTOR_FAULT_VBAT_SENSOR) {
        powerSafeToClear = (filteredVbat >= VBAT_RECOVER_V);
      } else {
        powerSafeToClear = (filteredVbat >= VBAT_CUTOFF_V);
      }
#endif
      if (powerSafeToClear) {
        Serial.printf("[安全] 复位成功，已清除故障 %s -> 进入待命态(需摇杆回中解锁)\n",
                      motorFaultToString(activeFault));
        activeFault = MOTOR_FAULT_NONE;
        lowVoltCounter = 0;
        sensorFaultCounter = 0;
        isArmed = false;
        freshNeutralCount = 0;
        lastSeenNeutralSeq = neutralSeq;
        resetMotionStates();
      } else {
        Serial.printf("[拒绝复位] 当前电压 V=%.2fV 未达安全恢复阈值 %.2fV，保持锁止!\n",
                      filteredVbat, VBAT_RECOVER_V);
      }
    }

    // 6. DISARMED -> ARMED 新鲜真实回中帧握手
    if (activeFault == MOTOR_FAULT_NONE && !watchdogTripped && !isArmed) {
      bool cmdIsZero = (fabsf(cmdVx) < 0.001f && fabsf(cmdVy) < 0.001f && fabsf(cmdWz) < 0.001f);
      if (cmdIsZero && neutralSeq != lastSeenNeutralSeq) {
        lastSeenNeutralSeq = neutralSeq;
        if (++freshNeutralCount >= ARM_NEUTRAL_FRAMES) {
          isArmed = true;
          freshNeutralCount = ARM_NEUTRAL_FRAMES;
          Serial.println("[安全] 连续收到新鲜回中帧，底盘已解锁使能 (ARMED)");
        }
      } else if (!cmdIsZero) {
        freshNeutralCount = 0;
        lastSeenNeutralSeq = neutralSeq;
      }
    }

    // 7. 运动学逆解、过零换向互锁、闭环 PID 与三重故障检测
    float outPwm[4] = {0, 0, 0, 0};
    bool isMoving = false;

    if (activeFault != MOTOR_FAULT_NONE || !isArmed ||
        (fabsf(cmdVx) < 0.005f && fabsf(cmdVy) < 0.005f && fabsf(cmdWz) < 0.005f &&
         fabsf(rampVx) < 0.005f && fabsf(rampVy) < 0.005f && fabsf(rampWz) < 0.005f)) {
      stopAllMotorsCoast();
      resetMotionStates();
    } else {
      rampVx = slewLimitAsym(rampVx, cmdVx, ACCEL_VX_LIMIT, DECEL_VX_LIMIT, CTRL_DT_S);
      rampVy = slewLimitAsym(rampVy, cmdVy, ACCEL_VY_LIMIT, DECEL_VY_LIMIT, CTRL_DT_S);
      rampWz = slewLimitAsym(rampWz, cmdWz, ACCEL_WZ_LIMIT, DECEL_WZ_LIMIT, CTRL_DT_S);

      // 俯视顶面 X 型麦轮标准逆运动学 (+Vx前, +Vy左, +Wz逆时针)
      float wTarget[4];
      wTarget[0] = rampVx - rampVy - rampWz * KINEMATIC_L; // FL
      wTarget[1] = rampVx + rampVy + rampWz * KINEMATIC_L; // FR
      wTarget[2] = rampVx + rampVy - rampWz * KINEMATIC_L; // RL
      wTarget[3] = rampVx - rampVy + rampWz * KINEMATIC_L; // RR

      float maxAbsTarget = 0.0f;
      for (int i = 0; i < 4; ++i) {
        float a = fabsf(wTarget[i]);
        if (a > maxAbsTarget) maxAbsTarget = a;
      }
      if (maxAbsTarget > MAX_WHEEL_MPS) {
        float scale = MAX_WHEEL_MPS / maxAbsTarget;
        for (int i = 0; i < 4; ++i) wTarget[i] *= scale;
      }

      MotorFault detectedFault = MOTOR_FAULT_NONE;
      const char* faultReason = "";
      bool brakingWheel[4] = {false, false, false, false};

      for (int i = 0; i < 4; ++i) {
        if (fabsf(wTarget[i]) < 0.015f) {
          pidIntegral[i]      = 0.0f;
          highStallCounter[i] = 0;
          lowStallCounter[i]  = 0;
          polarityCounter[i]  = 0;
          if (fabsf(actualMps[i]) < REVERSAL_SAFE_MPS) {
            activeWheelDir[i] = 0;
          }
          outPwm[i] = 0.0f;
          continue;
        }

        int8_t reqDir = (wTarget[i] > 0.0f) ? 1 : -1;

        // 逐轮过零换向互锁: 若与上一有效驱动方向相反，先执行慢衰减内阻制动卸能
        if (activeWheelDir[i] != 0 && reqDir != activeWheelDir[i]) {
          reversalHoldCnt[i] = REVERSAL_HOLD_CYCLES;
          activeWheelDir[i]  = 0;
          pidIntegral[i]     = 0.0f;
        }

        if (reversalHoldCnt[i] > 0 ||
            (activeWheelDir[i] == 0 && (reqDir * actualMps[i] < -REVERSAL_SAFE_MPS))) {
          if (reversalHoldCnt[i] > 0) reversalHoldCnt[i]--;
          pidIntegral[i]      = 0.0f;
          highStallCounter[i] = 0;
          lowStallCounter[i]  = 0;
          polarityCounter[i]  = 0;
          outPwm[i]           = 0.0f;
          brakingWheel[i]     = true;
          continue;
        }

        activeWheelDir[i] = reqDir;

#if OPEN_LOOP_CALIB_MODE
        outPwm[i] = constrain(wTarget[i] / MAX_WHEEL_MPS, -PWM_SAFE_LIMIT, PWM_SAFE_LIMIT);
#else
        float err = wTarget[i] - actualMps[i];
        pidIntegral[i] = constrain(pidIntegral[i] + err * PID_KI * CTRL_DT_S,
                                   -PID_INT_LIMIT, PID_INT_LIMIT);
        float u = PID_KFF * wTarget[i] + PID_KP * err + pidIntegral[i];
        outPwm[i] = constrain(u, -PWM_SAFE_LIMIT, PWM_SAFE_LIMIT);
#endif

        float absPwm = fabsf(outPwm[i]);
        int32_t absNetTicks = abs(windowNetTicks[i]);

        // (a) 电机/编码器极性反接正反馈飞车自检 (160ms)
        if (absPwm >= POLARITY_FAULT_PWM_RATIO &&
            (outPwm[i] * actualMps[i] < 0.0f) &&
            fabsf(actualMps[i]) >= POLARITY_FAULT_MIN_MPS) {
          if (++polarityCounter[i] >= POLARITY_CONFIRM_CYCLES) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            faultReason = "电机或编码器极性反接(正反馈反转)";
          }
        } else {
          polarityCounter[i] = 0;
        }

        // (b) 高占空比快速堵转保护 (240ms)
        if (absPwm >= STALL_HIGH_PWM_RATIO && absNetTicks <= STALL_WINDOW_MAX_TICKS) {
          if (++highStallCounter[i] >= STALL_HIGH_CONFIRM_CYCLES) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            faultReason = "大电流快速堵转";
          }
        } else {
          highStallCounter[i] = 0;
        }

        // (c) 低占空比持续闷流卡滞保护 (800ms，保护 2A PH2.0 端子与绕组)
        if (absPwm >= STALL_LOW_PWM_RATIO && absNetTicks <= STALL_WINDOW_MAX_TICKS) {
          if (++lowStallCounter[i] >= STALL_LOW_CONFIRM_CYCLES) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            faultReason = "低占空比持续卡滞过流";
          }
        } else {
          lowStallCounter[i] = 0;
        }
      }

      if (detectedFault != MOTOR_FAULT_NONE) {
        stopAllMotorsCoast();
        activeFault = detectedFault;
        isArmed = false;
        freshNeutralCount = 0;
        resetMotionStates();
        for (int i = 0; i < 4; ++i) outPwm[i] = 0.0f;
        Serial.printf("[保护] 触发 %s (%s) -> 四轮已高阻断电并永久锁存!\n",
                      motorFaultToString(activeFault), faultReason);
      } else {
        for (int i = 0; i < 4; ++i) {
          if (brakingWheel[i]) {
            brakeSingleMotorSlowDecay(i);
            isMoving = true;
          } else {
            setSingleMotorSlowDecay(i, outPwm[i]);
            if (fabsf(outPwm[i]) > 0.02f) isMoving = true;
          }
        }
      }
    }

    // 8. 声光状态机刷新
    SafetyAlertLevel alertLevel = ALERT_NONE;
    if (activeFault == MOTOR_FAULT_VBAT_SENSOR) {
      alertLevel = ALERT_SENSOR_OR_POWER_FAULT;
    } else if (activeFault == MOTOR_FAULT_LOW_VOLT) {
      alertLevel = ALERT_LOW_VOLT_CUTOFF;
    } else if (activeFault != MOTOR_FAULT_NONE) {
      alertLevel = ALERT_STALL_FAULT;
    } else if (lowVoltWarn) {
      alertLevel = ALERT_LOW_VOLT_WARN;
    }
    peripheralsUpdateSafetyAlert(alertLevel, tick50Hz);

    // 9. 回写线程安全遥测
    portENTER_CRITICAL(&g_ctrlMux);
    for (int i = 0; i < 4; ++i) {
      g_ctrl.telem.wheelRpm[i]    = actualRpm[i];
      g_ctrl.telem.wheelPwmPct[i] = (int)lroundf(outPwm[i] * 100.0f);
    }
    g_ctrl.telem.batteryVolt     = filteredVbat;
    g_ctrl.telem.lowVoltWarn     = lowVoltWarn;
    g_ctrl.telem.watchdogTripped = watchdogTripped;
    g_ctrl.telem.armed           = isArmed;
    g_ctrl.telem.moving          = isMoving;
    g_ctrl.telem.fault           = activeFault;
    portEXIT_CRITICAL(&g_ctrlMux);
  }
}

// ======================== 对外公开接口 ========================
void motorInit() {
  initMotorPwmHardware();
  stopAllMotorsCoast();
  initEncoders();

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.lastCmdMs = millis();
  g_ctrl.hasEverGotCmd = false;
  portEXIT_CRITICAL(&g_ctrlMux);

  xTaskCreatePinnedToCore(motorControlTask, "MotorCtrl50Hz", 4096, nullptr, 3, nullptr, 1);
}

void motorEmergencyDisarm() {
  stopAllMotorsCoast();
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx  = 0.0f;
  g_ctrl.targetVy  = 0.0f;
  g_ctrl.targetWz  = 0.0f;
  g_ctrl.disarmReq = true;
  g_ctrl.lastCmdMs = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro) {
  int thr = applyDeadzoneRemap(throttle);
  int str = applyDeadzoneRemap(steering);
  int stf = applyDeadzoneRemap(strafe);

  float modeScale = turboMode ? 1.0f : ECO_SPEED_SCALE;
  float vx = (thr / 100.0f) * MAX_VX_MPS * modeScale;
  float vy = 0.0f;
  float wz = 0.0f;

  if (macro == MACRO_ORBIT_LEFT) {
    // 向左环绕前方目标：车体左移(+Vy) + 车头顺时针右转(-Wz)
    vy = ORBIT_TANGENT_MPS * modeScale;
    wz = -vy / ORBIT_RADIUS_M;
  } else if (macro == MACRO_ORBIT_RIGHT) {
    // 向右环绕前方目标：车体右移(-Vy) + 车头逆时针左转(+Wz)
    vy = -ORBIT_TANGENT_MPS * modeScale;
    wz = -vy / ORBIT_RADIUS_M;
  } else {
    // App 右推 strafe>0 对应车体右移(-Vy)
    vy = -(stf / 100.0f) * MAX_VY_MPS * modeScale;
    // 纯倒车(无横移)保留汽车直觉倒车转向；含横移时采用 FPS 固定偏航手感
    float wzSign = (stf == 0 && thr < 0) ? 1.0f : -1.0f;
    wz = wzSign * (str / 100.0f) * MAX_WZ_RADPS * modeScale;
  }

  bool isNeutral = (thr == 0 && str == 0 && stf == 0 && macro == MACRO_NONE);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorSetVelocity(float vxMps, float vyMps, float wzRadps) {
  float vx = constrain(vxMps, -MAX_VX_MPS, MAX_VX_MPS);
  float vy = constrain(vyMps, -MAX_VY_MPS, MAX_VY_MPS);
  float wz = constrain(wzRadps, -MAX_WZ_RADPS, MAX_WZ_RADPS);
  bool isNeutral = (fabsf(vx) < 0.001f && fabsf(vy) < 0.001f && fabsf(wz) < 0.001f);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorRequestFaultReset() {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx       = 0.0f;
  g_ctrl.targetVy       = 0.0f;
  g_ctrl.targetWz       = 0.0f;
  g_ctrl.manualResetReq = true;
  g_ctrl.hasEverGotCmd  = true;
  g_ctrl.lastCmdMs      = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
}

bool motorIsMoving() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool m = g_ctrl.telem.moving;
  portEXIT_CRITICAL(&g_ctrlMux);
  return m;
}

bool motorIsArmed() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool a = g_ctrl.telem.armed;
  portEXIT_CRITICAL(&g_ctrlMux);
  return a;
}

MotorFault motorGetFault() {
  portENTER_CRITICAL(&g_ctrlMux);
  MotorFault f = g_ctrl.telem.fault;
  portEXIT_CRITICAL(&g_ctrlMux);
  return f;
}

const char* motorFaultToString(MotorFault fault) {
  switch (fault) {
    case MOTOR_FAULT_NONE:        return "OK";
    case MOTOR_FAULT_STALL_FL:    return "STALL_FL";
    case MOTOR_FAULT_STALL_FR:    return "STALL_FR";
    case MOTOR_FAULT_STALL_RL:    return "STALL_RL";
    case MOTOR_FAULT_STALL_RR:    return "STALL_RR";
    case MOTOR_FAULT_LOW_VOLT:    return "LOW_VOLT";
    case MOTOR_FAULT_VBAT_SENSOR: return "NO_12V_OR_ADC_OPEN";
    default:                      return "UNKNOWN";
  }
}

void motorGetTelemetry(MotorTelemetry& out) {
  portENTER_CRITICAL(&g_ctrlMux);
  out = g_ctrl.telem;
  portEXIT_CRITICAL(&g_ctrlMux);
}
```

### 6. `firmware/esp32_car/esp32_car.ino`

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "config.h"
#include "motor.h"
#include "peripherals.h"
#include "camera_stream.h"

static WiFiUDP udp;
static uint32_t lastLogMs = 0;
static bool lastLightLogged = false;
static int lastModeLogged = -1;
static bool lastArmedLogged = false;
static MotorFault lastFaultLogged = MOTOR_FAULT_NONE;

static int g_cachedLight = 0;
static int g_cachedMode  = 0;

enum PacketType : uint8_t {
  PKT_INVALID = 0,
  PKT_CONTROL,
  PKT_RESET,
  PKT_ESTOP
};

static PacketType parsePacket(const char* buf, int& throttle, int& steering,
                              int& light, int& speedMode, int& strafe, int& macro) {
  if (buf[0] == 'E' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_ESTOP;
  }
  if (buf[0] == 'R' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_RESET;
  }

  int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
  int matched = sscanf(buf, "C:%d,%d,%d,%d,%d,%d", &t, &s, &l, &m, &stf, &mac);
  if (matched < 4) {
    return PKT_INVALID;
  }

  throttle  = constrain(t, -100, 100);
  steering  = constrain(s, -100, 100);
  light     = (l != 0) ? 1 : 0;
  speedMode = (m != 0) ? 1 : 0;
  strafe    = (matched >= 5) ? constrain(stf, -100, 100) : 0;
  macro     = (matched >= 6) ? constrain(mac, 0, 2) : 0;
  return PKT_CONTROL;
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(250);
  Serial.println("\n=== ESP32-S3-N16R8 4WD 麦轮全向闭环安全固件 v2 启动 ===");
  Serial.printf("[系统] PSRAM=%s, FreePSRAM=%u bytes, FreeHeap=%u bytes\n",
                psramFound() ? "可用" : "不可用",
                (unsigned int)ESP.getFreePsram(),
                (unsigned int)ESP.getFreeHeap());
#if BENCH_USB_NO_BATTERY_MODE
  Serial.println("[警告] 当前为 BENCH_USB_NO_BATTERY_MODE=1，电机硬件输出已被强制锁死为 0!");
#endif
#if CONNECTOR_DERATE_2A_MODE
  Serial.println("[保护] CONNECTOR_DERATE_2A_MODE=1 已启用 (适配 2A 端子安全降额)");
#endif

  headlightInit();
  buzzerInit();
  batteryInit();
  motorInit();

  WiFi.mode(WIFI_AP);
  IPAddress apIp(AP_IP_ADDR);
  IPAddress apGw(AP_GW_ADDR);
  IPAddress apSubnet(AP_SUBNET_ADDR);
  WiFi.softAPConfig(apIp, apGw, apSubnet);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  WiFi.setSleep(false);

  Serial.printf("[WiFi] SoftAP: %s   密码: %s   IP: %s\n",
                AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());

  if (udp.begin(UDP_PORT)) {
    Serial.printf("[控制] UDP 服务已监听端口 %d\n", UDP_PORT);
  } else {
    Serial.printf("[控制] UDP 端口 %d 启动失败！\n", UDP_PORT);
  }

  cameraStreamInit();
  Serial.println("[就绪] 支持 C:<thr>,<str>,<light>,<mode>[,<strafe>,<macro>] / E(急停) / R(复位)");
}

void loop() {
  bool gotControl = false;
  bool gotReset   = false;
  bool gotEstop   = false;
  int latestThr = 0, latestStr = 0, latestLight = g_cachedLight, latestMode = g_cachedMode;
  int latestStrafe = 0, latestMacro = 0;
  IPAddress replyIp;
  uint16_t replyPort = 0;

  int packetSize = 0;
  while ((packetSize = udp.parsePacket()) > 0) {
    char buf[96];
    int readLen = udp.read(buf, min(packetSize, (int)sizeof(buf) - 1));
    if (readLen > 0) {
      buf[readLen] = '\0';
      int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
      PacketType pt = parsePacket(buf, t, s, l, m, stf, mac);
      if (pt == PKT_ESTOP) {
        gotEstop = true;
        replyIp = udp.remoteIP();
        replyPort = udp.remotePort();
      } else if (pt == PKT_RESET) {
        gotReset = true;
        replyIp = udp.remoteIP();
        replyPort = udp.remotePort();
      } else if (pt == PKT_CONTROL) {
        latestThr    = t;
        latestStr    = s;
        latestLight  = l;
        latestMode   = m;
        latestStrafe = stf;
        latestMacro  = mac;
        replyIp      = udp.remoteIP();
        replyPort    = udp.remotePort();
        gotControl   = true;
      }
    }
  }

  uint32_t now = millis();

  // ★ 修复同批 UDP 竞态: 只要本批队列含 E(急停) 或 R(复位)，优先级最高并丢弃同批所有运动指令 C!
  if (gotEstop) {
    motorEmergencyDisarm();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotReset) {
    motorRequestFaultReset();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotControl) {
    g_cachedLight = latestLight;
    g_cachedMode  = latestMode;
    motorDriveMecanum(latestThr, latestStr, latestStrafe, latestMode == 1, (uint8_t)latestMacro);
    headlightSet(latestLight == 1);
  }

  if (gotControl || gotReset || gotEstop) {
    MotorTelemetry mt;
    motorGetTelemetry(mt);
    int rssi = wifiGetClientRssi();

    char resp[56];
    int respLen = snprintf(resp, sizeof(resp), "T:%.2f,%d,%d\n",
                           mt.batteryVolt, rssi, (int)mt.fault);
    if (respLen > 0 && replyPort > 0) {
      udp.beginPacket(replyIp, replyPort);
      udp.write((const uint8_t*)resp, (size_t)respLen);
      udp.endPacket();
    }

    if ((g_cachedLight == 1) != lastLightLogged ||
        g_cachedMode != lastModeLogged ||
        mt.armed != lastArmedLogged ||
        mt.fault != lastFaultLogged ||
        (now - lastLogMs >= 1000)) {
      lastLightLogged = (g_cachedLight == 1);
      lastModeLogged  = g_cachedMode;
      lastArmedLogged = mt.armed;
      lastFaultLogged = mt.fault;
      lastLogMs       = now;
      Serial.printf(
        "[遥测] %s | thr=%d stf=%d str=%d mac=%d mode=%s | RPM=[%.0f,%.0f,%.0f,%.0f] PWM%%=[%d,%d,%d,%d] | V=%.2fV RSSI=%ddBm Fault=%s\n",
        mt.armed ? "ARMED" : "DISARMED",
        latestThr, latestStrafe, latestStr, latestMacro, g_cachedMode ? "狂暴" : "经济",
        mt.wheelRpm[0], mt.wheelRpm[1], mt.wheelRpm[2], mt.wheelRpm[3],
        mt.wheelPwmPct[0], mt.wheelPwmPct[1], mt.wheelPwmPct[2], mt.wheelPwmPct[3],
        mt.batteryVolt, rssi, motorFaultToString(mt.fault)
      );
    }
  }

  delay(1);
}
```

---

## 六、 Flutter 机甲座舱 App 完整升级代码 (`app/`)

> **前端 UI 实施门禁提示**：按项目规范，正式落地修改 `app/` 前端界面前，可先使用 Stitch 生成 2D 全向摇杆、环绕键与顶部故障胶囊的视觉预览稿并在内置浏览器确认；确认后按下方完整源码一对一落地。

* 保持不变的文件：`main.dart`、`theme/hud_theme.dart`、`services/mjpeg_stream_service.dart`、`widgets/chamfer_panel.dart`、`widgets/tactical_slider.dart`、`widgets/radar_standby_view.dart`。
* 以下 **8 个完整文件**（新增 1 个组件 + 覆盖替换 5 个业务文件 + 更新 2 个测试文件）零省略号，与现有仓库 `package:material_ui/material_ui.dart` 及 `HudTheme` 100% 兼容。

### 1. `app/lib/services/control_math.dart`（覆盖替换：新增平滑死区线性重映射）

```dart
/// 平滑线性重映射死区：[-deadzone, +deadzone] 内归零，
/// 超出死区后从 ±1..±100 连续线性展开，消除 2D 摇杆过死区瞬间的 9% 阶跃顿挫。
int applyDeadzone(int value, {int deadzone = 8}) {
  final clamped = value.clamp(-100, 100);
  final absV = clamped.abs();
  if (absV <= deadzone) return 0;
  final span = 100 - deadzone;
  final mapped = ((absV - deadzone) * 100 + (span ~/ 2)) ~/ span;
  final safe = mapped.clamp(1, 100);
  return clamped > 0 ? safe : -safe;
}

/// 施密特迟滞防抖器：用于摇杆/推杆穿越 0 点死区时触发单次轻震动。
class CenterHapticDetector {
  CenterHapticDetector({
    this.enterThreshold = 3,
    this.rearmThreshold = 9,
  });

  final int enterThreshold;
  final int rearmThreshold;

  bool _armed = false;
  int _lastSign = 0;

  void reset() {
    _armed = false;
    _lastSign = 0;
  }

  /// 返回 true 表示本次应当触发一次震动反馈
  bool update(int value) {
    final v = value.clamp(-100, 100);
    final absV = v.abs();
    final sign = v > enterThreshold ? 1 : (v < -enterThreshold ? -1 : 0);

    if (_armed && _lastSign != 0 && sign != 0 && sign != _lastSign) {
      _armed = false;
      _lastSign = sign;
      return true;
    }

    if (absV <= enterThreshold) {
      if (_armed) {
        _armed = false;
        _lastSign = 0;
        return true;
      }
      _lastSign = 0;
      return false;
    }

    if (absV >= rearmThreshold) {
      _armed = true;
    }
    if (sign != 0) {
      _lastSign = sign;
    }
    return false;
  }
}
```

### 2. `app/lib/models/telemetry.dart`（覆盖替换：新增 `E\n` 急停编码与故障码 `6`）

```dart
import 'package:flutter/foundation.dart';

enum CarConnectionState {
  noWifiSubnet,
  connecting,
  online,
}

enum DriveMode {
  eco,
  turbo,
}

enum OrbitMacro {
  none(0),
  left(1),
  right(2);

  const OrbitMacro(this.code);
  final int code;
}

enum MotorFaultCode {
  ok(0, 'OK'),
  stallFL(1, '左前轮故障锁止'),
  stallFR(2, '右前轮故障锁止'),
  stallRL(3, '左后轮故障锁止'),
  stallRR(4, '右后轮故障锁止'),
  lowVoltage(5, '3S 电池欠压锁死'),
  vbatSensorOrNoPower(6, '未接12V动力/采样断线');

  const MotorFaultCode(this.code, this.label);
  final int code;
  final String label;

  static MotorFaultCode fromCode(int code) {
    for (final item in values) {
      if (item.code == code) return item;
    }
    return MotorFaultCode.ok;
  }
}

@immutable
class CarTelemetry {
  const CarTelemetry({
    this.batteryVoltage = 0.0,
    this.rssi = 0,
    this.latencyMs = 0,
    this.connectionState = CarConnectionState.noWifiSubnet,
    this.localWifiIp,
    this.fault = MotorFaultCode.ok,
  });

  final double batteryVoltage;
  final int rssi;
  final int latencyMs;
  final CarConnectionState connectionState;
  final String? localWifiIp;
  final MotorFaultCode fault;

  bool get isOnline => connectionState == CarConnectionState.online;
  bool get hasBatterySensor => batteryVoltage > 0.05;
  bool get hasFault => fault != MotorFaultCode.ok;
  bool get isLowBatteryWarn =>
      batteryVoltage >= 6.5 && batteryVoltage < 10.8;

  String get formattedVoltage =>
      hasBatterySensor ? '${batteryVoltage.toStringAsFixed(2)}V' : '--.-V';

  CarTelemetry copyWith({
    double? batteryVoltage,
    int? rssi,
    int? latencyMs,
    CarConnectionState? connectionState,
    String? localWifiIp,
    bool clearLocalWifiIp = false,
    MotorFaultCode? fault,
  }) {
    return CarTelemetry(
      batteryVoltage: batteryVoltage ?? this.batteryVoltage,
      rssi: rssi ?? this.rssi,
      latencyMs: latencyMs ?? this.latencyMs,
      connectionState: connectionState ?? this.connectionState,
      localWifiIp: clearLocalWifiIp ? null : (localWifiIp ?? this.localWifiIp),
      fault: fault ?? this.fault,
    );
  }
}

@immutable
class ParsedTelemetryPacket {
  const ParsedTelemetryPacket({
    required this.batteryVoltage,
    required this.rssi,
    this.fault = MotorFaultCode.ok,
  });

  final double batteryVoltage;
  final int rssi;
  final MotorFaultCode fault;
}

class ProtocolCodec {
  static const String targetIp = '192.168.4.1';
  static const int udpPort = 8888;
  static const int streamPort = 81;

  static String encodeCommand({
    required int throttle,
    required int steering,
    required bool lightOn,
    required DriveMode driveMode,
    int strafe = 0,
    OrbitMacro orbitMacro = OrbitMacro.none,
  }) {
    final t = throttle.clamp(-100, 100);
    final s = steering.clamp(-100, 100);
    final l = lightOn ? 1 : 0;
    final m = driveMode == DriveMode.turbo ? 1 : 0;
    final stf = strafe.clamp(-100, 100);
    final mac = orbitMacro.code;
    return 'C:$t,$s,$l,$m,$stf,$mac\n';
  }

  static String encodeEmergencyStop() => 'E\n';

  static String encodeReset() => 'R\n';

  static ParsedTelemetryPacket? parseTelemetry(String raw) {
    final trimmed = raw.trim();
    if (!trimmed.startsWith('T:')) return null;
    final parts = trimmed.substring(2).split(',');
    if (parts.length < 2) return null;
    final voltage = double.tryParse(parts[0].trim());
    final rssi = int.tryParse(parts[1].trim());
    if (voltage == null || rssi == null) return null;
    final faultCode =
        parts.length >= 3 ? (int.tryParse(parts[2].trim()) ?? 0) : 0;
    return ParsedTelemetryPacket(
      batteryVoltage: voltage,
      rssi: rssi,
      fault: MotorFaultCode.fromCode(faultCode),
    );
  }
}
```

### 3. `app/lib/services/udp_control_service.dart`（覆盖替换：急停发送显式 `E\n` 锁止帧）

```dart
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import '../models/telemetry.dart';
import 'control_math.dart';

class UdpControlService {
  static const Duration sendInterval = Duration(milliseconds: 30);
  static const Duration offlineTimeout = Duration(milliseconds: 500);
  static const Duration interfacePollInterval = Duration(seconds: 2);

  final ValueNotifier<CarTelemetry> telemetry =
      ValueNotifier<CarTelemetry>(const CarTelemetry());

  int _throttle = 0;
  int _strafe = 0;
  int _steering = 0;
  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _orbitMacro = OrbitMacro.none;

  RawDatagramSocket? _socket;
  InternetAddress? _boundLocalIp;
  Timer? _sendTimer;
  Timer? _ifaceTimer;
  bool _disposed = false;

  int? _inFlightSentUs;
  int _lastSentUs = 0;
  int _lastRxMs = 0;
  double _smoothedLatencyMs = 0.0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get steering => _steering;
  bool get lightOn => _lightOn;
  DriveMode get driveMode => _driveMode;
  OrbitMacro get orbitMacro => _orbitMacro;
  InternetAddress? get boundLocalIp => _boundLocalIp;

  Future<void> start() async {
    if (_disposed) return;
    await _refreshNetworkInterface();
    _ifaceTimer?.cancel();
    _ifaceTimer = Timer.periodic(interfacePollInterval, (_) {
      _refreshNetworkInterface();
    });
    _sendTimer?.cancel();
    _sendTimer = Timer.periodic(sendInterval, (_) {
      _tick();
    });
  }

  void setControls({int? throttle, int? strafe, int? steering}) {
    if (throttle != null) {
      _throttle = applyDeadzone(throttle);
    }
    if (strafe != null) {
      _strafe = applyDeadzone(strafe);
    }
    if (steering != null) {
      _steering = applyDeadzone(steering);
    }
  }

  void setOrbitMacro(OrbitMacro macro) {
    _orbitMacro = macro;
  }

  void setLight(bool on) {
    _lightOn = on;
  }

  void setDriveMode(DriveMode mode) {
    _driveMode = mode;
  }

  Future<void> emergencyStop() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeEmergencyStop());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 10));
      }
    }
  }

  Future<void> sendFaultReset() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeReset());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 12));
      }
    }
  }

  Future<void> _refreshNetworkInterface() async {
    if (_disposed) return;
    InternetAddress? foundIp;
    try {
      final interfaces = await NetworkInterface.list(
        type: InternetAddressType.IPv4,
        includeLoopback: false,
      );
      for (final iface in interfaces) {
        for (final addr in iface.addresses) {
          if (addr.address.startsWith('192.168.4.')) {
            foundIp = addr;
            break;
          }
        }
        if (foundIp != null) break;
      }
    } catch (_) {}

    if (_disposed) return;

    if (foundIp == null) {
      if (_boundLocalIp != null ||
          telemetry.value.connectionState != CarConnectionState.noWifiSubnet) {
        _boundLocalIp = null;
        _closeSocket();
        telemetry.value = telemetry.value.copyWith(
          connectionState: CarConnectionState.noWifiSubnet,
          latencyMs: 0,
          rssi: 0,
          fault: MotorFaultCode.ok,
          clearLocalWifiIp: true,
        );
      }
      return;
    }

    if (_socket == null || _boundLocalIp?.address != foundIp.address) {
      _boundLocalIp = foundIp;
      await _rebindSocket(foundIp);
      if (!_disposed) {
        telemetry.value = telemetry.value.copyWith(
          localWifiIp: foundIp.address,
          connectionState: CarConnectionState.connecting,
        );
      }
    }
  }

  Future<void> _rebindSocket(InternetAddress localIp) async {
    _closeSocket();
    try {
      final sock = await RawDatagramSocket.bind(localIp, 0);
      if (_disposed) {
        sock.close();
        return;
      }
      _socket = sock;
      sock.listen(
        (event) {
          if (event == RawSocketEvent.read) {
            _drainPackets(sock);
          }
        },
        onError: (_) {},
        cancelOnError: false,
      );
    } catch (_) {}
  }

  void _drainPackets(RawDatagramSocket sock) {
    Datagram? dg;
    while ((dg = sock.receive()) != null) {
      final text = utf8.decode(dg!.data, allowMalformed: true);
      final parsed = ProtocolCodec.parseTelemetry(text);
      if (parsed == null) continue;

      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final nowUs = DateTime.now().microsecondsSinceEpoch;
      _lastRxMs = nowMs;

      final refUs = _inFlightSentUs ?? _lastSentUs;
      if (refUs > 0 && nowUs >= refUs) {
        final sampleMs = ((nowUs - refUs) / 1000.0).clamp(0.5, 999.0);
        _smoothedLatencyMs = _smoothedLatencyMs <= 0.1
            ? sampleMs
            : (_smoothedLatencyMs * 0.7 + sampleMs * 0.3);
      }
      _inFlightSentUs = null;

      telemetry.value = telemetry.value.copyWith(
        batteryVoltage: parsed.batteryVoltage,
        rssi: parsed.rssi,
        latencyMs: _smoothedLatencyMs.round(),
        connectionState: CarConnectionState.online,
        fault: parsed.fault,
      );
    }
  }

  void _tick() {
    if (_disposed) return;
    _sendNow();

    if (_boundLocalIp == null) return;
    final nowMs = DateTime.now().millisecondsSinceEpoch;
    if (_lastRxMs > 0 &&
        nowMs - _lastRxMs > offlineTimeout.inMilliseconds &&
        telemetry.value.connectionState == CarConnectionState.online) {
      telemetry.value = telemetry.value.copyWith(
        connectionState: CarConnectionState.connecting,
        latencyMs: 0,
      );
    }
  }

  void _sendNow() {
    final payload = ProtocolCodec.encodeCommand(
      throttle: _throttle,
      steering: _steering,
      lightOn: _lightOn,
      driveMode: _driveMode,
      strafe: _strafe,
      orbitMacro: _orbitMacro,
    );
    final nowUs = DateTime.now().microsecondsSinceEpoch;
    _lastSentUs = nowUs;
    _inFlightSentUs ??= nowUs;
    _sendRaw(utf8.encode(payload));
  }

  void _sendRaw(List<int> bytes) {
    final sock = _socket;
    if (sock == null) return;
    try {
      sock.send(
        bytes,
        InternetAddress(ProtocolCodec.targetIp),
        ProtocolCodec.udpPort,
      );
    } catch (_) {}
  }

  void _closeSocket() {
    try {
      _socket?.close();
    } catch (_) {}
    _socket = null;
  }

  void dispose() {
    _disposed = true;
    _sendTimer?.cancel();
    _ifaceTimer?.cancel();
    _closeSocket();
    telemetry.dispose();
  }
}
```

### 4. `app/lib/widgets/tactical_joystick_2d.dart`（新增文件）

```dart
import 'dart:math' as math;
import 'dart:ui';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../services/control_math.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class TacticalJoystick2DController extends ChangeNotifier {
  int _throttle = 0;
  int _strafe = 0;
  int _resetEpoch = 0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get resetEpoch => _resetEpoch;

  void setDirect(int throttle, int strafe) {
    final t = throttle.clamp(-100, 100);
    final s = strafe.clamp(-100, 100);
    if (_throttle != t || _strafe != s) {
      _throttle = t;
      _strafe = s;
      notifyListeners();
    }
  }

  void snapToZero() {
    _throttle = 0;
    _strafe = 0;
    _resetEpoch++;
    notifyListeners();
  }
}

class TacticalJoystick2D extends StatefulWidget {
  const TacticalJoystick2D({
    super.key,
    required this.controller,
    required this.onChanged,
    this.isTurbo = false,
    this.size = 166.0,
  });

  final TacticalJoystick2DController controller;
  final void Function(int throttle, int strafe) onChanged;
  final bool isTurbo;
  final double size;

  @override
  State<TacticalJoystick2D> createState() => _TacticalJoystick2DState();
}

class _TacticalJoystick2DState extends State<TacticalJoystick2D>
    with SingleTickerProviderStateMixin {
  late final AnimationController _returnCtrl;
  Animation<Offset>? _returnAnim;
  final CenterHapticDetector _xHaptic = CenterHapticDetector();
  final CenterHapticDetector _yHaptic = CenterHapticDetector();

  int? _activePointer;
  Offset _norm = Offset.zero; // dx: -1(左)..+1(右), dy: -1(后)..+1(前)
  int _lastResetEpoch = 0;

  @override
  void initState() {
    super.initState();
    _lastResetEpoch = widget.controller.resetEpoch;
    widget.controller.addListener(_onExternalReset);
    _returnCtrl = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 120),
    )..addListener(() {
        final anim = _returnAnim;
        if (anim != null) {
          _applyNorm(anim.value, triggerHaptic: false);
        }
      });
  }

  @override
  void didUpdateWidget(covariant TacticalJoystick2D oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller) {
      oldWidget.controller.removeListener(_onExternalReset);
      widget.controller.addListener(_onExternalReset);
      _lastResetEpoch = widget.controller.resetEpoch;
    }
  }

  void _onExternalReset() {
    if (widget.controller.resetEpoch != _lastResetEpoch) {
      _lastResetEpoch = widget.controller.resetEpoch;
      _returnCtrl.stop();
      _activePointer = null;
      _xHaptic.reset();
      _yHaptic.reset();
      if (mounted) {
        setState(() => _norm = Offset.zero);
      }
      widget.onChanged(0, 0);
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_onExternalReset);
    _returnCtrl.dispose();
    super.dispose();
  }

  void _applyNorm(Offset next, {required bool triggerHaptic}) {
    final strafePct = (next.dx * 100).round().clamp(-100, 100);
    final throttlePct = (next.dy * 100).round().clamp(-100, 100);

    if (triggerHaptic &&
        (_xHaptic.update(strafePct) || _yHaptic.update(throttlePct))) {
      HapticFeedback.lightImpact();
    }

    if (mounted) {
      setState(() => _norm = next);
    }
    widget.controller.setDirect(throttlePct, strafePct);
    widget.onChanged(throttlePct, strafePct);
  }

  void _updateFromLocalOffset(Offset localPos) {
    final center = Offset(widget.size / 2, widget.size / 2);
    final maxR = (widget.size / 2) - 26.0;
    final raw = localPos - center;
    final dist = raw.distance;
    final clamped =
        dist > maxR ? Offset(raw.dx / dist * maxR, raw.dy / dist * maxR) : raw;
    // 屏幕向上(dy<0)映射为正向油门(+1.0)
    _applyNorm(
      Offset(clamped.dx / maxR, -clamped.dy / maxR),
      triggerHaptic: true,
    );
  }

  void _startSpringReturn() {
    _activePointer = null;
    _xHaptic.reset();
    _yHaptic.reset();
    _returnAnim = Tween<Offset>(begin: _norm, end: Offset.zero).animate(
      CurvedAnimation(parent: _returnCtrl, curve: Curves.easeOutCubic),
    );
    _returnCtrl.forward(from: 0.0);
  }

  @override
  Widget build(BuildContext context) {
    final accent = widget.isTurbo ? HudTheme.amber : HudTheme.cyan;
    final thr = applyDeadzone((_norm.dy * 100).round());
    final stf = applyDeadzone((_norm.dx * 100).round());
    final thrText = 'THR ${thr > 0 ? '+' : ''}$thr%';
    final stfText = 'STF ${stf > 0 ? '+' : ''}$stf%';
    final maxR = (widget.size / 2) - 26.0;

    return Column(
      mainAxisSize: MainAxisSize.min,
      crossAxisAlignment: CrossAxisAlignment.start,
      children: <Widget>[
        ChamferGlassPanel(
          padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
          cut: 7,
          borderColor: accent.withValues(alpha: 0.34),
          glowColor: accent,
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Text(
                'OMNI',
                style: TextStyle(
                  fontSize: 9,
                  fontWeight: FontWeight.w700,
                  letterSpacing: 1.4,
                  color: accent.withValues(alpha: 0.65),
                ),
              ),
              const SizedBox(width: 8),
              Text(
                '$thrText  $stfText',
                style: HudTheme.monoBase.copyWith(
                  fontSize: 11.5,
                  fontWeight: FontWeight.w700,
                  color: accent,
                ),
              ),
            ],
          ),
        ),
        const SizedBox(height: 8),
        Listener(
          behavior: HitTestBehavior.opaque,
          onPointerDown: (e) {
            if (_activePointer != null) return;
            _returnCtrl.stop();
            _activePointer = e.pointer;
            _updateFromLocalOffset(e.localPosition);
          },
          onPointerMove: (e) {
            if (_activePointer == e.pointer) {
              _updateFromLocalOffset(e.localPosition);
            }
          },
          onPointerUp: (e) {
            if (_activePointer == e.pointer) _startSpringReturn();
          },
          onPointerCancel: (e) {
            if (_activePointer == e.pointer) _startSpringReturn();
          },
          child: ClipPath(
            clipper: const ChamferClipper(cut: 18),
            child: BackdropFilter(
              filter: ImageFilter.blur(sigmaX: 12, sigmaY: 12),
              child: CustomPaint(
                foregroundPainter: ChamferBorderPainter(
                  borderColor: accent.withValues(alpha: 0.35),
                  cut: 18,
                  strokeWidth: 1.2,
                ),
                child: Container(
                  width: widget.size,
                  height: widget.size,
                  color: HudTheme.glassBg,
                  child: Stack(
                    alignment: Alignment.center,
                    children: <Widget>[
                      CustomPaint(
                        size: Size.square(widget.size),
                        painter: _OmniPadPainter(accent: accent, norm: _norm),
                      ),
                      Transform.translate(
                        offset: Offset(_norm.dx * maxR, -_norm.dy * maxR),
                        child: Container(
                          width: 44,
                          height: 44,
                          decoration: BoxDecoration(
                            shape: BoxShape.circle,
                            color: accent.withValues(alpha: 0.90),
                            border: Border.all(color: Colors.white, width: 1.4),
                            boxShadow:
                                HudTheme.glow(accent, blur: 16, alpha: 0.8),
                          ),
                          alignment: Alignment.center,
                          child: Container(
                            width: 14,
                            height: 14,
                            decoration: BoxDecoration(
                              shape: BoxShape.circle,
                              border:
                                  Border.all(color: HudTheme.bg, width: 2.0),
                            ),
                          ),
                        ),
                      ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        ),
      ],
    );
  }
}

class _OmniPadPainter extends CustomPainter {
  const _OmniPadPainter({required this.accent, required this.norm});

  final Color accent;
  final Offset norm;

  @override
  void paint(Canvas canvas, Size size) {
    final center = size.center(Offset.zero);
    final outerR = (size.width / 2) - 14;

    canvas.drawCircle(
      center,
      outerR,
      Paint()
        ..color = accent.withValues(alpha: 0.24)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );
    canvas.drawCircle(
      center,
      outerR * 0.5,
      Paint()
        ..color = accent.withValues(alpha: 0.14)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );

    final axisPaint = Paint()
      ..color = accent.withValues(alpha: 0.22)
      ..strokeWidth = 1.0;
    canvas.drawLine(
      Offset(14, center.dy),
      Offset(size.width - 14, center.dy),
      axisPaint,
    );
    canvas.drawLine(
      Offset(center.dx, 14),
      Offset(center.dx, size.height - 14),
      axisPaint,
    );

    final diagPaint = Paint()
      ..color = accent.withValues(alpha: 0.10)
      ..strokeWidth = 1.0;
    final d = outerR * math.sqrt1_2;
    canvas.drawLine(center - Offset(d, d), center + Offset(d, d), diagPaint);
    canvas.drawLine(
      center + Offset(-d, d),
      center + Offset(d, -d),
      diagPaint,
    );

    if (norm.distance > 0.05) {
      final maxR = (size.width / 2) - 26.0;
      final tip = center + Offset(norm.dx * maxR, -norm.dy * maxR);
      canvas.drawLine(
        center,
        tip,
        Paint()
          ..color = accent.withValues(alpha: 0.65)
          ..strokeWidth = 2.0,
      );
    }
  }

  @override
  bool shouldRepaint(covariant _OmniPadPainter oldDelegate) {
    return oldDelegate.accent != accent || oldDelegate.norm != norm;
  }
}
```

### 5. `app/lib/widgets/mech_hud_bar.dart`（覆盖替换：区分采样异常与故障复位提示）

```dart
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class MechHudBar extends StatefulWidget {
  const MechHudBar({
    super.key,
    required this.telemetry,
    required this.lightOn,
    required this.driveMode,
    required this.onToggleLight,
    required this.onToggleDriveMode,
    required this.onEmergencyStop,
    required this.onFaultReset,
  });

  final CarTelemetry telemetry;
  final bool lightOn;
  final DriveMode driveMode;
  final VoidCallback onToggleLight;
  final VoidCallback onToggleDriveMode;
  final VoidCallback onEmergencyStop;
  final VoidCallback onFaultReset;

  @override
  State<MechHudBar> createState() => _MechHudBarState();
}

class _MechHudBarState extends State<MechHudBar> {
  bool _estopFlash = false;

  void _handleEstopTap() {
    HapticFeedback.heavyImpact();
    setState(() => _estopFlash = true);
    widget.onEmergencyStop();
    Future<void>.delayed(const Duration(milliseconds: 280), () {
      if (mounted) setState(() => _estopFlash = false);
    });
  }

  @override
  Widget build(BuildContext context) {
    final t = widget.telemetry;
    final isTurbo = widget.driveMode == DriveMode.turbo;

    final Color connColor;
    final String rssiText;
    switch (t.connectionState) {
      case CarConnectionState.online:
        connColor = HudTheme.cyan;
        rssiText = t.rssi != 0 ? '${t.rssi} dBm' : '已连接';
      case CarConnectionState.connecting:
        connColor = HudTheme.amber;
        rssiText = '握手中';
      case CarConnectionState.noWifiSubnet:
        connColor = HudTheme.crimson;
        rssiText = '未连热点';
    }

    final latencyText = t.isOnline ? '${t.latencyMs} ms' : '-- ms';
    final voltColor = (t.fault == MotorFaultCode.lowVoltage ||
            t.fault == MotorFaultCode.vbatSensorOrNoPower ||
            t.isLowBatteryWarn)
        ? HudTheme.crimson
        : HudTheme.amber;

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: <Widget>[
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerLeft,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                ChamferGlassPanel(
                  padding:
                      const EdgeInsets.symmetric(horizontal: 11, vertical: 7),
                  child: Row(
                    mainAxisSize: MainAxisSize.min,
                    children: <Widget>[
                      Container(
                        width: 8,
                        height: 8,
                        decoration: BoxDecoration(
                          color: connColor,
                          shape: BoxShape.circle,
                          boxShadow:
                              HudTheme.glow(connColor, blur: 8, alpha: 0.9),
                        ),
                      ),
                      const SizedBox(width: 7),
                      Icon(Icons.wifi, size: 16, color: connColor),
                      const SizedBox(width: 5),
                      Text(
                        rssiText,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: connColor,
                        ),
                      ),
                      _divider(),
                      Icon(
                        Icons.speed,
                        size: 15,
                        color: HudTheme.cyan.withValues(alpha: 0.8),
                      ),
                      const SizedBox(width: 4),
                      Text(
                        latencyText,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: Colors.white,
                        ),
                      ),
                      _divider(),
                      Icon(
                        Icons.battery_charging_full,
                        size: 15,
                        color: voltColor,
                      ),
                      const SizedBox(width: 3),
                      Text(
                        t.formattedVoltage,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: voltColor,
                        ),
                      ),
                    ],
                  ),
                ),
                if (t.hasFault) ...<Widget>[
                  const SizedBox(width: 8),
                  GestureDetector(
                    onTap: () {
                      HapticFeedback.mediumImpact();
                      widget.onFaultReset();
                    },
                    child: ChamferGlassPanel(
                      padding: const EdgeInsets.symmetric(
                        horizontal: 10,
                        vertical: 7,
                      ),
                      backgroundColor:
                          HudTheme.crimson.withValues(alpha: 0.28),
                      borderColor: HudTheme.crimson,
                      glowColor: HudTheme.crimson,
                      glowAlpha: 0.45,
                      child: Row(
                        mainAxisSize: MainAxisSize.min,
                        children: <Widget>[
                          const Icon(
                            Icons.warning_amber_rounded,
                            size: 15,
                            color: Colors.white,
                          ),
                          const SizedBox(width: 5),
                          Text(
                            '${t.fault.label} · 点击复位',
                            style: const TextStyle(
                              fontSize: 11.5,
                              fontWeight: FontWeight.w800,
                              color: Colors.white,
                              letterSpacing: 0.5,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ),
                ],
              ],
            ),
          ),
        ),
        const SizedBox(width: 8),
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerRight,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                GestureDetector(
                  onTap: () {
                    HapticFeedback.selectionClick();
                    widget.onToggleLight();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 10,
                      vertical: 7,
                    ),
                    backgroundColor: widget.lightOn
                        ? HudTheme.cyan.withValues(alpha: 0.22)
                        : HudTheme.glassBg,
                    borderColor: widget.lightOn
                        ? HudTheme.cyan
                        : HudTheme.cyan.withValues(alpha: 0.28),
                    glowAlpha: widget.lightOn ? 0.35 : 0.08,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          widget.lightOn
                              ? Icons.flashlight_on
                              : Icons.flashlight_off,
                          size: 15,
                          color: widget.lightOn
                              ? HudTheme.cyan
                              : HudTheme.cyan.withValues(alpha: 0.78),
                        ),
                        const SizedBox(width: 5),
                        Text(
                          widget.lightOn ? '车灯 ON' : '车灯 OFF',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.6,
                            color: widget.lightOn
                                ? Colors.white
                                : HudTheme.cyan.withValues(alpha: 0.82),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                GestureDetector(
                  onTap: () {
                    HapticFeedback.mediumImpact();
                    widget.onToggleDriveMode();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 10,
                      vertical: 7,
                    ),
                    backgroundColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.16)
                        : HudTheme.glassBg,
                    borderColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.85)
                        : HudTheme.cyan.withValues(alpha: 0.35),
                    glowColor: isTurbo ? HudTheme.amber : HudTheme.cyan,
                    glowAlpha: isTurbo ? 0.28 : 0.10,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Container(
                          width: 6,
                          height: 6,
                          decoration: BoxDecoration(
                            color: isTurbo ? HudTheme.amber : HudTheme.cyan,
                            shape: BoxShape.circle,
                          ),
                        ),
                        const SizedBox(width: 6),
                        Text(
                          '50% 经济',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? Colors.white.withValues(alpha: 0.42)
                                : HudTheme.cyan,
                          ),
                        ),
                        Padding(
                          padding: const EdgeInsets.symmetric(horizontal: 4),
                          child: Text(
                            '/',
                            style: TextStyle(
                              fontSize: 11.5,
                              color: HudTheme.cyan.withValues(alpha: 0.4),
                            ),
                          ),
                        ),
                        Text(
                          '100% 狂暴',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? HudTheme.amber
                                : Colors.white.withValues(alpha: 0.42),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                GestureDetector(
                  onTapDown: (_) => _handleEstopTap(),
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 11,
                      vertical: 7,
                    ),
                    backgroundColor: _estopFlash
                        ? HudTheme.crimson
                        : HudTheme.crimson.withValues(alpha: 0.16),
                    borderColor: HudTheme.crimson.withValues(alpha: 0.9),
                    glowColor: HudTheme.crimson,
                    glowAlpha: _estopFlash ? 0.72 : 0.28,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          Icons.gpp_maybe,
                          size: 15,
                          color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                        ),
                        const SizedBox(width: 5),
                        Text(
                          '急停 STOP',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w800,
                            letterSpacing: 1.0,
                            color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }

  Widget _divider() {
    return Container(
      width: 1,
      height: 15,
      margin: const EdgeInsets.symmetric(horizontal: 8),
      color: HudTheme.cyan.withValues(alpha: 0.25),
    );
  }
}
```

### 6. `app/lib/screens/fpv_cockpit_screen.dart`（覆盖替换：修复环绕键 `_activePointer` 多指防误触）

```dart
import 'dart:math' as math;
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../services/mjpeg_stream_service.dart';
import '../services/udp_control_service.dart';
import '../theme/hud_theme.dart';
import '../widgets/chamfer_panel.dart';
import '../widgets/mech_hud_bar.dart';
import '../widgets/radar_standby_view.dart';
import '../widgets/tactical_joystick_2d.dart';
import '../widgets/tactical_slider.dart';

class FpvCockpitScreen extends StatefulWidget {
  const FpvCockpitScreen({
    super.key,
    UdpControlService? udpService,
    MjpegStreamService? streamService,
  })  : _injectedUdpService = udpService,
        _injectedStreamService = streamService;

  final UdpControlService? _injectedUdpService;
  final MjpegStreamService? _injectedStreamService;

  @override
  State<FpvCockpitScreen> createState() => _FpvCockpitScreenState();
}

class _FpvCockpitScreenState extends State<FpvCockpitScreen>
    with WidgetsBindingObserver {
  late final UdpControlService _udp;
  late final MjpegStreamService _stream;
  late final bool _ownsServices;

  final TacticalJoystick2DController _omniCtrl = TacticalJoystick2DController();
  final TacticalSliderController _steeringCtrl = TacticalSliderController();

  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _activeOrbit = OrbitMacro.none;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _ownsServices = widget._injectedUdpService == null ||
        widget._injectedStreamService == null;
    _udp = widget._injectedUdpService ?? UdpControlService();
    _stream = widget._injectedStreamService ?? MjpegStreamService();

    _udp.telemetry.addListener(_syncLocalIpToStream);
    _udp.start();
    _stream.start();
  }

  void _syncLocalIpToStream() {
    _stream.updateLocalIp(_udp.telemetry.value.localWifiIp);
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.inactive ||
        state == AppLifecycleState.paused ||
        state == AppLifecycleState.detached) {
      _forceStop();
    } else if (state == AppLifecycleState.resumed) {
      SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
    }
  }

  void _forceStop() {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    _udp.emergencyStop();
  }

  void _handleFaultReset() {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    _udp.sendFaultReset();
  }

  void _setOrbit(OrbitMacro macro) {
    if (_activeOrbit == macro) return;
    if (macro != OrbitMacro.none) {
      HapticFeedback.selectionClick();
    }
    setState(() => _activeOrbit = macro);
    _udp.setOrbitMacro(macro);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _udp.telemetry.removeListener(_syncLocalIpToStream);
    _omniCtrl.dispose();
    _steeringCtrl.dispose();
    if (_ownsServices) {
      _udp.dispose();
      _stream.dispose();
    }
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final safe = MediaQuery.paddingOf(context);
    final leftPad = math.max(20.0, safe.left + 8.0);
    final rightPad = math.max(20.0, safe.right + 8.0);
    final topPad = math.max(14.0, safe.top + 6.0);
    final bottomPad = math.max(20.0, safe.bottom + 8.0);
    final isTurbo = _driveMode == DriveMode.turbo;
    final accent = isTurbo ? HudTheme.amber : HudTheme.cyan;

    return Scaffold(
      backgroundColor: HudTheme.bg,
      body: ValueListenableBuilder<CarTelemetry>(
        valueListenable: _udp.telemetry,
        builder: (context, telemetry, _) {
          return Stack(
            fit: StackFit.expand,
            children: <Widget>[
              RadarStandbyView(
                frameNotifier: _stream.currentFrame,
                connectionState: telemetry.connectionState,
              ),
              Padding(
                padding:
                    EdgeInsets.fromLTRB(leftPad, topPad, rightPad, bottomPad),
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: <Widget>[
                    MechHudBar(
                      telemetry: telemetry,
                      lightOn: _lightOn,
                      driveMode: _driveMode,
                      onToggleLight: () {
                        setState(() => _lightOn = !_lightOn);
                        _udp.setLight(_lightOn);
                      },
                      onToggleDriveMode: () {
                        setState(() {
                          _driveMode =
                              isTurbo ? DriveMode.eco : DriveMode.turbo;
                        });
                        _udp.setDriveMode(_driveMode);
                      },
                      onEmergencyStop: _forceStop,
                      onFaultReset: _handleFaultReset,
                    ),
                    Row(
                      crossAxisAlignment: CrossAxisAlignment.end,
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: <Widget>[
                        TacticalJoystick2D(
                          controller: _omniCtrl,
                          isTurbo: isTurbo,
                          onChanged: (thr, stf) =>
                              _udp.setControls(throttle: thr, strafe: stf),
                        ),
                        Column(
                          mainAxisSize: MainAxisSize.min,
                          crossAxisAlignment: CrossAxisAlignment.end,
                          children: <Widget>[
                            Row(
                              mainAxisSize: MainAxisSize.min,
                              children: <Widget>[
                                _OrbitHoldButton(
                                  label: '↺ 左环绕',
                                  active: _activeOrbit == OrbitMacro.left,
                                  accent: accent,
                                  onPressStart: () =>
                                      _setOrbit(OrbitMacro.left),
                                  onPressEnd: () {
                                    if (_activeOrbit == OrbitMacro.left) {
                                      _setOrbit(OrbitMacro.none);
                                    }
                                  },
                                ),
                                const SizedBox(width: 10),
                                _OrbitHoldButton(
                                  label: '右环绕 ↻',
                                  active: _activeOrbit == OrbitMacro.right,
                                  accent: accent,
                                  onPressStart: () =>
                                      _setOrbit(OrbitMacro.right),
                                  onPressEnd: () {
                                    if (_activeOrbit == OrbitMacro.right) {
                                      _setOrbit(OrbitMacro.none);
                                    }
                                  },
                                ),
                              ],
                            ),
                            const SizedBox(height: 10),
                            TacticalSlider(
                              axis: Axis.horizontal,
                              label: 'STEERING',
                              shortPrefix: 'STR',
                              controller: _steeringCtrl,
                              isTurbo: isTurbo,
                              hapticOnCenter: true,
                              onChanged: (v) => _udp.setControls(steering: v),
                            ),
                          ],
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ],
          );
        },
      ),
    );
  }
}

class _OrbitHoldButton extends StatefulWidget {
  const _OrbitHoldButton({
    required this.label,
    required this.active,
    required this.accent,
    required this.onPressStart,
    required this.onPressEnd,
  });

  final String label;
  final bool active;
  final Color accent;
  final VoidCallback onPressStart;
  final VoidCallback onPressEnd;

  @override
  State<_OrbitHoldButton> createState() => _OrbitHoldButtonState();
}

class _OrbitHoldButtonState extends State<_OrbitHoldButton> {
  int? _activePointer;

  @override
  Widget build(BuildContext context) {
    return Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (e) {
        if (_activePointer != null) return;
        _activePointer = e.pointer;
        widget.onPressStart();
      },
      onPointerUp: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      onPointerCancel: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      child: ChamferGlassPanel(
        padding: const EdgeInsets.symmetric(horizontal: 13, vertical: 8),
        cut: 8,
        backgroundColor: widget.active
            ? widget.accent.withValues(alpha: 0.28)
            : HudTheme.glassBg,
        borderColor: widget.active
            ? widget.accent
            : widget.accent.withValues(alpha: 0.34),
        glowColor: widget.accent,
        glowAlpha: widget.active ? 0.42 : 0.08,
        child: Text(
          widget.label,
          style: TextStyle(
            fontSize: 11.5,
            fontWeight: FontWeight.w800,
            letterSpacing: 0.8,
            color: widget.active ? Colors.white : widget.accent,
          ),
        ),
      ),
    );
  }
}
```

### 7. `app/test/core_services_test.dart`（覆盖替换）

```dart
import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/services/control_math.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';

void main() {
  group('ProtocolCodec', () {
    test('encodes 6-field mecanum command, emergency stop, and reset packet', () {
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 120,
          steering: -150,
          lightOn: true,
          driveMode: DriveMode.turbo,
          strafe: -80,
          orbitMacro: OrbitMacro.left,
        ),
        'C:100,-100,1,1,-80,1\n',
      );
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 0,
          steering: 25,
          lightOn: false,
          driveMode: DriveMode.eco,
        ),
        'C:0,25,0,0,0,0\n',
      );
      expect(ProtocolCodec.encodeEmergencyStop(), 'E\n');
      expect(ProtocolCodec.encodeReset(), 'R\n');
    });

    test('parses legacy 2-field and upgraded 3-field telemetry including fault 6', () {
      final legacy = ProtocolCodec.parseTelemetry('T:11.84,-46\n');
      expect(legacy, isNotNull);
      expect(legacy!.batteryVoltage, closeTo(11.84, 0.001));
      expect(legacy.rssi, -46);
      expect(legacy.fault, MotorFaultCode.ok);

      final stall = ProtocolCodec.parseTelemetry('T:11.50,-52,2\n');
      expect(stall, isNotNull);
      expect(stall!.fault, MotorFaultCode.stallFR);

      final sensorOpen = ProtocolCodec.parseTelemetry('T:0.00,-48,6\n');
      expect(sensorOpen, isNotNull);
      expect(sensorOpen!.fault, MotorFaultCode.vbatSensorOrNoPower);

      expect(ProtocolCodec.parseTelemetry('X:1,2'), isNull);
      expect(ProtocolCodec.parseTelemetry('T:abc,-40'), isNull);
    });
  });

  group('ControlMath & CenterHapticDetector', () {
    test('applyDeadzone zeroes within +-8 and smoothly remaps 9..100 to 1..100', () {
      expect(applyDeadzone(0), 0);
      expect(applyDeadzone(8), 0);
      expect(applyDeadzone(-8), 0);
      expect(applyDeadzone(9), 1);
      expect(applyDeadzone(-9), -1);
      expect(applyDeadzone(54), 50);
      expect(applyDeadzone(100), 100);
      expect(applyDeadzone(-100), -100);
    });

    test('haptic detector uses hysteresis and prevents jitter multi-fire', () {
      final det = CenterHapticDetector();
      expect(det.update(0), isFalse);
      expect(det.update(5), isFalse);
      expect(det.update(0), isFalse);
      expect(det.update(15), isFalse);
      expect(det.update(2), isTrue);
      expect(det.update(-1), isFalse);
      expect(det.update(-5), isFalse);
      expect(det.update(-12), isFalse);
      expect(det.update(12), isTrue);
    });
  });

  group('MjpegFrameParser', () {
    test('extracts complete JPEG frames across chunk boundaries', () {
      final parser = MjpegFrameParser();
      final frame1 = <int>[0xFF, 0xD8, 0x01, 0x02, 0xFF, 0xD9];
      final frame2 = <int>[0xFF, 0xD8, 0xAA, 0xBB, 0xCC, 0xFF, 0xD9];

      expect(parser.addBytes(<int>[0x00, 0x11, ...frame1.sublist(0, 3)]), isEmpty);
      final out1 = parser.addBytes(<int>[...frame1.sublist(3), ...frame2]);
      expect(out1.length, 2);
      expect(out1[0], Uint8List.fromList(frame1));
      expect(out1[1], Uint8List.fromList(frame2));
    });
  });
}
```

### 8. `app/test/fpv_hud_widget_test.dart`（覆盖替换：补全 `resetDevicePixelRatio`）

```dart
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/screens/fpv_cockpit_screen.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

class _FakeUdpService extends UdpControlService {
  int stopCount = 0;
  int resetCount = 0;

  @override
  Future<void> start() async {}

  @override
  Future<void> emergencyStop() async {
    stopCount++;
  }

  @override
  Future<void> sendFaultReset() async {
    resetCount++;
  }
}

class _FakeStreamService extends MjpegStreamService {
  @override
  void start() {}
}

void main() {
  testWidgets('FPV HUD renders 2D omni joystick, orbit buttons, and fault reset',
      (WidgetTester tester) async {
    tester.view.physicalSize = const Size(844, 390);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

    final udp = _FakeUdpService();
    final stream = _FakeStreamService();
    addTearDown(() {
      udp.dispose();
      stream.dispose();
    });

    await tester.pumpWidget(
      MaterialApp(
        home: FpvCockpitScreen(
          udpService: udp,
          streamService: stream,
        ),
      ),
    );
    await tester.pump();

    expect(find.text('等待图传信号'), findsOneWidget);
    expect(find.text('THR 0%  STF 0%'), findsOneWidget);
    expect(find.text('STR 0%'), findsOneWidget);
    expect(find.text('↺ 左环绕'), findsOneWidget);
    expect(find.text('右环绕 ↻'), findsOneWidget);

    udp.telemetry.value = udp.telemetry.value.copyWith(
      connectionState: CarConnectionState.online,
      batteryVoltage: 11.8,
      fault: MotorFaultCode.stallFL,
    );
    await tester.pump();

    expect(find.text('左前轮故障锁止 · 点击复位'), findsOneWidget);
    await tester.tap(find.text('左前轮故障锁止 · 点击复位'));
    await tester.pump();
    expect(udp.resetCount, 1);

    await tester.tap(find.text('急停 STOP'));
    await tester.pump(const Duration(milliseconds: 350));
    expect(udp.stopCount, 1);
  });
}
```

---

## 七、 六阶段受控上电与量化证据放行 SOP

> **安全禁令**：彻底废除原 v1 方案中“戴手套用手捏住旋转车轮测堵转”的步骤！旋转轮轴与麦轮斜辊存在卷夹伤害风险，且未验证硬件限流前人为硬堵极易炸管。所有测试严格按以下 **Stage 0 → Stage 5** 逐级解锁，上一级无实测记录禁止进入下一级。

### Stage 0：断电实物准入与逐针核线（不接电池、不接 USB、不插电机）

- [ ] **留存实物档案**：拍摄四路驱动板正反面高清微距照片，确认并记录：
  - 驱动芯片型号（`AT8236` 或 `AT8236N`）、采样电阻 `R_ISEN` 丝印阻值、`VREF` 电压接法，计算理论限流值 $I_{\text{trip}} = \frac{V_{\text{REF}}}{10 R_{\text{ISEN}}}$（目标范围 `2.2A～3.3A`；严禁 `R_ISEN = 0Ω`）。
  - DC-DC 降压芯片型号（确认输入耐压 $\ge 36\text{V}$）。
- [ ] **核对极性与通断**：
  - 万用表二极管/电阻档核对 `SMBJ20A` 单向 TVS（色环阴极接 `VM+`）、`2×1000μF/35V` 电解电容正负极；测 `VM+` 对 `PGND`、`5V` 对 `GND` 无直接短路。
  - 确认电池 `B-` `16AWG` 主线直接接驱动板 `PGND` 汇流点，动力回流**不经过** ESP32-S3 板载 `GND` 过孔。
- [ ] **逐针核对四组 6P 电机/编码器线序**：
  - 对照电机尾板丝印与驱动板丝印逐针核通 `M+ / M- / VCC(3.3V) / GND / A / B`，确认动力线与编码器线无错位。

### Stage 1：限流稳压电源仅验供电轨与安全锁止逻辑（不插 4 路电机、不接 3S 锂电）

- [ ] **单独调准 5V 轨**：先拔开进入 ESP32-S3 的 `5V` 跳线和 GPIO 线。用可调限流台式电源（设定 **`12.0V / 限流 0.8A`**）接入总开关输入端，实测 DC-DC 输出稳定在 **`5.00V～5.15V`**，实测 `47k/10k` 分压中点电压约为 **`2.10V`**（`< 3.3V`）。
- [ ] **核验编码器 A/B 无 5V 上拉反灌**：断电插上 1 路电机的编码器线（`VCC` 接 `3.3V`，`A/B` 仍**不接** ESP32 GPIO），开启 `12.0V` 电源，用手缓慢转动车轮，万用表实测驱动板编码器 `A`、`B` 排针高电平严格 **`≤ 3.35V`**（若出现 `~5V`，立即停机拆除板载 5V 上拉电阻！）。
- [ ] **验证固件断线锁止与回中使能状态机**：
  - 断开外部 5V 跳线，仅用 USB 连接 ESP32-S3 的 **`UART / COM` 口**烧录 v2 固件并打开 `python3 tools/serial_monitor.py`。
  - **采样断线锁止验收**：此时未接 12V，串口与手机 App 必须立即报 `Fault=NO_12V_OR_ADC_OPEN`（App 顶部弹出红色「**未接12V动力/采样断线 · 点击复位**」），点击复位必须被固件拒绝（`[拒绝复位]`），推摇杆 `PWM%` 全程死锁为 `[0,0,0,0]`。
  - **拔掉电脑 USB**，插回外部 `5V` 供电跳线，用台式电源给母线输入 `11.8V / 0.8A`：手机连热点打开 App，验证：① 按住摇杆不回中连接时保持 `DISARMED` 不输出；② 松手回中约 `0.2s` 后切换为 `ARMED`；③ 点击 `急停 STOP` 或关掉手机 Wi-Fi `>300ms` 立即退回 `DISARMED`；④ 拔掉 `GPIO 1` 分压采样杜邦线瞬间立即报故障码 `6` 锁死；⑤ 台式电源缓慢下调至 `10.4V` 持续 `1s` 触发 `LOW_VOLT` 锁死，回调至 `11.5V` **验证绝不自动恢复**，点击 App 复位并回中后才恢复待命使能。

### Stage 2：信号注入测堵转锁止 + 单轮架空低能量校准（限流电源 `12.0V / 2.5A`，严禁接 3S 锂电）

> **注意**：使用普通台式稳压电源做电机减速测试时，由于多数台式电源只能吐出电流不能吸收回灌电流，驱动板 `VM` 端必须已并联好 `2×1000μF/35V` 电容与 `SMBJ20A` TVS，且从低速（经济模式 `<30%` 推杆）逐步起测。

- [ ] **无接触信号注入测堵转保护（替代捏轮！）**：
  - 仅接左前轮 `FL` 电机动力线，**暂时拔掉 `FL` 编码器 `A/B` 信号线**（模拟转速为 0 的堵转信号），底盘架空。
  - 在经济模式轻推油门 `25%`（低占空比区间）：确认约 `0.8s` 后自动触发 `STALL_FL (低占空比持续卡滞过流)` 断电锁存；复位后再推油门 `70%`（高占空比区间）：确认约 `0.24s` 立即触发 `STALL_FL (大电流快速堵转)` 锁存且松手不自启！
- [ ] **单轮开环转向与编码器极性校准**：
  - 断电插回 `FL` 编码器线。先不推摇杆，用手**向前**拨动架空的 `FL` 轮，观察串口 `RPM[0]` 必须为**正数**（若为负，将 `ENC1_DIR_SIGN` 改为 `-1`）。
  - 临时设 `OPEN_LOOP_CALIB_MODE = 1`（或经济模式极轻推向前 `15%`），确认 `FL` 轮实际**向前**旋转（若向后转或立刻报 `极性反接(正反馈反转)`，将 `M1_DIR_SIGN` 改为 `-1`）。
  - 切回闭环 `OPEN_LOOP_CALIB_MODE = 0`，记录单轮空载电流、加减速与正反转切换（观察 60ms 慢衰减换向互锁平顺无冲击）时的 `VM` 最高电压峰值与 `5V` 最低电压。
  - 若需实测硬件斩波限流值 $I_{\text{trip}}$：在**断电状态**用机械夹具固定锁死单轮输出轴，台式电源限流设 `4.0A`，用示波器电流探头或串联采样电阻测高占空比下 `240ms` 切断前的斩波电流平台值，确认 $I_{\text{trip}} \le 3.3\text{A}$。

### Stage 3：四轮架空全向与环绕运动学联调（限流电源 `12.0V / 5.0A`）

- [ ] 断电接入全部 4 路电机与编码器，四轮悬空，逐轮重复 Stage 2 完成 `ENC1~4_DIR_SIGN` 与 `M1~4_DIR_SIGN` 极性校准。
- [ ] **全向运动学方向核验**：
  - **前推 `THR +`**：四轮全部向前转，稳态 `RPM` 一致。
  - **右推 `STF +`**：`FL` 前转、`FR` 后转、`RL` 后转、`RR` 前转。
  - **右打转向 `STR +`**：`FL / RL` 前转，`FR / RR` 后转。
  - **按住 `↺ 左环绕`**：后排两轮（`RL/RR`）实测 `RPM` 明显高于前排两轮（`FL/FR`，比例约 `1.8 : 1`）。

### Stage 4 & Stage 5：接入带保护 3S 锂电、由轻载到 4kg 重载落地放行

- [ ] **电池上车前核检**：用平衡口测电表测量 3S 电池三节单芯电压（如 `3.85V / 3.85V / 3.86V`），确认最大单节压差 **`< 0.05V`**，确认 BMS 保护板与主保险丝（首轮 `15A`）连接紧固，插好 `BB 响`（设 `3.55V`）。
- [ ] **空车（~2kg）50% 经济档平地测试**：验证前后、纯横移、斜 45° 平移、0.55m 目标环绕与松杆停车的轨迹平顺性。
- [ ] **满载（4kg）持续横移与动态换向温升验收**：
  - 在目标地面连续执行 3 分钟麦轮左右横移 + 多次前进/后退换向 + 急停 `STOP`。
  - 停机立刻用红外热像仪或点温枪测量 4 颗 `AT8236` 芯片表面、电机动力插头（尤其 `PH2.0`）、总开关与 DC-DC 电感温度，填写下方放行记录表。

### 整车安全放行量化记录表（全项达标签字后正式交付日常使用）

| 验收项目 | 实测记录值 | 放行合格红线 | 是否达标 |
| :--- | :--- | :--- | :---: |
| 3S 电池三节初始单芯电压 / 最大压差 | `___V / ___V / ___V`（压差 `___mV`） | 单节压差 `< 50mV`，已配 3S BMS | [ ] |
| 四路编码器 `A/B` 排针实测高电平 | `FL:__V FR:__V RL:__V RR:__V` | 严格 `3.0V ～ 3.4V`（无 5V 上拉） | [ ] |
| 单路硬件限流斩波值 $I_{\text{trip}}$（核算/实测） | `R_ISEN = ___Ω`，实测 `___ A` | 独立端子 `≤ 3.3A`；PH2.0 端子 `≤ 2.2A` | [ ] |
| 满载急减速 / 换向时 `VM` 母线最高峰值 | `___ V` | `< 28.0V`（对 35V 电容/36V 降压留裕量） | [ ] |
| 四轮齐起瞬态 `5V` 逻辑轨最低电压 | `___ V` | `≥ 4.75V`（ESP32-S3 零复位） | [ ] |
| 4kg 连续横移 3 分钟 `AT8236` 最高壳温 | `___ °C`（环温 `___ °C`） | 壳温 `< 85°C` | [ ] |
| 4kg 连续横移 3 分钟动力插头温升 $\Delta T$ | `+ ___ °C` | 温升 `< +25°C`（无软化异味） | [ ] |
| 故障/失联/采样断线锁止且不自启验证 | 断采样 / 欠压 / 堵转 / 失联 4 项 | 100% 锁止且复位回中前绝不自启 | [ ] |
