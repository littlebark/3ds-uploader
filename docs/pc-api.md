# 给 PC 端开发者的接口约定（3DS Uploader）

3DS 自制软件会把 SD 卡上选中的文件 **原样作为 HTTP 请求体** POST 出来。服务端只要读请求体并落盘即可，不需要解析表单。

## 约定的接口

- 方法：`POST`
- 建议路径：`/upload`
- 监听：`0.0.0.0`（3DS 通过局域网访问电脑的 IP）
- 协议：建议 `http://`（3DS 端目前不做 HTTPS 证书校验，用明文最稳）
- 需要回传给我方的信息：`http://<电脑局域网IP>:<端口>/upload`

## 请求格式（3DS 端实际发出的）

```
POST /upload HTTP/1.1
Host: 192.168.x.x:8000
Content-Type: text/plain; charset=utf-8
User-Agent: 3ds-uploader/1.0
X-File-Name: play_events.log
Content-Length: 1326796
Connection: close

<文件原始字节，不转义、不编码、无双引号>
```

- 请求体 = 文件原始字节（样本 `play_events.log` 为 UTF-8 文本，1,326,796 字节）
- `X-File-Name` 是原始文件名（`Content-Disposition` 风格的文件名头不带路径，仅文件名），服务端可用它命名保存，缺失时可自己起名
- `Content-Length` 总是有值，不需要处理 chunked
- 请求带 `Connection: close`，服务端回完响应直接断开即可

## 响应

- 任意 `2xx` 视为成功（3DS 上显示 `OK: Sent N bytes - HTTP 200`）
- 非 `2xx` 视为失败并显示状态码
- 响应体内容不解析，但 **必须把响应体发完再断开**（客户端会读干净，避免卡在关闭连接上）；建议直接回短 JSON，如 `{"ok":true,"file":"play_events.log","bytes":1326796}`
- 客户端等待响应超时 30 秒

## 可选：兼容 multipart（只用于浏览器 / curl 调试）

3DS 本身不发 multipart。若服务端想同时兼容 `curl -F "file=@play_events.log" http://ip:port/upload`，在 `Content-Type: multipart/form-data` 时取 `file` 字段即可。两种格式都支持的参考实现见 `tools/receiver.py`。

## 自测用的 curl

```sh
# 1) 模拟 3DS 的原始体（text/plain）
curl -X POST "http://127.0.0.1:8000/upload" \
  -H "Content-Type: text/plain; charset=utf-8" \
  -H "X-File-Name: play_events.log" \
  --data-binary @play_events.log

# 2) multipart 调试方式
curl -F "file=@play_events.log" "http://127.0.0.1:8000/upload"
```

## 已知限制

- 单文件上限 24 MB（整文件进内存，一次发完）
- 只发 `text/plain` 原始体，不会带其他字段（如用户、时间戳）；需要附加信息请让服务端按文件名/IP 自行处理
