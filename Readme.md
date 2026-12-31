# 使用 Raspberry Pi Pico 实现硬件启动选择开关

这是一个基于 Raspberry Pi Pico、Pico SDK 和 TinyUSB 的硬件启动选择项目。按下按键或发送 MQTT 命令即可选择下次启动的系统。Pico 通过只读 USB 盘提供 `switch.cfg`，GRUB 读取其中的 `os_hw_switch` 值并选择默认启动项。只用按键和 USB 时，无需连接屏幕或配置网络。

项目灵感来自 [Hackaday.io: Hardware Boot Selection Switch](https://hackaday.io/project/179539-hardware-boot-selection-switch)。完整制作步骤可参考 [Hackster.io 项目页](https://www.hackster.io/Madrajib/hardware-boot-select-switch-using-pico-a3e3d5)，演示视频见 [YouTube](https://youtu.be/8JmKnxeOoC0)。

## 工作原理

- Pico 通过 TinyUSB 同时提供 CDC 和 MSC 接口。
- 只读 FAT12 盘中包含 `switch.cfg`，内容为 `set os_hw_switch=0` 或 `set os_hw_switch=1`，行尾有一个换行符。
- 固件使用 `SWITCH_PIN` 作为轻触按键输入，每按下一次在 `0` 和 `1` 之间切换。
- 切换后固件先保存并校验选项，再更新 USB、屏幕和 MQTT 状态。重复选择同一系统不会写入 flash。没有有效记录时默认选择 Ubuntu。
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

按键接法为 `GPIO28 <-> 3V3`，固件启用内部下拉，按下时为高电平。按下和释放各需稳定 30 毫秒。长按只切换一次，上电时已按住的按键需先释放。

### 启动选择界面

屏幕中央显示下次启动的系统。橙色的 `0` 对应 Ubuntu，蓝色的 `1` 对应 Windows。按一下按键即可切换。右上角单独显示网络状态，以下两张预览分别演示「连接中」和「MQTT」。

![Ubuntu 和 Windows 启动选择界面](docs/images/tft-ui.png)

| 屏幕状态 | 含义 |
| --- | --- |
| 连接中 | 正在初始化或连接 Wi-Fi |
| Wi-Fi | Wi-Fi 已连接，常规固件正在连接或重试 MQTT |
| MQTT | 已订阅命令并发布当前选项 |
| 离线 | 未配置网络，或网络断开后正在等待重试 |

网络状态变化时只刷新顶部 24 行，切换系统时更新下方 136 行。固件每次主循环最多发送一行，初始化和刷新期间仍处理 USB 和按键。USB 挂起时关闭背光并暂停绘制，恢复后补画变化的内容。

## V5 可打印外壳

外壳适配本项目使用的 Type-C 版 RP2040 Pico W 兼容板、1.8 寸 TFT 屏和 5.5 mm 轻触按键。主板与屏幕并排固定在背板上，USB 从底部出线，背面可用双面胶竖贴在机箱前面板。外壳尺寸为 74 × 76 × 8.2 mm，含键帽总厚 9.0 mm。

![V5 外壳与内部布局](enclosure-v5/views/Overview.png)

首次打印建议先用[右半壳试件](enclosure-v5/print/Pico_check.3mf)核对 USB 和按键位置。[V5 打印与装配说明](enclosure-v5/README.md)中提供单色和四色 3MF、STL、STEP、参数化源码及[贴胶与装配图](enclosure-v5/Guide.pdf)。

## ESP8285 Wi-Fi 与 MQTT

这块 RP2040 Pico W 兼容板的 Wi-Fi 模块是 ESP8285，原理图中它通过 UART 连接到 RP2040：

| RP2040 引脚 | ESP8285 引脚 | 说明 |
| --- | --- | --- |
| `GPIO0` | `RXD` | RP2040 发送到 ESP8285 |
| `GPIO1` | `TXD` | RP2040 接收 ESP8285 |

联网需要支持 MQTT AT 命令的 ESP8285 固件。配置了 SSID 后，固件使用 `uart0` 的 `115200 8N1` 模式与模块通信。未配置或 SSID 为空时跳过联网。首次配置时从示例复制一份本地文件，已有配置请直接编辑。

```bash
cp -n wifi_config.example.h wifi_config.local.h
```

然后编辑 `wifi_config.local.h`：

```c
#define WIFI_SSID "your-wifi-ssid"
#define WIFI_PASSWORD "your-wifi-password"
```

本地文件已被 Git 忽略。也可以在其中定义 `MQTT_HOST`、`MQTT_PORT`（整数）和 `MQTT_CLIENT_ID`。主题会随客户端 ID 自动更新。修改后需重新编译和烧录。以下是默认配置。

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

控制消息使用表中的小写纯文本，不附加引号或换行。请勿对 `toggle` 使用保留消息，否则重新订阅时会再次切换。固件会保留系统状态和在线状态，每 30 秒更新一次在线状态。连接失败后，重试间隔从 1 秒逐次加倍，最长 30 秒。期间按键和 USB 继续工作。

Linux 上可以用下面命令查看 USB CDC 串口日志，设备名可能是 `/dev/ttyACM0` 或 `/dev/ttyACM1`。终端打开 DTR 后会收到当前选项和网络状态。日志显示 AT 命令名并省略连接参数。遇到 `+CWJAP:1` 表示接入点连接超时，其他错误码可查阅 [ESP-AT Wi-Fi 命令说明](https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/Wi-Fi_AT_Commands.html)。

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

### 修改屏幕图案（可选）

正常构建直接使用仓库中的 `tft_art.rgb565`。只有修改图案或文字时，才需要在主机安装 Cairo 开发库、pkg-config、Ubuntu Sans 和 Noto Sans CJK SC 字体。修改 `tools/render_tft.c` 后，在仓库根目录重新生成图像并构建固件。

```bash
mkdir -p build
cc -std=c11 -O2 -I. tools/render_tft.c -o build/render_tft $(pkg-config --cflags --libs cairo) -lm
build/render_tft build/tft_art.rgb565 && mv build/tft_art.rgb565 tft_art.rgb565
cmake -S . -B build
cmake --build build
```

图像以高字节在前的 RGB565 格式保存在 flash 中。屏幕驱动直接取用对应的状态栏和系统图案，无需在 RAM 中保存整帧像素。

### 单独测试 Wi-Fi

配置好本地 SSID 和密码后，可以单独构建不含 MQTT 客户端的固件。使用独立目录可保留常规版。

```bash
cmake -S . -B build/wifi-only -DWIFI_ONLY=ON
cmake --build build/wifi-only
```

烧录 `build/wifi-only/pico_msd.uf2` 后打开 USB CDC 串口。从第一条 `[wifi] GOT IP` 开始计时。此后 Pico 每 10 秒通过 UART 发送一次 `AT+CWJAP?` 查询关联状态和信号强度，不发送 ping、TCP 或 MQTT 请求，也不强制重新入网。ESP8285 可以自行重连。

记录 `[wifi] DISCONNECT` 和下一次 `[wifi] GOT IP` 的时间，统计掉线和恢复情况。`NO AP` 表示采样时没有关联接入点。`query error` 或 `no sample` 只表示本次未获得有效采样。该测试不验证 IP 数据传输是否正常。需要恢复 MQTT 时重新烧录常规版。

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

## 验证

在仓库根目录运行主机测试。测试使用模拟硬件和独立的网络配置，需要 POSIX shell、C11 编译器和支持 `.incbin` 的汇编器。可在 Linux 上使用 GCC 或 Clang。

```bash
./tests/run.sh
```

测试覆盖 FAT12 内容与分段读取、写保护、旧版记录恢复、写入中断和扇区擦除、屏幕增量绘制、串口分片、连续到达的 MQTT 命令、重试以及离线模式。

实机验证建议按以下顺序进行。

1. 检查 USB CDC 和 MSC 枚举。Linux 上用 `lsblk -o NAME,LABEL,UUID,RO,MOUNTPOINTS` 确认 `TinyUSB MSC` 的 UUID 为 `0000-1234` 且 `RO` 为 `1`。LED 在未挂载、已挂载、挂起时分别每 250、1000、2500 毫秒翻转一次。
2. 按键切换两种系统，检查屏幕。屏幕应为深色背景、白色系统名，Ubuntu 图标为橙色，Windows 图标为蓝色。若黑白和主题色都反转，检查 ST7735S 的反色设置。本项目的屏幕使用 `INVOFF`（`0x20`）。
3. 切换后重新打开串口并启用 DTR，核对当前选项。主机可能缓存文件内容，重新挂载或重新插入后再检查 `switch.cfg`，同时验证断电恢复。
4. 配置联网后，订阅状态主题再发送 `status`，确认收到新的回复。断开并恢复网络，检查重新订阅和状态发布，避免仅凭保留消息判断在线状态。

## 项目文件

| 文件 | 用途 |
| --- | --- |
| `main.c`、`boot_switch.h` | 主循环、按键、USB 回调和共用状态 |
| `boot_storage.c` | 保存启动选项并恢复最近的有效记录 |
| `esp8285.c`、`wifi_config.h` | 串口收发、Wi-Fi 和 MQTT 连接及命令 |
| `st7735.c` | 分步初始化屏幕并刷新变化的区域 |
| `tft_art.h`、`tft_art.S`、`tft_art.rgb565` | 屏幕图像布局及固件内嵌的像素数据 |
| `tools/render_tft.c` | 在主机上生成屏幕图像 |
| `msc_disk.c` | 虚拟 FAT12 磁盘和动态 `switch.cfg` 内容 |
| `usb_descriptors.c`、`tusb_config.h` | CDC、MSC 描述符和 TinyUSB 编译配置 |
| `CMakeLists.txt` | Pico SDK 构建入口 |

## 注意事项

- 不要随意修改文件系统 UUID，GRUB 配置依赖该值定位设备。
- 固件沿用 2 MiB Pico 的配置地址 `0x1FF000`，保留 4 KiB 扇区。固件兼容旧版首条记录，后续每次变更追加一页，16 页用完后才擦除。如果恰在擦除后、新记录写完前断电，仍可能丢失选择。更换开发板时请核对 flash 容量。
- 本地 Wi-Fi 参数会编译进固件，请勿公开带有真实凭据的 UF2。默认 MQTT 连接使用明文 TCP，请在受信任的网络中使用并限制控制主题的写权限。
- 如果更改 `SWITCH_PIN`，需要同步调整轻触按键接线。
- 写入 GRUB 配置前，请确认 Linux 和 Windows 对应的菜单编号。
