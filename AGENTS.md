# Repository Guidelines

## 项目结构与模块组织

这是一个基于 CMake 和 Pico SDK 构建的 Raspberry Pi Pico 固件项目。源码文件位于仓库根目录：

- `main.c` 负责按键消抖、启动选项更新、TinyUSB 任务、CDC 回显和 LED 状态。
- `boot_switch.h` 声明共用的状态类型和应用接口，`boot_storage.c` 负责读写启动选项。
- `esp8285.c` 处理 Wi-Fi 和 MQTT，构建时指定 `-DWIFI_ONLY=ON` 会改用 `esp8285_wifi_only.c` 进行 Wi-Fi 稳定性测试。`st7735.c` 驱动可选 TFT 屏幕。
- `tools/render_tft.c` 用来生成 `tft_art.rgb565`。修改界面后按 `Readme.md` 的步骤同步更新图像，常规构建直接嵌入图像。
- `msc_disk.c` 实现只读 FAT12 大容量存储设备。
- `usb_descriptors.c` 定义 USB 描述符。
- `tusb_config.h` 保存 TinyUSB 配置。
- `CMakeLists.txt` 定义 `pico_msd` 可执行目标及 Pico/TinyUSB 链接库。

固件模块放在根目录，主机测试和模拟硬件接口放在 `tests/`，文档图片放在 `docs/images/`。

## 构建、测试与开发命令

配置项目前先设置 `PICO_SDK_PATH`：

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
mkdir -p build
cd build
cmake ..
make
```

构建产物为 `build/pico_msd.uf2`，可复制到 BOOTSEL 模式下的 Pico。也可以使用 `cmake --build build` 代替 `make`。

## 编码风格与命名约定

固件代码使用 C11，与 `CMakeLists.txt` 保持一致。函数和变量使用小写蛇形命名，例如 `read_switch_value()` 和 `blink_interval_ms`。宏和枚举常量使用大写命名，例如 `SWITCH_PIN` 和 `BLINK_MOUNTED`。

USB、GPIO 和 LED 逻辑优先拆成小型任务函数。新增 USB 回调时必须遵循 TinyUSB 的回调命名。编辑代码块时保持缩进一致，避免无关格式化。

## 测试指南

在仓库根目录运行 `./tests/run.sh`。测试使用主机 C11 编译器，不需要 Pico SDK 或本地 Wi-Fi 配置。也可以用 `CC=clang CFLAGS=-fsanitize=address,undefined ./tests/run.sh` 进行额外检查。

需要检查显示驱动发出的像素时，运行以下命令导出 8 种界面的 128×160 大端 RGB565 文件。

```bash
mkdir -p build/frames
cc -std=c11 -I. -Itests/display st7735.c tft_art.S tests/display/test_display.c -o build/test_display
build/test_display build/frames
```

验证修改时从干净的构建目录重新构建。涉及行为变更时，将 `pico_msd.uf2` 烧录到 Pico，检查 USB 枚举、LED 闪烁、按键切换、断电恢复和只读盘中的 `switch.cfg`。涉及联网或显示时，按 `Readme.md` 中的说明验证。新增测试放入 `tests/` 并加入 `run.sh`。

## 提交与 Pull Request 规范

近期提交历史使用简短的祈使句，例如 `Add demo video link` 和 `Update Readme.md`。请沿用这种风格：提交信息保持简洁，并说明变更结果。

Pull Request 应包含变更摘要、使用的构建命令、已完成的硬件验证，以及 Pico SDK 或开发板相关假设。涉及行为变更时，建议附上串口日志或主机端 USB 枚举输出。

## 安全与配置提示

不要提交本地 Pico SDK 路径、生成的 `build/` 输出或机器相关配置。修改硬编码 USB 标识或文件系统内容时要谨慎；GRUB 集成可能依赖 `Readme.md` 中提到的文件系统 UUID 等稳定值。
