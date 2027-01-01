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

## 2027-01-02 · 里程碑 7：远程中文输入

| 验收项 | 方法 | 结果 |
|---|---|---|
| 默认远程输入法 | 不创建本地 IMContext，按键原样转发 | 已实现，待人工验收（远程 Windows 中文输入法打字） |
| 本机输入法注入 | `GtkIMMulticontext` + `commit` → `freerdp_input_send_unicode_keyboard_event` | 已实现，构建与模板测试通过，待人工在 Notepad/资源管理器/浏览器/终端验收 |
| 选项持久化 | connections.ini `input-mode=local/remote` | 单测覆盖字段读写 |

待人工验收步骤：勾选“使用本机输入法（注入文本）”（或在会话工具栏切换），远程切英文键盘，
用 ibus-rime 在 Notepad 等程序输入中文；记录不兼容程序并改用本机复制 + 远程 Ctrl+V。

## 待人工验收清单（v1.0 安装前）

1. 从构建目录运行：`GSETTINGS_SCHEMA_DIR="$PWD/build/data" RC_LOCALEDIR="$PWD/build/po" ./build/src/refined-connections`
2. 新建连接（真实 Windows 主机），勾选记住密码，连接并确认证书、输入密码、看到桌面、键鼠可用。
3. 窗口拖动到奇数宽度静置，不出现画面反复调整/闪烁；全屏、退出全屏正常。
4. 剪贴板：双向文本（含中文）；双向文件（含中文文件名）；远程资源管理器访问 `\\tsclient\share`。
5. 声音：远程播放有声；勾选共享麦克风后远程录音应用可用。
6. 多显示器：勾选“使用所有显示器”后全屏，两台显示器各显示对应远程屏幕区域；键鼠在两个窗口均可用；Ctrl+Alt 点按可把 Alt+Tab 交还本机。
7. 中文输入：默认远程输入法可打中文；切换本机注入后 ibus-rime 可打中文，记录不兼容程序。
8. 编辑/删除连接、重启应用后列表与密码仍在；多标签同时连两台会话。

## 2027-01-02 · 里程碑 8：收尾检查

| 项 | 方法 | 结果 |
|---|---|---|
| ASan/UBSan 单元测试 | `meson setup build-asan -Db_sanitize=address,undefined` 后跑 `meson test` | 4/4 通过，日志无 AddressSanitizer/UBSan 报错 |
| 安装脚本 | `DESTDIR=/tmp/rc-stage meson install -C build` | 通过：可执行文件、.desktop、zh_CN.mo、gschema.xml、SVG 图标均正确落位；`desktop-file-validate` 通过；`gnome.post_install` 已配置（glib-compile-schemas/图标缓存/desktop 数据库，安装时将自动执行） |
| 仓库卫生 | `git grep` 检查真实主机名/指纹/账号 | 无命中 |
| 安装到 ~/.local | 等待人工验收通过后执行 `meson configure build --prefix "$HOME/.local" && meson install -C build` | 未执行（按约定 v1 人工验收后再装） |

## 2027-01-02 · 修复：新建连接按钮无反应

根因：GtkWidgetClass 动作以纯名 `new-connection` 注册（GTK4 不会自动加 `win.` 前缀），
而界面按钮的 `action-name` 写成了 `win.new-connection`，动作查找失败导致点击静默无效。
修复：`data/ui/rc-window.ui` 两处按钮改为 `action-name="new-connection"`；`tests/test-ui`
新增回归断言（激活 `new-connection` 必须返回 TRUE）。验证：模板测试 4/4 通过；
测试程序点击按钮后窗口树中出现 `RcConnectDialog`。

## 2027-01-02 · 功能：从 gnome-connections 导入连接

- 首次启动（本应用连接列表为空且未导入过）自动读取 `~/.config/connections.db` 中的
  RDP 条目：解析 `uri`/`host` 的用户名、主机、端口与 `display-name`，写入本应用
  `connections.ini`（沿用原 UUID 作为连接 id）。
