#pragma once

#include <stddef.h>

/* Compile-time default endpoint (override with: make APP_DEFAULT_ENDPOINT=...) */
#ifndef APP_DEFAULT_ENDPOINT
#define APP_DEFAULT_ENDPOINT "http://192.168.5.42:5178/api/nintendo/3ds/upload"
#endif

/* Saved on the SD card so the URL survives reboots. */
#define APP_CONFIG_DIR  "sdmc:/3ds/uploader"
#define APP_CONFIG_PATH "sdmc:/3ds/uploader/config.txt"

/* Loads the saved URL, or falls back to APP_DEFAULT_ENDPOINT. */
void config_load_url(char *out, size_t outsz);

/* Persists the URL to APP_CONFIG_PATH (creates the directory if needed). */
void config_save_url(const char *url);

/*
 * Derives the picture endpoint from the upload endpoint so that changing the
 * upload URL with X also moves pictures:  .../upload -> .../uploadPic
 * Falls back to replacing the last path segment with "uploadPic".
 */
void config_pic_url(const char *upload_url, char *out, size_t outsz);
