# 使用 Raspberry Pi Pico 实现硬件启动选择开关

这是一个基于 Raspberry Pi Pico、Pico SDK 和 TinyUSB 的硬件启动选择项目。Pico 会模拟一个 USB 大容量存储设备，向主机提供 `switch.cfg` 配置文件；GRUB 读取该文件中的 `os_hw_switch` 值后，根据轻触按键保存的系统选项选择默认启动项。

项目灵感来自 [Hackaday.io: Hardware Boot Selection Switch](https://hackaday.io/project/179539-hardware-boot-selection-switch)。完整制作步骤可参考 [Hackster.io 项目页](https://www.hackster.io/Madrajib/hardware-boot-select-switch-using-pico-a3e3d5)，演示视频见 [YouTube](https://youtu.be/8JmKnxeOoC0)。

## 工作原理

- Pico 通过 TinyUSB 同时提供 CDC 和 MSC 接口。
- MSC 盘中包含 `switch.cfg`，内容类似 `set os_hw_switch=0`。
- 固件使用 `SWITCH_PIN` 作为轻触按键输入，每按下一次在 `0` 和 `1` 之间切换。
- 当前选项会保存到 Pico flash 末尾保留的 4KB sector，断电或重启后恢复上次选择。
- GRUB 启动时查找该 USB 盘，加载 `switch.cfg`，再决定启动 Ubuntu、Windows 或默认系统。

当前代码中按键引脚为 `GPIO 28`：

```c
#define SWITCH_PIN 28
```

## 硬件照片

Raspberry Pi Pico 主板参考照片：

![Raspberry Pi Pico 主板](docs/images/pico-board.png)

可选的 TFT 状态屏使用 1.8 寸 128x160 ST7735S SPI 模块，用来显示当前将启动的系统：

![1.8 寸 128x160 ST7735S TFT 屏幕](docs/images/tft-st7735s.png)

| TFT 引脚 | Pico 引脚 | 说明 |
| --- | --- | --- |
| `GND` | `GND` | 地 |
| `VDD` | `3V3(OUT)` | 3.3V 供电 |
| `SCL` | `GPIO18` | SPI0 SCK |
| `SDA` | `GPIO19` | SPI0 MOSI |
| `RST` | `GPIO20` | 屏幕复位 |
| `DC` | `GPIO16` | 数据/命令选择 |
| `CS` | `GPIO17` | SPI 片选 |
| `BLK` | `GPIO21` | 背光控制 |

按键接法为 `GPIO28 <-> 3V3`，固件启用内部下拉；按下时为高电平。屏幕显示规则与 `switch.cfg` 保持一致：`0` 显示 Ubuntu，`1` 显示 Windows。屏幕底部会显示网络状态：`net init` 表示正在初始化，`net wifi` 表示 Wi-Fi 已连接但 MQTT 未就绪，`net mqtt` 表示 MQTT 已连接，`net off` 表示网络流程失败。USB suspend 时固件会关闭背光，resume 后重新打开并刷新当前状态。

## ESP8285 Wi-Fi 与 MQTT

这块 RP2040 Pico W 兼容板的 Wi-Fi 模块是 ESP8285，原理图中它通过 UART 连接到 RP2040：

| RP2040 引脚 | ESP8285 引脚 | 说明 |
| --- | --- | --- |
| `GPIO0` | `RXD` | RP2040 发送到 ESP8285 |
| `GPIO1` | `TXD` | RP2040 接收 ESP8285 |

固件会初始化 `uart0` 为 `115200 8N1`，通过 ESP8285 AT 固件连接 Wi-Fi，然后连接 MQTT broker。Wi-Fi 名称和密码可以保存在本地 `wifi_config.local.h`，该文件已被 git 忽略；仓库中的 `wifi_config.h` 只提供空默认值，保证干净 checkout 可以编译。需要联网测试时先从示例文件复制并填写本机配置：

```bash
cp wifi_config.example.h wifi_config.local.h
```

然后编辑 `wifi_config.local.h`：

```c
#define WIFI_SSID "your-wifi-ssid"
#define WIFI_PASSWORD "your-wifi-password"
```

MQTT 配置如下：

| 配置项 | 值 |
| --- | --- |
| Broker | `192.168.5.102` |
| Port | `1883` |
| Client ID | `pico-001` |
| 控制主题 | `boot-switch/pico-001/cmd` |
| 状态主题 | `boot-switch/pico-001/state` |
| 在线主题 | `boot-switch/pico-001/availability` |

控制主题支持这些文本消息：

| Payload | 行为 |
| --- | --- |
| `ubuntu` | 设置 `os_hw_switch=0` |
| `windows` | 设置 `os_hw_switch=1` |
| `toggle` | 在 Ubuntu 和 Windows 之间切换 |
| `status` | 重新发布当前状态 |

Linux 上可以用下面命令查看 USB CDC 串口日志，设备名可能是 `/dev/ttyACM0` 或 `/dev/ttyACM1`：

```bash
picocom -b 115200 /dev/ttyACM0
```

可以用 `mosquitto_sub` 观察状态：

```bash
mosquitto_sub -h 192.168.5.102 -t 'boot-switch/pico-001/#' -v
```

用 `mosquitto_pub` 发送控制命令：

```bash
mosquitto_pub -h 192.168.5.102 -t boot-switch/pico-001/cmd -m ubuntu
mosquitto_pub -h 192.168.5.102 -t boot-switch/pico-001/cmd -m windows
mosquitto_pub -h 192.168.5.102 -t boot-switch/pico-001/cmd -m toggle
mosquitto_pub -h 192.168.5.102 -t boot-switch/pico-001/cmd -m status
```

## 环境要求

- Raspberry Pi Pico 或兼容 RP2040 开发板
- Pico SDK，并已设置 `PICO_SDK_PATH`
- CMake 3.12 或更高版本
- 可用的 C/C++ 交叉编译工具链

## 编译与烧录

```bash
git clone <this-repository-url>
cd hardware_boot_selection_switch

mkdir -p build
cd build
cmake ..
make
```

编译完成后，将生成的 `build/pico_msd.uf2` 复制到处于 BOOTSEL 模式的 Pico。烧录后，主机应能识别到一个 TinyUSB MSC 设备。

## Ubuntu / GRUB 配置

编辑 GRUB 自定义配置：

```bash
sudo vim /etc/grub.d/40_custom
```

加入以下逻辑。示例中的 `0000-1234` 是固件中 FAT12 盘的文件系统 UUID：

```bash
# 查找硬件开关对应的 USB 存储设备
search --no-floppy --fs-uuid --set hdswitch 0000-1234

# 找到设备后读取 switch.cfg，并根据开关位置选择启动项
if [ "${hdswitch}" ] ; then
  source ($hdswitch)/switch.cfg

  if [ "${os_hw_switch}" == 0 ] ; then
    # 启动 Ubuntu
    set default="0"
  elif [ "${os_hw_switch}" == 1 ] ; then
    # 启动 Windows
    set default="2"
  else
    # 回退到系统默认配置
    set default="${GRUB_DEFAULT}"
  fi
else
  set default="${GRUB_DEFAULT}"
fi
```

保存后更新 GRUB：

```bash
sudo update-grub
```

`set default` 的编号需要根据本机 GRUB 菜单顺序调整。修改前建议先备份 `/etc/grub.d/40_custom`。

## 项目文件

- `main.c`：初始化 GPIO、TinyUSB，并循环处理 USB 与 LED 状态。
- `msc_disk.c`：实现虚拟 FAT12 磁盘和动态 `switch.cfg` 内容。
- `usb_descriptors.c`：定义 CDC、MSC 和字符串描述符。
- `tusb_config.h`：TinyUSB 编译配置。
- `CMakeLists.txt`：Pico SDK 构建入口。

## 注意事项

- 不要随意修改文件系统 UUID，GRUB 配置依赖该值定位设备。
- 固件链接时会保留最后 4KB flash sector 作为按键选择存储区，不要把它用于代码或其他数据。
- 如果更改 `SWITCH_PIN`，需要同步调整轻触按键接线。
- 写入 GRUB 配置前，请确认 Linux 和 Windows 对应的菜单编号。
- 当前项目未包含自动化测试，建议每次修改后重新编译并在 Pico 上验证 USB 枚举、按键切换、断电后选项恢复和屏幕显示。
