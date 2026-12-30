# 接手 AgentPet

这是可独立开发的源码快照。先读 [README](README.md) 和 [使用与开发](docs/使用与开发.md)。基线是 3.6.22 固件、3.6.2 Bridge。用设备心跳确认真机版本，不以菜单壳或网页原型的版本为准。

## 首次接手

1. 识别系统、Python 版本、项目根目录和用户本次目标。检查工作树已有修改。没有 Git 历史时保留原包作为参照。
2. 按 README 在项目内建 `.pio-venv`，先运行 `python -m unittest discover -s bridge/tests`。可在无硬件条件启动 Bridge 查看网页。用户只要求改代码时，无需把编程 Agent 接入桌宠。
3. 用户授权连接真机时核对物理型号、端口和目标版本。设备选择和 Hook 安装都是用户级设置。未获授权时保留现有配置，不替用户信任 Hook 或授予审批。
4. 按下表定位改动。固件改动需从当前源码编译并核验新版本。区分模拟测试、软件回执和实际手感、画面、声音。只报告已经完成的验证。

## 代码地图

| 任务 | 首先阅读 |
| --- | --- |
| 启动、调度、状态帧、协议 | `bridge/daemon.py` 的 `BridgeCore` 和 `to_serial_frame` → `protocol/state_schema.json` → `firmware/include/pet_protocol.h` 和 `firmware/src/main.cpp` |
| 任务接入与去重 | `bridge/agentpet_hook.py`、`grok_hook.py`、`providers/agent_hooks.py`、`providers/codex_activity.py`、`tools/hooks.py` |
| 选板、串口、配网、OTA | `tools/configure.py`、`bridge/kit_settings.py`、`serial_link.py`、`wireless.py`、`ota.py`、`firmware/src/radio.cpp` 和 `pet_ota.cpp` |
| 首页眼睛、翻页、设置 | `firmware/src/ui_manager.cpp`、`ui_eyes.cpp`、`ui_interaction.cpp`、`ui_drawer.cpp`、`ui_settings.cpp`、`firmware/include/page_swipe.h` 和 `touch_filter.h` |
| 工作日、专注、提醒 | `firmware/include/workday.h`、`firmware/src/ui_workday.cpp` 和 `ui_focus.cpp` |
| 姿态与重力 | `firmware/src/sensor_bus.h`、`ui_toy.cpp`、`firmware/include/imu_gesture.h`、`toy_gravity.h`、`toy_physics.h` |
| 灯、声音、麦克风 | `firmware/include/board_pins_35b.h`、`audio_level.h`、`led_arc.h`、`led_effects.h`、`music_meter.h`、`firmware/src/ui_lights.cpp` 和 `speaker.cpp` |
| 桌面端和网页 | `macos/AgentPet.swift`、`macos/build.py`、`simulator/index.html`、`simulator/workday.html`、`bridge/wifi.html` 和 `bridge/music.html` |

表内省略目录的文件沿用同一行前一个目录。实机界面由 LVGL 绘制，修改网页不会直接改变固件。增加中文文案时先检查字体覆盖。生成资源已经提交，通常不要重建。需要重建时从 `firmware/` 执行 `tools/build_ui.py` 文件头的依赖命令，并指定 `../simulator/index.html`。游戏素材由 `node tools/build_toy.cjs` 生成。保留 `firmware/src/generated/NotoSansSC-OFL.txt`。

## 回归顺序

从项目根目录执行，以下操作无需接板。前两条分别验证桥接与设备端构建。第三条在本机编译 LVGL 和 C++17 测试，依赖刚装好的 PlatformIO 库与本机编译器。

```bash
python -m unittest discover -s bridge/tests -v
python -m platformio run -d firmware -e waveshare_esp32s3_35b
python tools/test_ui.py drawer swipe lights touch volume_panel home eyes led_arc led_effects motion music_meter toy_bench toy_physics workday
```

macOS 可进一步运行以下命令。若刚改过 LVGL 配置或字库，请先重建测试用静态库。它不进入设备固件。

```bash
python tools/test_ui.py --library
cd firmware
python tests/check_queue.py
python tests/check_gravity.py
python tests/check_imu.py
python tests/check_speaker.py
python tests/check_volume.py
cd ..
```

- 触摸回归至少覆盖七页循环、断触、下拉返回原页、滑杆隔离和静音。音量保存键 `volumePct` 与历史 `volume` 刻度不同。
- 不要在显示循环中等待网络。增减协议字段时核对 4096 字节链路预算、兼容性、UTF-8 截断和真机回执。当前最多三张任务卡。
- 地区和企业服务均为可替换的数据源。用模拟数据写测试。不要自动读取用户会话内容或打印设备私钥、令牌、网络密码、原始 Hook 输入。
- 要发布新固件，先改 `PET_VERSION`，记录板型、版本、依赖、测试和镜像校验值。固件与 Bridge 分开升级。按操作手册选择上传方式。暂时没有板子时明确写出未验证的硬件项。
- 分享源码前移除虚拟环境、`.pio`、`__pycache__`、用户配置、实际回执及打包应用。`SHA256SUMS` 仅用于核对最初收到的文件，修改后出现差异是预期行为。