- 已保存的密码按相同 UUID 从 `org.gnome.Connections` keyring 条目迁移到本应用
  `io.github.truebigsand.RefinedConnections.Password` schema（原条目保留）；
  用户名/域缺失时一并补齐。
- 主菜单新增“从 gnome-connections 导入”，可随时手动再导入（按 id/主机+端口去重）。
- 验证（临时 XDG_CONFIG_HOME + 内存 GSettings，不改动真实用户数据）：首次运行
  `imported=2 credentials=2`；再次运行 `imported=0`；生成的 connections.ini 字段正确。

## 2027-01-02 · 性能修复：渲染慢/卡死

复现（真实窗口 + 真实主机，1200×764 → 最大化 3706×2088，Tailscale 中继）：
- 原实现未启用 RDPGFX（FreeRDP 默认 SupportGraphicsPipeline=false），走旧 GDI
  位图路径：持续 27–33 帧/秒整屏刷新，CPU 3.6s+，界面卡顿，输入无法测试。
- 启用 RDPGFX（Progressive/RFX/H.264 + QoE 回执）后，但 FreeRDP 多线程解码池
  在整屏重绘时拉起约 20 个线程，单次最大化突发 CPU 4.4s。
- 对比测试：`THREADING_FLAGS_DISABLE_THREADS` 单线程解码 + GFX：同场景 CPU 总计
  ~1.8s 后保持平稳；关 H.264 或关 Progressive 影响较小；回退 GDI 明显更差。
- 帧捕获由每帧两次全屏拷贝改为仅拷贝 GDI 脏矩形到累积缓冲。
最终验证：最大化重绘 CPU 增量约 1 个核·秒（原为 3.5+），突发后归零；帧内容正确；
meson test 4/4 通过。可调环境变量：RC_RDP_NO_GFX=1、RC_RDP_GFX_H264=0、
RC_RDP_GFX_PROGRESSIVE=0、RC_RDP_ENABLE_THREADS=1（诊断用）。

## 2027-01-02 · 修复：鼠标点击无效

根因：鼠标按键事件额外带了 `PTR_FLAGS_MOVE`（0x0800）标志，Windows 服务器会忽略
这种同时带 MOVE 的按键切换，导致点击/拖动无效（鼠标移动与键盘正常）。修复为按键
事件只带 `PTR_FLAGS_DOWN | PTR_FLAGS_BUTTONn`（与 FreeRDP 官方 Wayland 客户端一致），
位置由移动事件维护。验证：探针向真实主机发送移动+点击（开始按钮/桌面图标），
开始菜单成功弹出、图标悬停/选中正常；meson test 4/4 通过。

## 2027-01-02 · 修复：全屏图标不变、键盘错位、严重内存泄漏

- 全屏图标：工具栏全屏按钮随窗口 fullscreened 状态在 view-fullscreen-symbolic /
  view-restore-symbolic 间切换，提示文字“全屏/退出全屏”。
- 键盘错位：此前点击工具栏按钮会抢走键盘焦点（全屏后按键落到按钮/标签栏而不是会话
  视图，空格/回车甚至误触按钮）。工具栏按钮设 focus-on-click=FALSE，连接完成、切换
  全屏后主动把焦点还给会话视图。自动验证：进入/退出全屏后焦点均为 RcSessionView。
- 内存泄漏：`gdk_memory_texture_new` 的 bytes 参数是 transfer-none，传入时多余的
  `g_bytes_ref` 导致每帧泄漏一整帧缓冲（2400×1528 ≈15MB/帧）。移除多余引用后，
  连续 40 帧压力测试 RSS 稳定在 ~506MB 不再增长（修复前 38 帧涨到 977MB）。

## 2027-01-02 · 修复：键盘输入错位/无响应

