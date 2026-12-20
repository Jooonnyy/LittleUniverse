# BLE 协议

设备广播名：`LittleUniverse`（ESP32-S3 仅 BLE）。

## 服务与特征值

| 名称 | UUID | 属性 |
|---|---|---|
| Service | `8227e4a5-8f9f-4a8c-8a57-f2dfc503b54c` | — |
| CMD | `5b7d7dce-1c3f-4e06-a460-85885a787c3b` | Write |
| DATA | `05196c20-14f3-4202-a9bc-bce5caa83d2c` | Write |
| STATUS | `02ae1cae-ff42-454d-951a-02fdf52e442b` | Read / Notify |

MTU 协商 247，数据分块建议每包载荷 240 字节（带序号共 242）。

## 命令（写 CMD，首字节为命令字）

| 命令 | 格式 | 说明 |
|---|---|---|
| `B` | `B, slot u8, w u16LE, h u16LE, total u32LE, crc32 u32LE` | 开始传图。slot = 场景 0–8，每场景一张图互不影响（最大 160×160） |
| `E` | `E` | 传图结束，设备校验 CRC 后保存 |
| `R` | `R, slot u8` | 恢复该场景的内置默认吉祥物（删除该槽保存图；不带 slot 时为 0） |
| `C` | `C, scene u8` | 切换场景 0–8 |
| `M` | `M` | 切换棱镜镜像 |

## 数据（写 DATA）

每包：`seq u16LE + 载荷`，seq 从 0 递增，必须严格顺序。
载荷为图片数据：RGB565 像素（小端）+ 1-bit 透明掩码
（MSB 优先，1 = 显示，0 = 透明），总长 `w*h*2 + ceil(w*h/8)`。

## 状态通知（STATUS Notify）

| 通知 | 格式 | 说明 |
|---|---|---|
| `P` | `P, percent u8` | 接收进度 0–100 |
| `O` | `O` | 操作完成（保存成功 / 已恢复默认） |
| `X` | `X, code u8` | 错误，见下 |
| `I` | `I, scene u8, mirror u8, maskLo u8, maskHi u8` | 当前状态（切场景/镜像/保存后发送）；mask bit i = 场景 i 已有自定义图 |

错误码：1 未知命令或命令过短；2 不支持的槽位；3 尺寸/长度不合法；
4 内存不足；5 未开始就结束；6 长度不足；7 分块乱序；
8 数据超长；9 CRC 不匹配（旧图保留）；10 保存失败。

## 保存格式

LittleFS 每场景一个文件 `/mascot<slot>.bin`（slot 0–8）：文件头 16 字节
（魔数 `LUM1`、w u16LE、h u16LE、载荷长 u32LE、载荷 CRC32 u32LE）
+ 载荷。先写 `/mascot<slot>.tmp` 再改名，防断电损坏旧图。
主页只加载当前选中场景的图片；该场景无图或校验失败时回退内置位图。
旧版单图文件 `/mascot.bin` 开机时自动迁移为场景 0 的图。

## 手机端

`docs/index.html` 为 Web Bluetooth 控制台（安卓 Chrome），
通过 GitHub Pages 托管（Settings → Pages → main 分支 `/docs` 目录）。
先选目标场景，再选图，浏览器内裁剪为 100×128、转 RGB565 + 掩码后分块发送到该场景槽位；恢复默认也只作用于所选场景。

## 安全

当前无配对/密码，附近设备可连接控制。需要时再加绑定与密码。
