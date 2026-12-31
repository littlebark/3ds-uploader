#pragma once

#include <stddef.h>
#include <3ds.h>

/*
 * Reads a file from the SD card and POSTs its raw bytes as the request body.
 *
 * Request sent:
 *   POST <url>
 *   Content-Type: text/plain; charset=utf-8
 *   User-Agent: 3ds-uploader/1.0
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
Result upload_exec(const char *path, const char *url, u32 *out_status, char *msg, size_t msgsz);
