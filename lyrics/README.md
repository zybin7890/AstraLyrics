# Astra Lyrics

在一个原生窗口里翻歌单、控制 Spotify、看同步歌词。点底部的“正在播放与同步歌词”可以把歌词放在音乐库旁边。喜欢专注阅读时，切到整页歌词或带动态封面的沉浸视图。

## 第一次使用

- **本机播放**　打开 Spotify 播放一首歌。Astra Lyrics 默认跟随本机媒体会话，读取歌名、艺人和进度。Windows 使用系统媒体传输控件，Linux 使用 MPRIS。
- **音乐库和远程设备**　点“连接 Spotify”，填入你自己的 Spotify 应用 Client ID，按窗口提示登记回调地址并在浏览器授权。连接后可以搜索曲目、查看最近播放、歌单和点赞歌曲，选择设备并控制播放。能用哪些操作取决于账户、授权范围和设备状态。
- **离线试用**　首页的“预览歌词”会打开原创静音示例《潮汐来信》。也可以直接拖入本地歌词，按空格运行预览时间轴。

音乐由 Spotify 客户端或已连接的设备播放。Astra Lyrics 不提供音频下载或本地音频解码。沉浸模式中的“Apple Music 歌词”是界面样式名称。

## 歌词来源与校时

本地匹配优先使用此前为当前曲目选定的文件，随后检查设置中的歌词目录、系统音乐目录下的 `Lyrics` 文件夹及音乐目录本身。文件名可以使用 `艺人 - 歌名.lrc`、`歌名 - 艺人.lrc` 或 `歌名.lrc`。同目录的 `歌名.tr.lrc` 和 `歌名.roma.lrc` 可补充翻译与注音，前缀需与主文件一致。

在“设置 → 连接与匹配”里，自动匹配和手动搜索各有独立的来源顺序。可选 QQ 音乐、网易云音乐与 LRCLIB，选“关闭”可以跳过某个来源。

- 自动联网匹配默认关闭。开启后，跟随的曲目没有本地歌词时，应用会向选中的来源发送歌名、艺人和时长，优先采用名称、艺人匹配且时长接近的同步歌词。
- 手动搜索支持 `歌名 / 艺人`，提交时才发送输入内容。双击结果即可先预览歌词，再决定是否应用。搜索服务可用性和内容覆盖取决于各提供方。
- 导入支持 LRC、增强 LRC、LYS、Lyricify Lines、明文 YRC 与 QRC、TTML、SRT、WebVTT 及 TXT。逐字、对唱、背景人声、翻译和注音依赖文件中提供的标记。纯文本支持浏览与编辑。
- 按 `[` 或 `]` 分别延后、提前 100 毫秒。调整会按曲目保存。导出可选增强或标准 LRC、LYS、SRT 与纯文本，带时间的导出会计入当前校正值。可在曲目管理里另存原文，也可选中歌词导出分享图片。

## 常用操作

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+K | 搜索 Spotify |
| Ctrl+1 / Ctrl+2 | 整页歌词 / 沉浸歌词 |
| Ctrl+3 / Ctrl+4 | 主页 / 当前播放与歌词侧栏 |
| Ctrl+L / Ctrl+F | 搜索歌词来源 / 在当前歌词中查找 |
| Ctrl+O / Ctrl+Shift+O | 为当前曲目导入歌词 / 单独预览文件 |
| Ctrl+E / Ctrl+S / Ctrl+Shift+S | 编辑 / 导出 / 分享歌词 |
| Ctrl+T | 切换翻译 |
| 空格 / 左右方向键 | 播放或暂停 / 前后跳转 5 秒 |
| F11 / Esc | 切换全屏 / 返回 |
| Alt+Shift+W / D / T | 分别切换桌面歌词、灵动词岛、任务栏歌词 |
| Ctrl+Shift+R | 重置窗口位置 |

点击歌词行可以跳转。滚轮浏览其他段落后会自动回到当前行。浮窗支持拖动、滚轮调整、锁定与鼠标穿透。可从主菜单或托盘解锁。任务栏歌词停靠在桌面工作区下缘，不修改系统任务栏。Windows 上可在设置里启用全局浮窗快捷键。窄窗口会将侧栏切换为整页歌词。

## 命令行

```text
AstraLyrics --demo
AstraLyrics --follow --desktop
AstraLyrics --island
AstraLyrics --dock
AstraLyrics "海岸.lrc" "海岸.tr.lrc" "海岸.roma.lrc"
```

## 构建与验证

从包含 `lyrics/` 和 `media/` 的项目根目录运行。需要 CMake、Ninja、支持 C23 与 C++26 的工具链以及 Qt 6 开发文件。Qt 未加入 CMake 搜索路径时，配置阶段通过 `-DCMAKE_PREFIX_PATH` 指向本机 Qt。

```sh
cmake -S . -B build -G Ninja -DASTRA_APPS=lyrics -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --target AstraLyrics AstraLyricDocumentTest AstraLyricInteractionTest
ctest --test-dir build --output-on-failure -R "AstraLyrics[.]"
```

交互测试使用临时设置、原创示例和模拟媒体事件。设置环境变量 `ASTRA_LYRICS_BENCHMARK=1` 后会延长滚动采样。可用 `ASTRA_LYRICS_CAPTURE` 指定截图与计时结果目录。绘制间隔由歌词窗口的 Qt 绘制事件统计。完整进程启动和真实账户授权需分别验证。

## 参考与素材

交互参考 [Lyricify 4](https://lyricify.app/zh-cn/lyricify-4/) 和 [Lyricify 歌词格式说明](https://github.com/Lyricify/Lyricify-Docs/blob/main/src/content/docs/lyrics/guide.md)。示例封面与图标来源见[素材说明](art/README.md)和 [Lucide 授权](art/Lucide.txt)。Astra Lyrics 是独立项目，与 Spotify、Apple Music 和 Lyricify 无隶属关系。
