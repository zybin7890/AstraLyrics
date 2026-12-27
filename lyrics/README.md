# Astra Lyrics

在一个原生窗口里翻歌单、控制 Spotify、看同步歌词。主页直接显示当前歌词。点底部的“正在播放与同步歌词”可以把歌词移到音乐库右侧，关闭侧栏后回到主页就能继续看。也可以切到整页歌词或带动态封面的沉浸视图。

## 第一次使用

- **本机播放**　点左上角菜单里的“打开 Spotify 客户端”，播放一首歌。Astra Lyrics 默认跟随本机媒体会话，读取歌名、艺人和进度。Windows 使用系统媒体传输控件，Linux 使用 MPRIS。找不到歌词时，点“搜索歌词”即可带入当前歌名和艺人，按回车再查询。
- **音乐库和远程设备**　点“连接 Spotify”，用“复制地址”取得回调地址，在 Spotify 开发者面板中为自己的应用登记该地址。填入同一应用的 Client ID，再点“在浏览器中连接”。连接后可以搜索歌曲、专辑和艺人，浏览歌单、收藏的专辑、点赞歌曲和最近播放，也能选择设备并控制播放。能用哪些操作取决于账户、授权范围和设备状态。
- **离线试用**　没有正在播放的曲目时，点主页或同步歌词栏的“播放静音示例”，即可看到原创示例《潮汐来信》的逐字高亮和滚动译文。按空格暂停或继续。也可以直接拖入本地歌词，按空格运行预览时间轴。按 Ctrl+3 回到主页，点“恢复同步”即可退出预览，重新跟随 Spotify。

主页显示歌词时，按 Ctrl+F 可查找原文、翻译和注音。用 Page Up、Page Down 或滚轮浏览，按回车回到当前行。长句超出可见区域时，主页与侧栏会跟随逐字时间滚动。只有行时间的长句按该句时长估算阅读位置。

音乐由 Spotify 客户端或已连接的设备播放。Astra Lyrics 不提供音频下载或本地音频解码。沉浸模式中的“Apple Music 歌词”是界面样式名称。

## 创建歌单和添加歌曲

连接 Spotify 后，在“歌单”页点“新建歌单”。默认仅你和受邀者可见，选择“公开”后，其他人可以通过链接查看。也可右键点歌曲，选择“添加到歌单”，筛选已加载的歌单或直接新建。在曲目列表中按 `Ctrl+Shift+P` 打开选择窗口，按 `Ctrl+Enter` 确认。

添加前会检查已有曲目，查到相同地址会跳过。若歌单已创建但曲目添加失败，点“重试添加”即可继续。

## 编辑自己的歌单

