# WebUI 源码

实际编译进固件的 WebUI 在：

- `components/tm_web/www/index.html`
- `components/tm_web/www/app.css`
- `components/tm_web/www/app.js`

CMake 通过 `EMBED_FILES` 把这三个文件嵌入固件，`tm_web.c` 以 `_binary_*_start/end` 符号提供静态资源。

本目录保留给后续“独立 Web 构建/截图/文档”使用，不是第二份源码，避免两份文件不同步。

本地预览：

```bash
python tools/web_preview.py --port 8765
# http://127.0.0.1:8765/
```

预览服务器提供内存 mock API，并加载上面的三个文件。
