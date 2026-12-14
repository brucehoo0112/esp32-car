# 项目演进路线图

## 已完成里程碑：2WD FPV 机甲遥控基线（当前运行态）
- [x] ESP32-S3-N16R8 SoftAP（`ESP32_S3_CAR`）+ UDP `8888` 低延迟控车与真实 RSSI 遥测 + `300ms` 安全看门狗
- [x] HTTP `81` 端口 Core 0 PSRAM MJPEG 图传架构（无摄像头安全跳过）
- [x] Stitch 赛博战术青蓝横屏机甲 HUD 设计与 Flutter iOS Release 真机部署验收

---

## 下一代升级蓝图：4WD 520 麦克纳姆轮 + 果蝇类脑自动驾驶
完整架构、四维电气 SOA 核算与采购 BOM 详见：[upgrade_plan/4wd_mecanum_flybrain_plan.md](../upgrade_plan/4wd_mecanum_flybrain_plan.md)

### Phase 1：4WD 520 麦轮底盘与安全供电底座
- [ ] 采购 ~260×200mm 双层铝合金麦轮底盘 + 4× `JGB37-520`（12V 编码器电机）+ 串口四路 `AT8236`（6A/40V 硬件限流）闭环驱动板
- [ ] 完成 `3S 25C` 动力锂电 + `20A` 熔断开关 + Rail A `5V/3A` 洁净降压 + `47kΩ/10kΩ (5.7:1)` 电压采样接线并执行上电五步点检
- [ ] 迁移 `ESP32-S3-N16R8` 主控，升级固件与 Flutter App 支持麦轮三自由度全向操控 $(v_y, v_x, \omega)$

### Phase 2：仿生激光复眼与果蝇连接组子回路边缘自驾
- [ ] 通过 `TCA9548A` I2C 扩展挂载 3× `VL53L5CX`（192 区激光复眼）+ 9 轴 IMU，部署独立 `ESP32-S3-CAM` 图传
- [ ] 编写离线脚本提取 Google 开源雄性果蝇连接组 `LPLC2/LC4` 迫近避障与中央复合体 `E-PG/P-EN/PFL3` 寻路子图（~2,000 LIF 神经元 CSR 矩阵）
- [ ] 在 ESP32-S3 Core 0 实现 `200Hz` C++ 离散脉冲神经网络推理，打通侧闪避障与相对航点自动寻路

### Phase 3：大小脑双层全连接组终局扩展（可选）
- [ ] 二层加装地瓜 RDK X5 / 树莓派 5（接入预留 Rail B `5.1V/6A` 独立降压轨）
- [ ] 通过原生 USB 高速链路协同底层 ESP32-S3 运动小脑，运行 10 万+ 神经元果蝇全脑脉冲网络或视觉 SLAM
