# REST API

Base URL: `http://192.168.4.1`（或状态页显示的 IP）。所有请求/响应均为 UTF-8 JSON。没有登录页，热点密码就是访问边界。

## 1. 状态

### `GET /api/status`

```json
{
  "product": "TimeMapping",
  "version": "0.0.2bate",
  "role": "main",
  "uptimeS": 123,
  "freeHeap": 183000,
  "target": "android",
  "pollingHz": 500,
  "activeProfile": "FPS 默认",
  "link": { "online": true, "rxFrames": 4218, "txFrames": 0, "crcErrors": 0, "badFrames": 0, "lastRxMs": 123000 },
  "usb": { "mounted": true, "touchReports": 301, "mouseReports": 12, "keyboardReports": 3, "sendErrors": 0, "touchCount": 3 },
  "engine": { "ticks": 61500, "paused": false, "touchCount": 3, "bindings": 8, "evictions": 0, "pointerMode": false, "pointerSupported": true },
  "storage": { "total": 1966080, "used": 41000 },
  "wifi": { "ssid": "TimeMapping-AB12", "ip": "192.168.4.1", "clients": 1, "up": true }
}
```

## 2. 全局配置

### `GET /api/config`

```json
{
  "schema": 1,
  "target": "android",
  "pollingHz": 500,
  "activeProfile": "FPS 默认",
  "iosMaxContacts": 5,
  "iosSensitivity": 1,
  "wifi": { "ssid": "TimeMapping", "channel": 6, "passwordSet": true }
}
```

密码不会下发；`passwordSet` 表示是否已设置。

### `PUT /api/config`

请求体：

```json
{
  "target": "ios",
  "pollingHz": 500,
  "activeProfile": "FPS 默认",
  "iosMaxContacts": 5,
  "iosSensitivity": 1.0,
  "wifi": { "ssid": "TimeMapping", "password": "", "channel": 6 }
}
```

- `target`: `android` / `ios`
- iOS 目标固定为混合模式（触摸 + 鼠标 + 键盘）；旧字段 `iosTouch` / `iosNativeCursor` 仍可解析但已忽略。
- `iosMaxContacts`: iOS 最大同时触点数；iPhone 建议 5，iPad 可选 10。**修改后需重启**。
- `iosSensitivity`: iOS 指针模式灵敏度

配置 PUT 响应在需要重启时返回：

```json
{ "ok": true, "rebootRequired": true, "rebootReason": "iOS 目标或触点数已修改；重启后 USB 描述符和触点预算才会生效。" }
```
- `pollingHz`: 125..1000（实际被引擎限制到 50..1000）
- `wifi.password` 留空表示保持原密码；非空必须 ≥8 位。
- 返回：

```json
{ "ok": true, "rebootRequired": false }
```

WiFi 参数变化返回 `rebootRequired: true`，需要重启后生效。

## 3. 方案

### `GET /api/profiles`

```json
{ "active": "FPS 默认", "profiles": ["FPS 默认", "MOBA"] }
```

### `GET /api/profiles/<name>`

返回完整方案 JSON（结构见 README / WebUI 导出的文件）。

### `PUT /api/profiles/<name>`

请求体是方案 JSON。服务端会校验 schema、坐标、半径、轮盘/视角范围；成功返回：

```json
{ "ok": true, "name": "FPS 默认" }
```

如果该方案是当前激活方案，保存后会立即热加载。

### `POST /api/profiles/<name>/activate`

```json
{ "ok": true, "active": "MOBA" }
```

### `DELETE /api/profiles/<name>`

- 不能删除当前激活方案；
- 不能删除内置 `FPS 默认`；
- 成功：`{"ok":true}`。

## 4. 动作

### `POST /api/action`

| 请求体 | 作用 |
|---|---|
| `{"action":"pause"}` | 暂停/恢复映射 |
| `{"action":"reset"}` | 释放所有触点/按键 |
| `{"action":"test-touch","x":0.5,"y":0.5,"ms":180}` | 在归一化坐标发一次短触摸 |
| `{"action":"test-mouse","dx":60,"dy":0}` | 发一次相对鼠标移动 |
| `{"action":"toggle-pointer"}` | Android 触屏模式切换“指针/视角”；iOS 返回 `ok:false` |
| `{"action":"reboot"}` | 600ms 后重启 |

## 5. 错误

```json
{ "error": "invalid json" }
```

| 状态码 | 含义 |
|---|---|
| 400 | JSON/字段/范围错误，或请求体为空/过大 |
| 404 | 方案不存在 |
| 405 | 方法不支持 |
| 409 | 冲突（删除激活/内置方案） |
| 500 | 存储/编码/内部错误 |

## 6. 安全

- 默认 AP 有 WPA2 密码；请修改 `shiguang123`。
- API 没有 token/登录；能连 AP 的人可以改配置。
- 不要端口映射到公网，不要在不可信网络使用开放热点。
