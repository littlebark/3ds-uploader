#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <3ds.h>

#include "upload.h"

/* Shared memory handed to the http:C service (must be 0x1000 aligned). */
#define HTTP_SHAREDMEM_SIZE (4 * 1024 * 1024)
/* Safety cap: the whole file is buffered in memory before sending. */
#define MAX_FILE_SIZE (24 * 1024 * 1024)
/* 30 s in nanoseconds for "server answered at all". */
#define HTTP_RESPONSE_TIMEOUT_NS 30000000000ULL

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

Result upload_exec(const char *path, const char *url, UploadKind kind, u32 *out_status, char *msg, size_t msgsz)
{
    if (out_status)
        *out_status = 0;
    if (msg && msgsz)
        msg[0] = '\0';

    if (!path || !url || url[0] == '\0')
    {
        snprintf(msg, msgsz, "Invalid arguments");
        return -1;
    }

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        snprintf(msg, msgsz, "Cannot open file");
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0)
    {
        fclose(f);
        snprintf(msg, msgsz, "fseek failed");
        return -1;
    }
    long fsz = ftell(f);
    if (fsz <= 0)
    {
        fclose(f);
        snprintf(msg, msgsz, "File is empty");
        return -1;
    }
    if (fsz > MAX_FILE_SIZE)
    {
        fclose(f);
        snprintf(msg, msgsz, "File too large (max 24 MB)");
        return -1;
    }
    rewind(f);

    u32 len = (u32)fsz;
    u32 alloc = (len + 0xFFFu) & ~0xFFFu;
    u32 *buf = memalign(0x1000, alloc);
    if (!buf)
    {
        fclose(f);
        snprintf(msg, msgsz, "Out of memory");
        return -1;
    }
    size_t rd = fread(buf, 1, len, f);
    fclose(f);
    if (rd != len)
    {
        free(buf);
        snprintf(msg, msgsz, "Short read (%u of %u bytes)", (unsigned)rd, (unsigned)len);
        return -1;
    }

    Result rc = httpcInit(HTTP_SHAREDMEM_SIZE);
    if (R_FAILED(rc))
    {
        free(buf);
        snprintf(msg, msgsz, "httpcInit failed (0x%08lX)", (unsigned long)rc);
        return rc;
    }

    httpcContext ctx;
    rc = httpcOpenContext(&ctx, HTTPC_METHOD_POST, url, 0);
    if (R_FAILED(rc))
    {
        httpcExit();
        free(buf);
        snprintf(msg, msgsz, "Cannot open URL (0x%08lX)", (unsigned long)rc);
        return rc;
    }

    const char *fname = base_name(path);
    const char *ctype = (kind == UPLOAD_BMP) ? "image/bmp" : "text/plain; charset=utf-8";
    const char *uagent = (kind == UPLOAD_BMP) ? "3ds-uploader/1.1" : "3ds-uploader/1.0";
    httpcAddRequestHeaderField(&ctx, "Content-Type", ctype);
    httpcAddRequestHeaderField(&ctx, "User-Agent", uagent);
    httpcAddRequestHeaderField(&ctx, "X-File-Name", fname);
    /* Keep the connection simple: one request, server may close it. */
    httpcSetKeepAlive(&ctx, HTTPC_KEEPALIVE_DISABLED);

    rc = httpcAddPostDataRaw(&ctx, (const u32 *)buf, len);
    if (R_FAILED(rc))
    {
        httpcCloseContext(&ctx);
        httpcExit();
        free(buf);
        snprintf(msg, msgsz, "Cannot queue request body (0x%08lX)", (unsigned long)rc);
        return rc;
    }

    rc = httpcBeginRequest(&ctx);
    if (R_FAILED(rc))
    {
        httpcCloseContext(&ctx);
        httpcExit();
        free(buf);
        snprintf(msg, msgsz, "Request failed, check Wi-Fi and URL (0x%08lX)", (unsigned long)rc);
        return rc;
    }

    u32 status = 0;
    rc = httpcGetResponseStatusCodeTimeout(&ctx, &status, HTTP_RESPONSE_TIMEOUT_NS);
    if (R_FAILED(rc))
    {
        httpcCloseContext(&ctx);
        httpcExit();
        free(buf);
        snprintf(msg, msgsz, "No response from server (0x%08lX)", (unsigned long)rc);
        return rc;
    }

    /* The whole response body must be drained or httpcCloseContext() hangs. */
    u8 sink[256];
    u32 got = 0;
    int guard = 0;
    do
    {
        got = 0;
        rc = httpcDownloadData(&ctx, sink, sizeof sink, &got);
        guard++;
    } while ((u32)rc == (u32)HTTPC_RESULTCODE_DOWNLOADPENDING && guard < 256);

    if (out_status)
        *out_status = status;
    if (status >= 200 && status < 300)
        snprintf(msg, msgsz, "Sent %u bytes", (unsigned)len);
    else
        snprintf(msg, msgsz, "Server rejected the upload");

    httpcCloseContext(&ctx);
    httpcExit();
    free(buf);
    return 0;
}
