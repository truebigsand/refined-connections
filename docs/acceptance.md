# 验收记录

目标机与凭据均为本地信息，本文件只记录脱敏后的结果。凭据通过本机 keyring 读取到
进程内存，不打印、不落盘、不入库。

## 2027-01-02 · 里程碑 2：RDP 引擎核

目标：真实 Windows 11 专业版主机（占位名 `win11-laptop`），经 Tailscale 直连 3389。
工具：`build/tools/rdp-probe`（无头探针）+ `meson test`。

| 验收项 | 方法 | 结果 |
|---|---|---|
| NLA 登录与建连 | `rdp-probe`，`RC_RDP_SECONDS=6` | 通过：`STATE connected`，会话保持，6 秒内收到 28–29 帧 |
| 证书 TOFU 首次确认 | `RC_RDP_CERT=store` | 通过：收到 `certificate-verify changed=no`，确认后写入 `known-hosts` |
| 已信任证书静默连接 | 策略 `reject` + 已有记录 | 通过：不再询问，直接连上并出帧 |
| 证书变更告警 | 篡改 `known-hosts` 指纹后策略 `reject` | 通过：`changed=yes` 且带旧/新指纹，拒绝后连接中止（证书类错误） |
| 画面渲染 | `frame-ready` 统计 | 通过：首帧 1280×720，stride 5120，BGRA 像素非空 |
| 动态分辨率 | 请求 1600×900 | 通过：`SendMonitorLayout` 1 次 → `DesktopResize 1600x900` |
| 奇偶宽度去重 | 请求 1281×721（归整 1280×720），随后每 300ms 重复 3 秒 | 通过：仅发送 1 次、收到 1 次 `DesktopResize 1280x720`，重复请求零新增发送 |
| 单元测试 | `meson test -C build` | 3/3 通过：layout（含奇偶宽度回归序列）、input 键码表、UI 模板加载 |

待人工验收（无头环境无法模拟点击/按键）：新建连接对话框交互、真实键鼠输入手感、
证书对话框外观、标签页开关与断开按钮。

## 2027-01-02 · 里程碑 3：连接管理

| 验收项 | 方法 | 结果 |
|---|---|---|
| 连接存储读写 | `tests/test-connection-store`（临时目录） | 通过：保存/重载/改名/删除、中文名称、各选项字段保持 |
| 单元测试 | `meson test -C build` | 4/4 通过（新增 connection-store） |
| 启动冒烟 | 构建目录启动 3 秒，`G_DEBUG=fatal-warnings` | 通过：无告警 |
| 对话框/主窗口模板 | `tests/test-ui` | 通过 |

待人工验收：新建/编辑/删除连接、记住密码写入 keyring、重启后列表恢复与一键连接。

## 2027-01-02 · 里程碑 4：剪贴板与映射盘

| 验收项 | 方法 | 结果 |
|---|---|---|
| CLIPRDR 握手 | 真机探针 `RC_RDP_LOCAL_TEXT=…` | 通过：ServerCapabilities（file_clip=yes）→ MonitorReady → 发送 ClientFormatList(text=yes) |
| 本地文件广告 | `RC_RDP_LOCAL_FILE=…`（仅文件） | 通过：握手后 ClientFormatList(files=yes) |
| 剪贴板通道日志 | 通道连接/断开 | 通过：连上即连接、断开即复位 |
| 映射盘注册 | `RC_RDP_DRIVE=<目录>` | 通过：rdpdr 加载 drive 服务并注册设备 `share`（`\\tsclient\share`） |
| 单元测试 | `meson test -C build` | 4/4 通过；启动冒烟无告警 |

待人工验收：双向文本复制粘贴、双向文件复制粘贴（含中文文件名/大文件）、远程资源管理器访问 `\\tsclient\share`。

## 2027-01-02 · 里程碑 5：声音

| 验收项 | 方法 | 结果 |
|---|---|---|
| 远程声音后端 | 探针 `RC_RDP_AUDIO=1` | 通过：FreeRDP 加载 pulse 后端（rdpsnd），未落回 fake |
| 麦克风后端 | 探针 `RC_RDP_MIC=1` | 通过：audin 加载 pulse 后端 |
| 选项持久化 | 连接存储单测 | 通过：audio-output / audio-input 读写保持 |
| 单元测试 | `meson test -C build` | 4/4 通过 |

待人工验收：远程播放声音从本机扬声器出声、开启麦克风后远程录音应用收到声音。

## 2027-01-02 · 里程碑 6：多显示器与键盘抓取

| 验收项 | 方法 | 结果 |
|---|---|---|
| 双虚拟显示器布局 | 探针 `RC_RDP_MULTI_TEST=1`（1280×720@0,0 主 + 1024×768@1280,0） | 通过：服务器接受布局，合成桌面 2304×768（DesktopResize 事件） |
| 单屏布局不受影响 | 常规探针 | 通过：1280×720 会话正常 |
| 分数缩放换算 | `rc-monitor-layout` 使用 `gdk_monitor_get_scale` 小数缩放，物理像素取整为偶数 | 待人工双屏验证 |
| 全屏多窗口 | 使用所有显示器 + 全屏时主窗口隐藏标题栏/标签栏，为主屏区域渲染，其余显示器各开一个全屏副窗口共享引擎 | 待人工双屏验证 |
| 键盘抓取 | 聚焦/按键时抑制系统快捷键；Ctrl+Alt 点按释放给本机；失焦自动释放并复位 | 待人工验证 |

说明：单测 4/4 通过，启动冒烟无告警。多屏的窗口布局与键鼠手感需真实双屏环境人工确认。
