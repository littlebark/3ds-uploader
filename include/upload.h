#pragma once

#include <stddef.h>
#include <3ds.h>

/*
 * Reads a file from the SD card and POSTs its raw bytes as the request body.
 *
 * Request sent:
 *   POST <url>
 *   Content-Type / User-Agent depend on kind:
 *     UPLOAD_TEXT : "text/plain; charset=utf-8", "3ds-uploader/1.0"
 *     UPLOAD_BMP  : "image/bmp",                 "3ds-uploader/1.1"
 *   X-File-Name: <basename of path>
 *   body = file bytes
 *
 * The server only needs to read the raw request body. No multipart is built
 * on the console.
 *
 * Returns 0 when the HTTP exchange completed (check *out_status for 2xx),
 * or a negative/Result code on transport or local file failure.
 * A human readable description is always written to msg.
 */
typedef enum
{
    UPLOAD_TEXT = 0,   /* arbitrary/text file -> upload endpoint */
    UPLOAD_BMP  = 1,   /* Luma screenshot BMP -> uploadPic endpoint */
} UploadKind;

Result upload_exec(const char *path, const char *url, UploadKind kind, u32 *out_status, char *msg, size_t msgsz);
