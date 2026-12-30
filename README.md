# Astra Lyrics

打开主页就能跟随 Spotify 看逐字歌词。点一句跳到对应时间，也可以把歌词放在音乐库旁边、贴在桌面上或全屏阅读。

[下载安装包](https://github.com/zybin7890/AstraLyrics/releases/latest) · [使用手册与快捷键](lyrics/README.md) · [从源码构建](BUILDING.md)

![原创静音示例的沉浸歌词](docs/immersive.png)

## 第一次打开

- **先看效果**　点首页的“播放静音示例”，体验《潮汐来信》的静音时间轴。按 `Ctrl+2` 切换沉浸视图，按 `Ctrl+4` 让歌词回到侧栏。
- **跟随本机播放**　打开 Spotify 播放一首歌。Windows 11 使用系统媒体会话，Linux 使用 MPRIS。拖入本地 LRC 或按 `Ctrl+L` 搜索歌词。
- **连接音乐库**　在 [Spotify 开发者面板](https://developer.spotify.com/dashboard) 的应用中登记 `http://127.0.0.1:43821/callback`，点击“连接 Spotify”，输入自己的 Client ID，点“在浏览器中连接”后按提示授权。无需把 Client Secret 填入客户端。可用功能取决于 Spotify 账户、设备、应用访问权限与地区。
- **使用本机 Soloist**　想让 Spotify 在本机后台播放，可按[配对步骤](lyrics/README.md#可选的本机-soloist)选择自己的官方程序。此项默认关闭，安装包不包含 Soloist。

![播放控制、音乐库和歌词侧栏](docs/sidebar.png)

## 大窗口和小窗口

没有播放时可以直接拖入歌词文件。开始播放后，主页会显示当前歌词和译文。滚动浏览后，点“回到当前行”恢复跟随。窄窗口把导航收进顶部图标栏，长句会在换行后继续跟随。

<p><img src="docs/home.png" width="70%" alt="主页跟随当前歌词"> <img src="docs/home-narrow.png" width="25%" alt="390 像素宽的首页"></p>

## 沉浸视图的操作

按 Ctrl+2 进入沉浸视图。滚动歌词可预览前后文，单击歌词跳到对应时间。换行和逐字高亮会复用文字布局，封面与背景独立绘制。退出沉浸页后释放背景缓存。

## 播放、歌词与隐私

可以在同一个窗口搜索歌曲、浏览最近播放、点赞歌曲和歌单，浏览专辑，调整音量或切换 Connect 设备。按 `Ctrl+J` 看队列，选中一首歌后按 `Ctrl+Enter` 加入队列。音频由 Spotify 客户端、Soloist 或其他已连接设备播放。首次显示主窗口无需等待网络授权。

可从本地导入 LRC、增强 LRC、LYS、TTML、SRT、WebVTT 等格式。支持翻译、注音、逐字高亮、时间校正、桌面歌词与小型浮窗。编辑后可以导出文本或分享图。

自动联网匹配默认关闭。手动搜索或开启自动匹配后，会向设置里选中的歌词来源发送查询信息。连接 Spotify 后，系统凭据管理器可用于保存刷新令牌。最近播放和歌单摘要缓存最长 24 小时，可通过断开账户清除本地缓存。使用 Linux 时需要可用的 Secret Service 才能跨会话保存凭据。

Astra Lyrics 是独立客户端。Spotify 为 Spotify AB 的商标。软件包仅带原创静音示例，不包含音频或账号。

<p><img src="docs/queue.png" width="54%" alt="播放队列示例"> <img src="docs/soloist.png" width="42%" alt="本机 Soloist 配置"></p>

## 搜索歌曲、艺人、专辑和歌单

连接 Spotify 后按 `Ctrl+K`，输入名称，或粘贴 open.spotify.com 分享链接、Spotify URI 后按回车。打开分享内容不会自动播放。

在顶栏输入时可直接按 `Alt+6` 选歌单，或按 `Alt+5` 选歌词。文字和选区会保留，按回车后才发送查询。点输入框右侧的 × 可清空，按 `Ctrl+Z` 可以撤销。也可以先按 `Tab` 选中清除按钮，再按回车或空格。

点开歌单查看曲目。若 Spotify 未提供曲目列表，可在右上角点“在 Spotify 打开”，或按 `F5` 重试。按 `Ctrl+Tab` 轮换分类，`Alt+1` 至 `Alt+5` 依次打开全部、歌曲、艺人、专辑和歌词。

<p><img src="docs/search.png" width="70%" alt="在歌曲和歌单中搜索慢车"> <img src="docs/search-compact.png" width="25%" alt="窄窗口中的歌单搜索"></p>

搜索和唱片页截图中的名称、头像和封面均为[离线测试样本](lyrics/tests/library-art.md)。连接账号后，页面显示 Spotify 返回的内容。

## 整首歌词偏早或偏晚

按 Ctrl+Shift+T，或右键点歌词选“按这句校准时间”。选中一句，听到开头时按空格，整首歌词就会跟着对齐，播放进度保持不变。点“应用”保存，按 Esc 恢复。桌面歌词和小浮窗里的长句也会按播放进度平移。

![选择一句对齐到当前播放时间](docs/align.png)

## 自己给歌词打时间点

按 Ctrl+E，把每行歌词写在单独一行。跟随播放器按 Ctrl+Enter 标记整行，也可从行首按 F8 逐字标记，行尾再按一次结束。按 F7 回到本行，Ctrl+Z 撤销。断开播放器时，F6 可以启动或暂停静音计时。

<img src="docs/timing.png" width="640" alt="编辑器中的逐字时间和同步预览">

## 查看艺人和唱片

点击艺人名，或在搜索框中选择“Spotify 艺人”，即可浏览专辑、单曲和 EP。按 Alt+← 返回原来的筛选和页码。在左侧打开“收藏的专辑”，按 F5 刷新。

<p><img src="docs/artist.png" width="49%" alt="艺人唱片筛选"> <img src="docs/albums.png" width="49%" alt="收藏的专辑"></p>

## 创建歌单和添加歌曲

连接 Spotify 后，在“歌单”页点“新建歌单”。默认仅你和受邀者可见，选择“公开”后，其他人可以通过链接查看。也可右键点歌曲，选择“添加到歌单”，筛选已加载的歌单或直接新建。在曲目列表中按 `Ctrl+Shift+P` 打开选择窗口，按 `Ctrl+Enter` 确认。

普通登录不申请歌单写入权限。确认创建或添加时，按所选歌单的[公开或私密状态](https://developer.spotify.com/personal/documentation/web-api/concepts/playlists)请求相应权限。请在浏览器中使用同一个 Spotify 账户。写入令牌仅在本次运行中使用，到期后需要再次授权。添加前会检查已有曲目，查到相同地址会跳过。若歌单已创建但曲目添加失败，点“重试添加”即可继续。

<img src="docs/playlist-picker.png" width="342" alt="选择歌单"> <img src="docs/playlist-create.png" width="342" alt="新建私密歌单">

## 编辑自己的歌单

选中自己的歌单按 F2，可修改名称、简介和公开状态。选中一首歌，按 Ctrl+Shift+M 移到指定位置，或按 Alt+↑、Alt+↓ 预选相邻位置。确认前可查看原位置和目标位置。在筛选结果中移动时仍按完整歌单计数，同一首歌重复出现时只移动选中的一项。

在自己的非协作歌单里，选中歌曲按 `Delete` 或右键选“从歌单移除…”。核对曲名和原始位置后点“确认移除”，按 `Esc` 可取消。同一首歌在歌单中出现多次时，窗口会标出这首歌出现的两个位置，请在 Spotify 中选择要移除的那一项。操作期间请避免同时在其他设备上编辑该歌单。

<img src="docs/playlist-edit.png" width="310" alt="修改歌单信息"> <img src="docs/playlist-move.png" width="342" alt="把第 53 项移到首位">

## 在歌单中查找

打开长歌单后按 Ctrl+F，用曲名、艺人或专辑查找。多个关键词用空格隔开。按回车进入结果，按 Esc 清除并回到原来的位置。在专辑页可添加或移除收藏。

<p><img src="docs/filter.png" width="49%" alt="跨页查找歌曲"> <img src="docs/album-saved.png" width="49%" alt="从专辑页更新收藏"></p>

## 安装

Windows 11 x64 可选当前用户安装包或便携 ZIP。便携版请完整解压后再打开 `AstraLyrics.exe`。发行包未做代码签名，可按同一版本的 `SHA256SUMS.txt` 核对文件。

Debian 13 amd64 下载 DEB 后，在下载目录运行以下命令。

```sh
sudo apt install ./astralyrics_1.11.1_amd64.deb
```

## 许可

自有部分适用[自定义许可](LICENSE)，以 **AGPL-3.0-or-later** 为基础。**禁止商用，禁止用 Rust 改写或移植全部或部分内容。** 分发修改版须保留相同条款，分发二进制须按许可提供对应源码。通过网络提供修改版时，须向远程用户提供免费的对应源码下载。

Claude 相关限制参照 [MITNC-1.0 第 2 节](https://github.com/the-shop/mitnc/blob/main/versions/MITNC-1.0/LICENSE#L23-L79)。Anthropic、其关联方及为其利益运行的 Claude 等系统不获授权。独立用户在遵守其余条款、用途与 Anthropic 无关时可自选工具。Anthropic 不因此获得留存、训练或评测权。

组件清单见 [第三方声明](THIRD_PARTY.md)。第三方内容沿用各自许可。此前版本已经授予的权利不变。
