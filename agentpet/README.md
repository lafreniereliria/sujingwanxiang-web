# AgentPet · 桌宠开发包

**固件 3.6.22 · Bridge 3.6.2 · 微雪 ESP32-S3-Touch-LCD-3.5B**

先在电脑上看页面、跑测试，有板子再连接。想让编程 Agent 改代码，直接用它打开**整个解压目录**，把下面这段话发给它即可。只有想把任务状态显示在桌宠上时，才需要配置 Hook。

> 先阅读 AGENTS.md、README.md 和 docs/使用与开发.md。请识别本机系统，在项目内建立独立环境，跑 Bridge 测试和本机预览，汇报现状。不要改我的用户配置、信任 Hook 或烧录设备。接下来我想改的功能是 ______。

[使用、连接、更新和 Agent 配置](docs/使用与开发.md) · [给编程 Agent 的交接](AGENTS.md) · [验证结果与限制](docs/验证.md)

| 从顶部下拉设置 | 灯光设置 | 麦克风律动 |
| --- | --- | --- |
| ![设置](docs/images/pull-light.png) | ![极光](docs/images/lights-aurora.png) | ![律动](docs/images/lights-mic.png) |

以上是固件的 LVGL 渲染预览。网页模拟器主要用于核对 Bridge 和任务状态，页面布局沿用较早原型。

## 第一次运行

先将文件夹解压到长期使用的位置。在包含 `README.md`、`firmware/`、`bridge/` 的根目录打开终端。建议使用 Python 3.11。首次安装需要网络。所有命令都可先在无硬件环境执行。

**macOS 或 Linux**

```bash
python3.11 -m venv .pio-venv
source .pio-venv/bin/activate
python -m pip install -r requirements-dev.txt
python -m unittest discover -s bridge/tests
python bridge/daemon.py
```

**Windows PowerShell**（未做 Windows 实机验证）

```powershell
py -3.11 -m venv .pio-venv
.\.pio-venv\Scripts\python.exe -m pip install -r requirements-dev.txt
.\.pio-venv\Scripts\python.exe -m unittest discover -s bridge/tests
.\.pio-venv\Scripts\python.exe bridge\daemon.py
```

看到 `Preview mode` 和 `listening` 后保持终端开启。打开 [桌宠预览](http://127.0.0.1:8765/index.html) 和 [健康检查](http://127.0.0.1:8765/api/health)，应能看到网页和 `version` 为 `3.6.2` 的 JSON。新用户尚未选板时显示离线是正常现象。按 Ctrl+C 停止前台服务。

只想跑 Bridge 时可用 `bridge/requirements.txt` 代替 `requirements-dev.txt`，后者额外安装 PlatformIO。若系统已将 Python 3.11 命名为 `python3`，先用 `python3 --version` 核对即可。

## 下一步

另开一个终端并激活相同环境。Windows 下可把下文每条命令开头的 `python` 换成 `.\.pio-venv\Scripts\python.exe`。

| 想做什么 | 先运行什么 |
| --- | --- |
| 查看连接与实际固件版本 | `python tools/doctor.py` |
| 找到自己的板子 | `python tools/configure.py --list`，再看[选板和配对](docs/使用与开发.md#选板和配对) |
| 只编译固件 | `python -m platformio run -d firmware -e waveshare_esp32s3_35b` |
| 查看 Codex 事件配置 | `python tools/hooks.py codex`，仅打印预览 |
| 开发和验证界面 | 编译固件后执行 `python tools/test_ui.py drawer swipe lights`，需要本机 C/C++17 编译器 |

## 与日常使用版的区别

- 保留 3.6.22 的固件运行代码、字体和图像源码，固定依赖版本。接收方在自己的电脑上编译。这里没有预烧录的整机镜像。
- 共享版使用独立目录 `~/.agentpet-devkit/`。未选板时不尝试打开串口或启动配对服务。初次安装默认关闭 Codex 桌面活动读取和天气查询。没有原使用者的凭证、个人配置、Hook 或编译环境。
- 额度页保留 UI、数据格式和差额逻辑，移除了企业内部取数和登录实现。网页用演示数据，真机等待有效数据。打印状态需自行配置 Bambuddy。时间和夜间规则沿用北京时间。
- 已在 macOS 验证编译及离线测试。macOS 菜单栏、桌面活动补偿与部分系统发现功能依赖 macOS。其他系统可先用前台 Bridge，按本机串口和网络环境验证硬件。

请只转发原始开发包，避免把个人配对目录或改过的工作目录一起发出。
