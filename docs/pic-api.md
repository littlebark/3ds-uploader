# 给 PC 端的接口约定：3DS 截图上传（BMP）

3DS 自制软件把 `sdmc:/luma/screenshots/` 下的 Luma 截图**逐张** POST 到该接口。请求体是 BMP 文件原始字节，不拼 multipart、不做 Base64。服务端只要读请求体并按文件名落盘/转格式即可。

## 接口

- 方法 + 路径：`POST /api/nintendo/3ds/uploadPic`
- 监听：`0.0.0.0`（3DS 通过局域网访问电脑 IP）
- 协议：`http://`（3DS 端不做 HTTPS 证书校验）
- 与现有的 `POST /api/nintendo/3ds/upload`（文本/任意文件）**并存**，互不影响

## 请求格式（3DS 端实际发出的）

```http
POST /api/nintendo/3ds/uploadPic HTTP/1.1
Host: 192.168.5.42:5178
Content-Type: image/bmp
User-Agent: 3ds-uploader/1.1
X-File-Name: 2026-12-31_23-23-53.342_top.bmp
Content-Length: 288064
Connection: close

<BMP 文件原始字节>
```

- **一次请求 = 一个文件**（上屏一张或下屏一张）。「批量上传」就是连续发 N 个这样的请求，**没有批量接口、不需要 multipart**
- `X-File-Name`：SD 卡上的原始文件名，不含路径、不做 URL 编码（截图文件名约定见下）
- `Content-Type` 固定 `image/bmp`；文件确为 24 位未压缩 BMP
- `Content-Length` 总是有值，不需要处理 chunked
- `Connection: close`，服务端回完响应直接断开

## 文件名约定与配对

Luma 每按一次截图键，会在 `sdmc:/luma/screenshots/` 生成**一对**文件，同一毫秒时间戳，仅后缀 `_top` / `_bot` 不同：

```
2026-12-31_23-23-53.342_top.bmp   ← 上屏 400×240，288,064 字节（含 64 字节头）
2026-12-31_23-23-53.342_bot.bmp   ← 下屏 320×240，230,464 字节（含 64 字节头）
```

- 时间戳格式：`YYYY-MM-DD_HH-MM-SS.mmm`，取 3DS 本地时钟
- 服务端如需把双屏合成一次“截图记录”，用**去掉 `_top`/`_bot` 和 `.bmp` 后的字符串**作为一组的主键（例：`2026-12-31_23-23-53.342`）
- 文件里**没有任何游戏名/标题 ID 等元数据**，文件名之外没有可读信息；时间戳就是唯一的来源信息
- 顺序约定：客户端同一组先发 `_top`、再发 `_bot`，整体按文件名升序发；服务端**不要依赖顺序**，按主键配对即可

## 响应

- 任意 `2xx` 视为成功；非 `2xx` 视为失败，3DS 上会显示状态码并允许重试
- 响应体不解析，但**请把响应体发完再断开**（客户端会读干净，避免卡在关闭连接上）；建议回短 JSON：

```json
{"ok":true,"name":"2026-12-31_23-23-53.342_top.bmp","bytes":288064}
```

- 客户端等待响应的超时是 30 秒
- 重复上传同名文件：建议幂等（存在则覆盖或直接返回 200 跳过），客户端重传整目录时不要存出副本
- 服务端想转成 PNG/JPEG 可以直接转（BMP 是无损像素，转 PNG 无损、转 JPEG 有损但无感）；**转换由服务端做**，客户端永远传 BMP

## 3DS 端行为（供参考）

- **一次一张**为基本能力（凭 `X-File-Name` 命名）；`R` 键批量上传 = 在同一契约下按文件名升序连续发多个请求，服务端**无需为批量做任何额外处理**
- `uploadPic` 地址由主接口 `upload` 自动推出（把末尾 `upload` 换成 `uploadPic`），3DS 端只需配置一个主接口地址
- 单文件大小：当前截图 230–288 KB；服务端可按单请求上限 4 MB 做保护（3DS 侧上限 24 MB，但截图不会到）
- 只上传 `.bmp`；`sdmc:/luma/screenshots/` 之外的目录（如 `DCIM/` 旧相册）不在此接口范围

## curl 自测

```sh
# 直接拿 Luma 截图的原始命名测
curl -X POST "http://127.0.0.1:5178/api/nintendo/3ds/uploadPic" \
  -H "Content-Type: image/bmp" \
  -H "X-File-Name: 2026-12-31_23-23-53.342_top.bmp" \
  --data-binary @2026-12-31_23-23-53.342_top.bmp

# 批量 = 循环逐张，和 3DS 行为一致
for f in 2026-12-31_*.bmp; do
  curl -X POST "http://127.0.0.1:5178/api/nintendo/3ds/uploadPic" \
    -H "Content-Type: image/bmp" \
    -H "X-File-Name: $f" \
    --data-binary @"$f"
done
```

## 给 PC 端的一句话总结

> 路径 `POST /api/nintendo/3ds/uploadPic`，每张 BMP 一个请求；读原始请求体，用 `X-File-Name` 存盘（`<时间>_top.bmp` / `<时间>_bot.bmp`，去掉 `_top/_bot` 即一组）；回任意 2xx 即可。别的字段都不用管。