根因：GTK4 在 Wayland 下 `gdk_key_event_get_keycode()` 返回的同样是 X11 风格键码
（evdev + 8，源码 gdkseat-wayland.c `deliver_key_event(..., key + 8, ...)`），此前只在
X11 后端减 8，Wayland 下把 evdev+8 直接查扫描码表，导致所有键错位，部分键超出表项
被忽略（表现为先错位后无响应），Ctrl/Alt 释放组合键检测也因此失效。
修复：新增 `rc_rdp_scancode_from_gdk_keycode()` 统一减 8 后查表并接入视图；补充单测
（A/Q/Space/RightCtrl/Delete 等）。meson test 4/4 通过。

## 2027-01-02 · 功能：按连接的缩放配置（省流量）

- 连接新增 `scale-mode`（follow/fixed）与 `fixed-resolution`（WxH）配置，存储读写与单测覆盖。
- 连接对话框“显示 → 缩放”下拉：跟随窗口（默认）或缩放显示 · 1280×720（省流量）/
  1600×900 / 1920×1080 / 2560×1440。
- 固定分辨率模式：引擎以所选分辨率建立会话且不再发送 SendMonitorLayout；视图等比居中
  缩放（留黑边），鼠标/滚轮坐标按实际显示区域映射；与“使用所有显示器”互斥（固定模式下
  不启用多屏副窗口）。
- 实测：固定 1280×720、窗口 1200×764，远端保持 1280×720（无 MonitorLayout 发送），
  离屏渲染视图正确等比显示；meson test 4/4 通过。

## 2027-01-02 · 调整：显示缩放改为类似 DPI 缩放；会话菜单/关闭行为

- 缩放配置改为每连接 scale-percent（0=自动，或 100/125/150/175/200/250/300）：
  自动模式不变（窗口物理像素 + 显示器分数缩放，清晰）；自定义百分比按“类似 DPI
  缩放”换算：远端分辨率 = 物理像素 × 100 / 百分比、远端 DPI 100%，本机放大显示；
  百分比越大远端像素越少（省流量）但界面越大、画面略软。替换此前的固定分辨率方案。
- 会话中标题栏菜单按钮变为当前选中连接的“连接设置”（直接打开该连接的编辑对话框，
  多标签时跟随当前标签）；回到首页列表时恢复“从 gnome-connections 导入”。
- 关闭最后一个会话标签时：若主窗口处于全屏则先退出全屏，并回到连接列表首页（无连接
  时回到空状态页），不再停留在全屏会话界面。
- 验证：200% 显示器 + 1200×764 窗口选 200% → 远端 1200×764@100%（自动模式为
  2400×1528@200%，像素量 1/4）；连接存储单测含 scale-percent 往返；meson test 4/4。

## 2027-01-02 · 修复：关闭会话直接退出（不回首页）

根因：`AdwTabView::page-detached` 信号签名为 `(tab_view, page, position: gint)`，
此前回调少写了一个 `position` 参数，把 `position`（单标签时为 0）当成 `user_data`，
导致拿到 NULL、访问崩溃退出。修正回调签名后：关闭最后一个会话标签（包括全屏状态下）
会退出全屏并回到连接列表首页；标题栏菜单在会话中为“连接设置”、回到首页恢复为
“从 gnome-connections 导入”。自动验证通过：window_visible=1、session_view=no、
visible_stack_page=list、fullscreen=0；菜单文案随状态切换；meson test 4/4。

## 2027-01-02 · 修复：缩放配置未保存

根因：`rc_connect_dialog_scaling_index()` 仍按旧 5 项下拉判断 `selected <= 4`，
新下拉 8 项（自动/100/125/150/175/200/250/300）中 200%/250%/300%（索引 5–7）
被归零为“自动”，保存后即丢失。改为与选项数组长度一致的边界判断并统一常量表；
新增覆盖全部 8 档的对话框回读单测与 scale-percent=250 的存储往返单测。
验证：meson test 4/4 通过。
