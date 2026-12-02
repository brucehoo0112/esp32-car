# 通信协议

## Wi-Fi
SoftAP：SSID `ESP32-CAR`，密码 `esp32car123`，信道 6，最大 4 连接，IP `192.168.4.1`。

## HTTP API
| 接口 | 说明 |
|---|---|
| `GET /` | 遥控网页 |
| `GET /power?on=1\|0` | 电机软件电源，返回 `{"ok":true,"power":bool}` |
| `GET /cmd?dir=f\|b\|l\|r\|s&speed=0..255` | 运动指令；未开电源且非停止返回 409 `{"ok":false,"error":"power_off"}`；非法 dir 返回 400 |
| `GET /status` | `{"ok":true,"up":ms,"heap":n,"moving":bool,"power":bool,"idle":ms}` |
| 其它 | 404 |

## 安全机制
- 网页按住时每 120ms 重发指令；松手/切后台立即发送停止。
- 固件 450ms 未收到指令自动停车。
