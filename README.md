# 溯鲸万象 · SUJING WANXIANG Studio Portal

**让研究中的想法，落地成可用的系统**  
*Turn Research Ideas into Production-Ready Systems*

溯鲸万象（WhaleTrace Research Systems）是一家位于北京海淀的软件与科研工具研发工作室，面向高校科研团队与个人开发者承接**数据管理、科学可视化、模型仿真与系统集成**等软件研发需求，并提供**软著申请、第三方软件鉴定与科研成果转化**支持。

## 核心特性

- **前沿科技暗色视觉**：对标主流 AI 创业公司与前沿研究实验室主页，内联动态鲸形等深线（Bathymetric Whale Contour）与科研流水线遥测视图。
- **四大业务交互工作台**：支持实时切换查看 `01 数据管理`、`02 科学可视化`、`03 模型仿真`、`04 系统集成` 的适用场景、标准交付产物、系统探针与技术栈。
- **典型案例交互筛选**：支持按业务方向实时筛选 6 类典型交付样例。
- **结构化需求简报生成器**：在线填写项目要素后自动生成规范的《项目需求咨询单》，支持一键复制或唤起邮件客户端发送至 `hello@sujingwanxiang.com`。
- **中英双语切换 & 零外部阻塞依赖**：纯原生 HTML5 / CSS3 / ES6 构建，无外部慢速字体或第三方水印，首屏 Gzip 后约 30 KB。

## 本地运行

```bash
python3 -m http.server 8080
# 浏览器打开 http://127.0.0.1:8080
```

## 部署至阿里云 ECS

```bash
./deploy.sh root@47.105.98.170
```

## 3D 打印建模共建文档库

本仓库新增 [`3d-print-playbook/`](./3d-print-playbook/README.md) 目录，面向工作室与合作朋友共建 **Bambu Lab X2D 3D 打印设计与制造规范**——协作者可依据其中的设备包络、DFM 准则、实打公差基线与 `AGENTS.md`（AI Agent 建模规范）完成建模并提交交付包，由工作室 X2D 统一试打验证与切片交付。

## AgentPet 电子桌宠开发包

面向微雪 ESP32-S3-Touch-LCD-3.5B，包含 3.6.22 固件源码、Bridge 3.6.2、网页预览、Agent 接入脚本与自动化测试。没有开发板也可以在电脑上试运行。

[下载 3.6.22 开发包 ZIP](https://raw.githubusercontent.com/lafreniereliria/sujingwanxiang-web/main/downloads/AgentPet-3.6.22-DevKit.zip) · [浏览源码与快速开始](./agentpet/README.md) · [连接、更新和 Agent 配置](./agentpet/docs/使用与开发.md) · [给编程 Agent 的交接说明](./agentpet/AGENTS.md)

解压后直接用编程 Agent 打开开发包根目录。如果克隆整个仓库，请从 `agentpet/` 子目录开始。首次运行默认进入本机预览模式，实际接板时再选择自己的设备。