右键点击歌单，选择“编辑歌单”。也可以在歌单列表里选中歌单按 F2，或打开歌单后点标题旁的铅笔。可以[修改名称、简介和公开设置](https://developer.spotify.com/personal/documentation/web-api/reference/change-playlist-details)。公开后，任何持有链接的人都能查看。协作歌单只能设为私密。

要[调整曲目顺序](https://developer.spotify.com/personal/documentation/web-api/reference/reorder-or-replace-playlists-items)，选中曲目后按 Ctrl+Shift+M，或右键选择“移动曲目”。输入目标位置，也可直接选首位或末位。按 Alt+↑ 或 Alt+↓ 会预填相邻位置，仍需确认。筛选时显示的是整份歌单中的真实位置，含界面跳过的不可用条目。同一首歌出现多次时，只移动选中的那一项。

打开自己创建的非协作歌单，右键点击歌曲，选择“从歌单移除”，或在列表中选中歌曲按 Delete。核对歌名、歌单和位置后点“确认移除”，按 Esc 可取消。移除仅影响这份歌单，收藏不变。

Spotify 的[移除接口](https://developer.spotify.com/personal/documentation/web-api/reference/remove-items-playlist)使用歌曲地址。程序会逐页核对整份歌单，即使你只查看了筛选结果。如果同一地址出现多次，窗口会提示另一项的位置，请在 Spotify 中处理。含本地文件、无法识别的条目或读取不完整的歌单也会停止操作。请避免同时在其他设备编辑，Spotify 可能合并并发修改。

普通登录不申请歌单写入权限。确认创建、添加、编辑、移动或移除时，才按[公开或私密状态](https://developer.spotify.com/personal/documentation/web-api/concepts/playlists)请求相应权限。修改现有歌单时按修改前的状态授权。请在浏览器中使用同一个 Spotify 账户。写入授权仅在本次运行中保留，到期后需要再次授权。若歌单已在别处更新，或未收到 Spotify 的确认，请重新打开编辑窗口核对资料，或按 F5 刷新歌单。程序不会自动重发修改。

Spotify [个人版](https://developer.spotify.com/personal/documentation/web-api/concepts/access-tiers)供个人非商业项目使用。应用所有者需要 Premium，可在开发者面板中另加最多五位用户。[请求额度](https://developer.spotify.com/personal/documentation/web-api/concepts/rate-limits-personal)按开发者账户共享，遇到限流请按提示稍后再试。

## 可选的本机 Soloist

想让 Spotify 在本机运行而不打开完整播放器界面，可以使用 [Spotify Soloist](https://developer.spotify.com/personal/documentation/soloist)。此功能默认关闭，安装包不包含 Soloist。使用自己的官方程序和个人授权，Web API 的 Client ID 与 Soloist 密钥分开管理。

1. 在[官方下载页](https://developer.spotify.com/personal/documentation/soloist/reference/downloads-and-updates)选择对应平台的程序。按[配对指南](https://developer.spotify.com/personal/documentation/soloist/concepts/authentication)申请密钥并运行 `soloist setup-api-key` 保存。申请密钥的账户需要 Premium。密钥只输入到官方程序，Astra Lyrics 不读取密钥或登录会话文件。
2. 打开“连接 Spotify → 本机 Soloist”，选择可执行文件。已自行启动 Soloist 的用户请启用本机接口，例如 `soloist --device-name "Astra Lyrics" --ws 127.0.0.1:0`。使用默认数据目录时端口留空，使用固定端口或自定义数据目录时填入实际的本机端口。请将[接口](https://developer.spotify.com/personal/documentation/soloist/reference/websocket-api)仅绑定到回环地址。
3. 也可在端口留空时勾选按需启动，设置设备名并点“启用并连接”。应用会先尝试复用本机实例。首次配对时在 Spotify 的设备列表中选择此设备。再次打开应用会沿用已启用的配置。停用或退出应用只关闭由本应用启动的实例。

Soloist 是活动设备时，播放、跳转、音量、随机、循环和队列操作使用[本机命令](https://developer.spotify.com/personal/documentation/soloist/reference/soloist-ctl)。队列显示最多 50 个后续条目，只能加入歌曲。“全部播放”传入整张专辑或歌单，双击某首时直接点播该单曲。曲库搜索、歌单浏览和点赞仍需另行授权 Web API。切往其他设备后，应用继续通过系统媒体会话或 Web API 跟随。

## 浏览艺人和收藏的专辑

- 在“搜索”中选择“艺人”，输入名字并按回车。双击艺人或选中后按回车，按专辑、单曲和 EP、合辑或参与作品筛选[唱片](https://developer.spotify.com/personal/documentation/web-api/reference/get-an-artists-albums)。方向键在封面之间移动，Alt+← 回到原来的筛选和页码。
- 也可以点击歌曲下方的艺人名。多位艺人合作时，先选一位。播放栏只有艺人名时会转到艺人搜索，避免把同名艺人混在一起。右键菜单可以在 Spotify 中打开相应页面。
- 在艺人页或专辑搜索结果中选中封面，点“收藏专辑”。也可以打开专辑详情，或右键点击一首歌，直接收藏它所属的专辑。点“已收藏”即可移除。窄窗口中，加号表示收藏，对勾表示已收藏。只有 Spotify 确认成功后才会更新状态。
- 从音乐库或主菜单打开“收藏的专辑”，按 F5 刷新。[查看已收藏的专辑](https://developer.spotify.com/personal/documentation/web-api/reference/get-users-saved-albums)、[查询状态](https://developer.spotify.com/personal/documentation/web-api/reference/check-library-contains)、[添加](https://developer.spotify.com/personal/documentation/web-api/reference/save-library-items)和[移除](https://developer.spotify.com/personal/documentation/web-api/reference/remove-library-items)与歌曲点赞共用已有的 `user-library-read` 和 `user-library-modify` 权限。

## 在歌单内搜索

打开歌单，按 Ctrl+F，输入曲名、艺人或专辑。可以用空格组合多个关键词。按回车将焦点移到结果列表，按方向键选择曲目。双击或按回车播放，按 Esc 清除筛选并回到原位置。打开专辑或艺人后，按 Alt+← 可以回到刚才的检索结果。

检索词只在本机匹配。应用先显示已加载的结果，再按页读取 Spotify 允许访问的[歌单内容](https://developer.spotify.com/personal/documentation/web-api/reference/get-playlists-items)。读取中断时会保留现有结果，点“重试”可以继续。清除筛选会停止后续读取。若歌单有更新，可按 F5 重新读取。

## 搜索音乐和安排播放

- 按 Ctrl+K，输入歌曲、艺人、专辑或歌单名称，按回车搜索。“全部”会一起显示四类音乐结果。Spotify 返回[最佳匹配](https://developer.spotify.com/personal/documentation/web-api/reference/search)时，它会出现在最前面。
- 收到歌曲、专辑、歌单或艺人分享时，按 Ctrl+K 粘贴完整的 open.spotify.com 链接或 [Spotify URI](https://developer.spotify.com/personal/documentation/web-api/concepts/spotify-uris-ids)，回车查看。打开歌曲不会自动播放。点“播放”或在详情中再按一次回车即可播放，Ctrl+Enter 加入队列。链接的跟踪参数会被丢弃，短链接不会自动跳转。
- 按 Ctrl+K 后可直接按 Alt+1 至 Alt+6，依次选择全部、歌曲、艺人、专辑、歌词、歌单。切换时保留已输入的文字，按回车提交。Alt+5 只切换到歌词搜索，不会自动把草稿发给歌词源。
- 点击歌曲播放，点击歌曲下方的艺人名查看作品。点“查看全部”可进入相应分类和翻页。用 Ctrl+Tab 切换分类。小窗口会将分类收进搜索框旁的菜单。
- 点击输入框右侧的 ×，或按 Tab 选中它再按空格或回车清空。焦点会回到输入框，按 Ctrl+Z 可撤销清空。
- 按 Alt+6 可只搜歌单。选中歌单后按回车查看曲目，按 Ctrl+F 在歌单内查找。Spotify [未向应用提供曲目](https://developer.spotify.com/personal/documentation/web-api/reference/get-playlists-items)时，可点歌单标题旁的“在 Spotify 打开”。打开歌单不会自动播放。
- 在输入框按 ↓ 浏览结果，用方向键移动，回车打开，Shift+F10 查看更多操作。Alt+← 返回上一个列表时会保留原来的位置。按 F5 重新搜索。
- 选择“专辑”可按专辑名或艺人查找，也可以选中一首歌，点“查看专辑”。歌词搜索独立于 Spotify，选择“歌词”后按回车才会把搜索词交给所选歌词来源。
- 使用 Web API 控制播放时，进入歌单或专辑，点“全部播放”从头开始。双击其中一首会从所选位置开始，后续曲目由 Spotify 按当前的播放模式安排。
- 点底部的“播放队列”或按 Ctrl+J 查看接下来播放的歌曲和播客。选中歌曲后点“加入队列”，也可在列表里按 Ctrl+Enter。切歌时会更新可见的队列，按 F5 可以手动刷新。

这些操作使用个人授权。Spotify 对[个人应用](https://developer.spotify.com/blog/2026-12-08-updates-to-spotify-for-developers)设有用户数和[请求额度](https://developer.spotify.com/personal/documentation/web-api/concepts/rate-limits-personal)限制。[读取歌单](https://developer.spotify.com/personal/documentation/web-api/references/changes/december-2026)取决于可见性和授权。使用[播放控制](https://developer.spotify.com/personal/documentation/web-api/reference/start-a-users-playback)或[加入队列](https://developer.spotify.com/personal/documentation/web-api/reference/add-to-queue)需要 Premium 和活动设备。如果提示找不到设备，请先在 Spotify 客户端播放一首歌。

## 歌词来源与校时

本地匹配优先使用此前为当前曲目选定的文件，随后检查设置中的歌词目录、系统音乐目录下的 `Lyrics` 文件夹及音乐目录本身。文件名可以使用 `艺人 - 歌名.lrc`、`歌名 - 艺人.lrc` 或 `歌名.lrc`。同目录的 `歌名.tr.lrc` 和 `歌名.roma.lrc` 可补充翻译与注音，前缀需与主文件一致。

在“设置 → 连接与匹配”里，自动匹配和手动搜索各有独立的来源顺序。可选 QQ 音乐、网易云音乐与 LRCLIB，选“关闭”可以跳过某个来源。

- 自动联网匹配默认关闭。开启后，跟随的曲目没有本地歌词时，应用会向选中的来源发送歌名、艺人和时长，优先采用名称、艺人匹配且时长接近的同步歌词。
- 手动搜索支持 `歌名 / 艺人`，提交时才发送输入内容。双击结果即可先预览歌词，再决定是否应用。搜索服务可用性和内容覆盖取决于各提供方。
- 导入支持 LRC、增强 LRC、LYS、Lyricify Lines、明文 YRC 与 QRC、TTML、SRT、WebVTT 及 TXT。逐字、对唱、背景人声、翻译和注音依赖文件中提供的标记。纯文本支持浏览与编辑。
- 按 `[` 或 `]` 分别延后、提前 100 毫秒。调整会按曲目保存。导出可选增强或标准 LRC、LYS、SRT 与纯文本，带时间的导出会计入当前校正值。可在曲目管理里另存原文，也可选中歌词导出分享图片。

### 整首歌词偏早或偏晚

按 Ctrl+Shift+T 打开“校准歌词时间”。播放时默认选中下一句，暂停时选中当前句。也可以右键点击歌词，选“按这句校准时间”。

1. 用方向键或鼠标选一句容易听清开头的歌词。波形图标指示现在唱到的行。
2. 听到这句的开头时按空格，或点“对齐这句”。整首歌词会跟着调整，播放器继续原来的进度。暂停时也可以把一句歌词对齐到暂停的位置。
3. 需要时用两侧按钮微调，点“应用”按曲目保存。按 Esc 或点“取消”可恢复打开时的校正值。“归零”保留歌词文件自带的偏移。

单曲校正范围为前后 60 秒。如果每一句偏差不同，使用下面的编辑器逐行标记。

## 为歌词标时间

按 Ctrl+E 进入编辑器。可以直接输入每行一句的文本，也可以接着编辑已有 LRC。没有外部播放时，F6 可以启动或暂停无声计时。

- 按 Ctrl+Enter 标记整行，光标会跳到下一行。
- 从行首按 F8 逐字打点。最后一个字唱完再按一次 F8，记下结束时间并进入下一行。
- 按 F7 从当前行回放，打错点按 Ctrl+Z 撤销。编辑器显示当前时间校正的预览。
- 未标完的稿件可以另存原文。全部标完后应用，导出增强 LRC 可保留逐字时间。

## 常用操作

沉浸歌词播放时，底部工具栏会在空闲后淡出。把指针移向下方、按 Tab 或暂停即可恢复。工具栏显隐时歌词位置保持不变。长句会按窗口宽度换行，正在唱的字和相邻行会保留更多细节。

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+K | 搜索音乐或打开 Spotify 分享链接 |
| Ctrl+1 / Ctrl+2 | 整页歌词 / 沉浸歌词 |
| Ctrl+3 / Ctrl+4 | 主页 / 当前播放与歌词侧栏 |
| Ctrl+L / Ctrl+F | 搜索歌词来源 / 在当前歌单或歌词中查找 |
| F2 / Ctrl+Shift+M | 编辑歌单 / 移动选中的曲目 |
| Alt+↑ / Alt+↓ | 预填上移或下移一位，按 Ctrl+Enter 确认 |
| Ctrl+O / Ctrl+Shift+O | 为当前曲目导入歌词 / 单独预览文件 |
| Ctrl+E / Ctrl+S / Ctrl+Shift+S | 编辑 / 导出 / 分享歌词 |
| Ctrl+T | 切换翻译 |
| Ctrl+Shift+T | 按句校准歌词时间 |
| 空格 / 左右方向键 | 播放或暂停 / 前后跳转 5 秒 |
| F11 / Esc | 切换全屏 / 返回 |
| Alt+Shift+W / D / T | 分别切换桌面歌词、灵动词岛、任务栏歌词 |
| Ctrl+Shift+R | 重置窗口位置 |

点击歌词行可以跳转。滚轮浏览其他段落后会自动回到当前行。浮窗支持拖动、滚轮调整、锁定与鼠标穿透。可从主菜单或托盘解锁。任务栏歌词停靠在桌面工作区下缘，不修改系统任务栏。Windows 上可在设置里启用全局浮窗快捷键。窄窗口会将侧栏切换为整页歌词。

在桌面歌词、灵动词岛和任务栏歌词中，过长的逐字歌词会跟着正在唱的字移动。只有整行时间的长句和译文按该句时长平移，首尾稍作停留。暂停或跳转时，文字位置与播放进度保持一致。在设置中关闭“滚动与动态背景”可停用整行平移。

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
