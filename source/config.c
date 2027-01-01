#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "config.h"

void config_load_url(char *out, size_t outsz)
{
    snprintf(out, outsz, "%s", APP_DEFAULT_ENDPOINT);

    FILE *f = fopen(APP_CONFIG_PATH, "rb");
    if (!f)
        return;

    char line[512];
    if (fgets(line, sizeof line, f) != NULL)
    {
        /* strip trailing CR/LF */
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' '))
            line[--n] = '\0';

        if (n > 0 && (strncmp(line, "http://", 7) == 0 || strncmp(line, "https://", 8) == 0))
            snprintf(out, outsz, "%s", line);
    }
    fclose(f);
}

void config_pic_url(const char *upload_url, char *out, size_t outsz)
{
    if (!out || outsz == 0)
        return;
    out[0] = '\0';
    if (!upload_url || upload_url[0] == '\0')
        return;

    size_t len = strlen(upload_url);
    const char *suffix = "upload";
    size_t slen = strlen(suffix);

    /* .../upload -> .../uploadPic (the normal case) */
    if (len > slen && strcmp(upload_url + len - slen, suffix) == 0)
    {
        snprintf(out, outsz, "%.*suploadPic", (int)(len - slen), upload_url);
        return;
    }

    /* Unknown shape: swap the last path segment for "uploadPic". */
    const char *scheme = strstr(upload_url, "://");
    const char *slash = strrchr(upload_url, '/');
    if (slash && (!scheme || slash > scheme + 2))
    {
        snprintf(out, outsz, "%.*s/uploadPic", (int)(slash - upload_url), upload_url);
        return;
    }

    snprintf(out, outsz, "%s", upload_url);
}

void config_save_url(const char *url)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(APP_CONFIG_DIR, 0777);

    FILE *f = fopen(APP_CONFIG_PATH, "wb");
    if (!f)
        return;

    fprintf(f, "%s\n", url);
    fclose(f);
}
