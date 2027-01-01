# 3DS Uploader

一个 3DS 自制软件（homebrew，`.3dsx`）：**在 3DS 上浏览 SD 卡、选中一个文件，把文件内容原样 POST 到你电脑上的 HTTP 接口**。

不是 Luma 插件，不需要进游戏；从 Homebrew Launcher 启动，独立运行。原本是为了把 SD 卡根目录的 `play_events.log` 方便地传到电脑上的游戏记录服务，接口和路径都可以在机器上改。

- 真机状态：已在 3DS 上装机运行通过
- 体积：`.3dsx` 约 183 KB，无额外依赖文件
- 预编译产物：见本仓库 `dist/3ds-uploader.3dsx` 与 `dist/3ds-uploader.smdh`

## 功能

- **上屏**：当前接口地址、当前目录、选中项与大小、上传状态/结果（含 HTTP 状态码）；批量上传时显示 `3/8 文件名`
- **下屏**：文件/目录列表（文件夹置顶，十字键或触摸选择），底部触摸按钮 `Set URL (X)` / `Upload (A)`
- **单文件上传（A）**：选中任意文件按 `A`，原样 POST 到主接口（`.../upload`），发给 PC 端当普通文本/文件处理
- **批量传图（R）**：进入目录后按 `R`，把当前文件夹里所有 `.bmp` 按文件名顺序逐张 POST 到图片接口；图片接口地址由主接口自动推出（`.../upload` → `.../uploadPic`），改主接口时不用改两处
- **删除图片（L）**：按 `L` 弹出确认框，`A` 确认删除当前文件夹所有 `.bmp`，`B` 取消；只删 `.bmp`，不碰其他文件
- **接口地址**：编译时给默认值，运行时按 `X` 用软键盘修改，保存到 `sdmc:/3ds/uploader/config.txt`，重启不丢
- **按键**：`A` 进入目录 / 上传文件，`B` 上级目录/取消，`X` 改地址，`Y` 刷新列表，`R` 上传本目录所有 BMP，`L` 删除本目录所有 BMP，`↑↓` 移动，`START` 退出

## 安装与使用

1. 把 `dist/3ds-uploader.3dsx`（连同 `3ds-uploader.smdh`）拷到 SD 卡 `sdmc:/3ds/3ds-uploader/`
2. 3DS 与电脑连同一个 Wi-Fi；电脑上启动接收端，例如仓库自带的参考实现：
   ```sh
   python tools/receiver.py --port 8000
   ```
   （或你已有的接口；协议见 `docs/pc-api.md`）
3. 照常进入 Homebrew Launcher（需要已破解的环境，与 Luma 插件无关），选中 **3DS Uploader** 按 `A`
4. 列表从 SD 卡根目录开始。如果界面上的地址不是你电脑的地址，按 `X` 改（形如 `http://192.168.x.x:8000/upload`）
5. 选中文件按 `A` 上传；结果显示在上屏（`OK: Sent N bytes - HTTP 200` 或失败原因）
6. 传 Luma 截图：进入 `luma/screenshots/` 按 `R`，当前目录所有 `.bmp` 逐张传到 `.../uploadPic`；传完想清空按 `L`（有确认框）
7. 电脑端防火墙记得放行对应端口；电脑 IP 用 `ipconfig` 看

> 用 FTP 传文件也行：3DS 上开 ftpd（如 `192.168.5.17:5000`），`curl -T dist/3ds-uploader.3dsx ftp://<3ds-ip>:5000/3ds/3ds-uploader/3ds-uploader.3dsx`。
> 或者用 `3dslink`：3DS 在 Homebrew Launcher 主菜单按 `Y` 进入 netloader，电脑执行 `3dslink -a <3ds-ip> 3ds-uploader.3dsx`，传完直接运行。

## 发送的请求（直传原始文本，不是 multipart）

```
POST <endpoint>
Content-Type: text/plain; charset=utf-8
User-Agent: 3ds-uploader/1.0
X-File-Name: play_events.log
Content-Length: <文件字节数>
Connection: close

<文件原始字节，不转义、不编码>
```

- 请求体就是文件本身；`X-File-Name` 只带文件名（不带路径），服务端可用来命名保存
- 任意 `2xx` 视为成功，非 `2xx` 会在 3DS 上显示状态码
- `docs/pc-api.md` 是给 PC 端开发者的完整接口约定（含 curl 自测示例）
- `docs/pic-api.md` 是 Luma 截图（BMP）上传的接口约定（`POST /api/nintendo/3ds/uploadPic`，逐张发、按文件名配对）
- `tools/receiver.py` 是参考接收端：同时兼容原始体和 `multipart/form-data` 的 `file` 字段（方便 `curl -F` / 浏览器调试）

## 构建

需要 devkitPro 的 3DS 工具链：`devkitARM` + `libctru` + `citro2d` + `citro3d` + `3dstools`（`3dsxtool`/`smdhtool`），另需 `make`。

```bat
:: Windows，假设 devkitPro 装在 C:\devkitPro
cd 3ds-uploader
build.cmd
:: 或者指定默认接口地址后编译：
build.cmd APP_DEFAULT_ENDPOINT=http://192.168.1.20:8000/upload
```

```sh
# Linux / macOS / MSYS2，已配置 DEVKITPRO 与 DEVKITARM
make APP_DEFAULT_ENDPOINT=http://192.168.1.20:8000/upload
```

- 产出：`3ds-uploader.3dsx`、`3ds-uploader.smdh`
- **默认接口地址**在 `Makefile` 的 `APP_DEFAULT_ENDPOINT ?=` 和 `include/config.h` 两处（Makefile 的 `-D` 会覆盖头文件里的值，改的时候两处一起改）。当前写死的默认值是 `http://192.168.5.42:5178/api/nintendo/3ds/upload`
- 如果 SD 卡上已有 `sdmc:/3ds/uploader/config.txt`，其中保存的地址优先于编译默认值

源码结构：

```
Makefile / build.cmd     构建入口
include/config.h         默认地址、配置文件路径
include/upload.h
source/main.c            citro2d 双屏界面、文件列表与按键
source/upload.c          httpc 原始体 POST
source/config.c          地址读写 sdmc:/3ds/uploader/config.txt
tools/receiver.py        参考接收端（raw + multipart）
docs/pc-api.md           给 PC 端的接口约定
dist/                    预编译 .3dsx / .smdh
```

## 已知限制

- 整个文件先读进内存再发，单文件上限 24 MB
- `R` 批量传图只扫当前文件夹（不含子目录）里的 `.bmp`；逐张顺序发、每张一个请求，中途失败不会自动重试，失败文件名会显示在上屏
- `L` 只删当前文件夹里的 `.bmp`，不含子目录；不可恢复
- 不支持 HTTPS 证书校验，建议直接用 `http://`（如必须 https，需要加 `httpcSetSSLOpt(SSLCOPT_DisableVerify)` 或下载根证书）
- `httpcAddPostDataRaw` 是阻塞调用，上传期间只能显示动画，拿不到逐字节进度
- 只发原始请求体，不附加用户、时间戳等字段；需要的话由服务端按文件名 / 来源 IP 处理

## License

MIT，见 `LICENSE`。
