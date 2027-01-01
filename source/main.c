#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <3ds.h>
#include <citro2d.h>

#include "config.h"
#include "upload.h"

/* ------------------------------------------------------------------ */
/* Layout / constants                                                  */
/* ------------------------------------------------------------------ */

#define MAX_ENTRIES 512
#define ROW_H       26.0f
#define LIST_ROWS   8
#define LIST_H      (ROW_H * LIST_ROWS)   /* 208 px */
#define BAR_Y       208.0f

#define C_BG     C2D_Color32(0x16, 0x1a, 0x24, 0xff)
#define C_PANEL  C2D_Color32(0x22, 0x28, 0x36, 0xff)
#define C_SEL    C2D_Color32(0x2f, 0x6f, 0xd8, 0xff)
#define C_TEXT   C2D_Color32(0xf2, 0xf4, 0xf8, 0xff)
#define C_DIM    C2D_Color32(0x9a, 0xa4, 0xb8, 0xff)
#define C_GREEN  C2D_Color32(0x4c, 0xd1, 0x37, 0xff)
#define C_RED    C2D_Color32(0xf0, 0x5a, 0x5a, 0xff)
#define C_ACCENT C2D_Color32(0x3b, 0x82, 0xf6, 0xff)

typedef struct
{
    char name[256];
    bool isDir;
    u64 size;
} Entry;

static Entry g_entries[MAX_ENTRIES];
static int g_count = 0;
static int g_sel = 0;
static int g_scroll = 0;

static char g_dir[512] = "sdmc:/";
static char g_url[256] = "";
static char g_pic_url[256] = "";   /* derived from g_url: .../upload -> .../uploadPic */
static char g_status[192] = "Select a file and press A to upload.";
static u32 g_status_color = 0;
static u32 g_frames = 0;

static C2D_TextBuf g_textbuf;
static C3D_RenderTarget *g_top;
static C3D_RenderTarget *g_bot;

/* ------------------------------------------------------------------ */
/* Upload worker state                                                 */
/* ------------------------------------------------------------------ */

enum { UP_IDLE = 0, UP_RUNNING, UP_OK, UP_FAIL };

static volatile int g_up_state = UP_IDLE;
static volatile int g_up_cur = 0;      /* 1-based index of the file being sent */
static volatile int g_up_total = 0;    /* number of files in this batch */
static char g_up_name[256];
static volatile u32 g_up_http = 0;
static char g_up_msg[192];
static u64 g_up_size = 0;

/* Batch job, filled by the main thread before upload_worker starts. */
#define MAX_BATCH MAX_ENTRIES
static int g_batch_idx[MAX_BATCH];
static int g_batch_count = 0;
static char g_batch_dir[512];
static char g_batch_url[256];
static UploadKind g_batch_kind = UPLOAD_TEXT;

/* Delete confirmation modal (bottom screen). */
static bool g_confirm_delete = false;
static int g_confirm_count = 0;

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static void set_status(const char *text, u32 color)
{
    snprintf(g_status, sizeof g_status, "%s", text);
    g_status_color = color;
}

static void fmt_size(u64 size, char *out, size_t n)
{
    unsigned sz = (unsigned)size;
    if (sz >= 1024u * 1024u)
        snprintf(out, n, "%u.%u MB", sz / (1024u * 1024u), (sz % (1024u * 1024u)) * 10u / (1024u * 1024u));
    else if (sz >= 1024u)
        snprintf(out, n, "%u.%u KB", sz / 1024u, (sz % 1024u) * 10u / 1024u);
    else
        snprintf(out, n, "%u B", sz);
}

static bool is_bmp_name(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".bmp") == 0;
}

static int count_images(void)
{
    int n = 0;
    for (int i = 0; i < g_count; i++)
        if (!g_entries[i].isDir && is_bmp_name(g_entries[i].name))
            n++;
    return n;
}

static void ensure_visible(void)
{
    if (g_sel < g_scroll)
        g_scroll = g_sel;
    if (g_sel >= g_scroll + LIST_ROWS)
        g_scroll = g_sel - LIST_ROWS + 1;
    if (g_scroll < 0)
        g_scroll = 0;
    if (g_count <= LIST_ROWS)
        g_scroll = 0;
    if (g_scroll > g_count - LIST_ROWS)
        g_scroll = (g_count > LIST_ROWS) ? (g_count - LIST_ROWS) : 0;
}

static int entry_cmp(const void *a, const void *b)
{
    const Entry *ea = (const Entry *)a;
    const Entry *eb = (const Entry *)b;
    if (ea->isDir != eb->isDir)
        return ea->isDir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void load_dir(const char *path)
{
    char p[512];
    char full[1024];
    DIR *d;

    snprintf(p, sizeof p, "%s", path);   /* copy: callers may pass g_dir itself */
    d = opendir(p);
    if (!d)
    {
        set_status("Cannot open this directory.", C_RED);
        return;
    }

    g_count = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && g_count < MAX_ENTRIES)
    {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;

        snprintf(full, sizeof full, "%s%s", p, de->d_name);
        struct stat st;
        bool isdir = false;
        u64 size = 0;
        if (stat(full, &st) == 0)
        {
            isdir = S_ISDIR(st.st_mode);
            size = (u64)st.st_size;
        }

        Entry *e = &g_entries[g_count];
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        e->isDir = isdir;
        e->size = size;
        g_count++;
    }
    closedir(d);

    qsort(g_entries, g_count, sizeof(Entry), entry_cmp);

    snprintf(g_dir, sizeof g_dir, "%s", p);
    g_sel = 0;
    g_scroll = 0;
}

static void go_up(void)
{
    char tmp[512];
    size_t n;

    snprintf(tmp, sizeof tmp, "%s", g_dir);
    n = strlen(tmp);
    if (n > 0 && tmp[n - 1] == '/')
        tmp[--n] = '\0';              /* "sdmc:/luma" */
    if (strlen(tmp) <= 5)             /* already at "sdmc:" */
        return;
    char *p = strrchr(tmp, '/');
    if (!p)
        return;
    p[1] = '\0';                      /* "sdmc:/" */
    if (strlen(tmp) < 6)
        snprintf(tmp, sizeof tmp, "sdmc:/");
    load_dir(tmp);
}

static void upload_worker(void *arg)
{
    (void)arg;
    int total = g_batch_count;
    int ok = 0, fail = 0;
    u32 last_http = 0;
    char last_msg[160] = "";
    char first_err[192] = "";

    for (int i = 0; i < total; i++)
    {
        char path[1024];
        char msg[160];
        u32 http = 0;

        int idx = g_batch_idx[i];
        if (idx < 0 || idx >= g_count)
        {
            fail++;
            continue;
        }

        g_up_cur = i + 1;
        snprintf(g_up_name, sizeof g_up_name, "%s", g_entries[idx].name);
        snprintf(path, sizeof path, "%s%s", g_batch_dir, g_up_name);

        Result rc = upload_exec(path, g_batch_url, g_batch_kind, &http, msg, sizeof msg);
        last_http = http;

        if (rc == 0 && http >= 200 && http < 300)
        {
            ok++;
        }
        else
        {
            fail++;
            if (first_err[0] == '\0')
            {
                if (http != 0)
                    snprintf(first_err, sizeof first_err, "%.64s: %.96s (HTTP %u)", g_up_name, msg, (unsigned)http);
                else
                    snprintf(first_err, sizeof first_err, "%.64s: %.110s", g_up_name, msg);
            }
        }
        snprintf(last_msg, sizeof last_msg, "%s", msg);
    }

    g_up_http = last_http;
    if (total == 1)
    {
        snprintf(g_up_msg, sizeof g_up_msg, "%s", last_msg);
        g_up_state = (fail == 0) ? UP_OK : UP_FAIL;
    }
    else if (fail == 0)
    {
        snprintf(g_up_msg, sizeof g_up_msg, "Uploaded %d/%d images", ok, total);
        g_up_state = UP_OK;
    }
    else
    {
        snprintf(g_up_msg, sizeof g_up_msg, "%d of %d failed - %.140s", fail, total, first_err);
        g_up_state = UP_FAIL;
    }
}

/*
 * Starts the worker for a list of entries (indices into g_entries).
 * Single-file upload is simply a batch of one.
 */
static bool start_batch(UploadKind kind, const char *url, const int *idxs, int n)
{
    if (g_up_state == UP_RUNNING || n <= 0)
        return false;
    if (!url || url[0] == '\0')
    {
        set_status("Endpoint URL is empty. Press X to set it.", C_RED);
        return false;
    }

    g_batch_count = n;
    for (int i = 0; i < n; i++)
        g_batch_idx[i] = idxs[i];
    snprintf(g_batch_dir, sizeof g_batch_dir, "%s", g_dir);
    snprintf(g_batch_url, sizeof g_batch_url, "%s", url);
    g_batch_kind = kind;

    g_up_cur = 1;
    g_up_total = n;
    g_up_http = 0;
    g_up_msg[0] = '\0';
    g_up_size = (idxs[0] >= 0 && idxs[0] < g_count) ? g_entries[idxs[0]].size : 0;
    snprintf(g_up_name, sizeof g_up_name, "%s",
             (idxs[0] >= 0 && idxs[0] < g_count) ? g_entries[idxs[0]].name : "");

    g_up_state = UP_RUNNING;
    if (threadCreate(upload_worker, NULL, 0x8000, 0x35, 0, true) == NULL)
    {
        g_up_state = UP_IDLE;
        set_status("Could not start upload thread.", C_RED);
        return false;
    }
    return true;
}

static void start_upload(const Entry *e)
{
    int idx = (int)(e - g_entries);
    start_batch(UPLOAD_TEXT, g_url, &idx, 1);
}

/* R: upload every BMP in the current folder to the uploadPic endpoint. */
static void upload_images(void)
{
    if (g_up_state == UP_RUNNING)
        return;

    int idxs[MAX_BATCH];
    int n = 0;
    for (int i = 0; i < g_count && n < MAX_BATCH; i++)
    {
        if (g_entries[i].isDir || !is_bmp_name(g_entries[i].name))
            continue;
        idxs[n++] = i;
    }

    if (n == 0)
    {
        set_status("No BMP images in this folder.", C_DIM);
        return;
    }
    start_batch(UPLOAD_BMP, g_pic_url, idxs, n);
}

/* L: ask before deleting every BMP in the current folder. */
static void ask_delete_images(void)
{
    int n = count_images();
    if (n == 0)
    {
        set_status("No BMP images in this folder.", C_DIM);
        return;
    }
    g_confirm_count = n;
    g_confirm_delete = true;
}

static void do_delete_images(void)
{
    int ok = 0, fail = 0;
    char path[1024];

    for (int i = 0; i < g_count; i++)
    {
        if (g_entries[i].isDir || !is_bmp_name(g_entries[i].name))
            continue;
        snprintf(path, sizeof path, "%.500s%.200s", g_dir, g_entries[i].name);
        if (remove(path) == 0)
            ok++;
        else
            fail++;
    }

    g_confirm_delete = false;
    load_dir(g_dir);

    char b[192];
    if (fail == 0)
        snprintf(b, sizeof b, "Deleted %d image(s).", ok);
    else
        snprintf(b, sizeof b, "Deleted %d, failed %d.", ok, fail);
    set_status(b, fail == 0 ? C_GREEN : C_RED);
}

static void poll_upload(void)
{
    int st = g_up_state;
    if (st == UP_OK)
    {
        char b[192];
        if (g_up_total <= 1)
            snprintf(b, sizeof b, "OK: %.150s - HTTP %u", g_up_msg, (unsigned)g_up_http);
        else
            snprintf(b, sizeof b, "%.160s", g_up_msg);
        set_status(b, C_GREEN);
        g_up_state = UP_IDLE;
    }
    else if (st == UP_FAIL)
    {
        char b[192];
        if (g_up_total <= 1 && g_up_http != 0)
            snprintf(b, sizeof b, "%.150s - HTTP %u", g_up_msg, (unsigned)g_up_http);
        else
            snprintf(b, sizeof b, "%.160s", g_up_msg);
        set_status(b, C_RED);
        g_up_state = UP_IDLE;
    }
}

static void activate(void)
{
    if (g_up_state == UP_RUNNING || g_count == 0)
        return;

    Entry *e = &g_entries[g_sel];
    if (e->isDir)
    {
        char next[1024];
        snprintf(next, sizeof next, "%s%s/", g_dir, e->name);
        load_dir(next);
    }
    else
    {
        start_upload(e);
    }
}

static void edit_url(void)
{
    static SwkbdState swkbd;
    char buf[1024];

    swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, (int)(sizeof(g_url) - 1));
    swkbdSetHintText(&swkbd, "http://pc-ip:port/upload");
    swkbdSetInitialText(&swkbd, g_url);
    swkbdSetValidation(&swkbd, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetFeatures(&swkbd, SWKBD_DEFAULT_QWERTY);

    if (swkbdInputText(&swkbd, buf, sizeof buf) != SWKBD_BUTTON_CONFIRM)
        return;

    char clean[sizeof g_url];
    snprintf(clean, sizeof clean, "%.255s", buf);

    if (strncmp(clean, "http://", 7) != 0 && strncmp(clean, "https://", 8) != 0)
    {
        set_status("URL must start with http:// or https://", C_RED);
        return;
    }

    snprintf(g_url, sizeof g_url, "%s", clean);
    config_pic_url(g_url, g_pic_url, sizeof g_pic_url);
    config_save_url(g_url);
    set_status("Endpoint saved to SD card.", C_GREEN);
}

/* ------------------------------------------------------------------ */
/* Drawing                                                             */
/* ------------------------------------------------------------------ */

static float g_text_z = 0.5f;

static void draw_text(float x, float y, float scale, u32 color, u32 flags, float maxw, const char *fmt, ...)
{
    char tmp[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);

    C2D_Text t;
    C2D_TextParse(&t, g_textbuf, tmp);
    C2D_TextOptimize(&t);

    if (maxw > 0.0f)
    {
        float w = 0.0f, h = 0.0f;
        C2D_TextGetDimensions(&t, scale, scale, &w, &h);
        if (w > maxw)
            scale *= maxw / w;
    }

    C2D_DrawText(&t, flags | C2D_WithColor, x, y, g_text_z, scale, scale, color);
}

static void draw_top(void)
{
    char sizebuf[32];

    C2D_TargetClear(g_top, C_BG);
    C2D_SceneBegin(g_top);

    C2D_DrawRectSolid(0, 0, 0, 400, 30, C_ACCENT);
    draw_text(12, 5, 0.62f, C_TEXT, C2D_AlignLeft, 0, "3DS Uploader");

    draw_text(10, 38, 0.45f, C_DIM, C2D_AlignLeft, 0, "Endpoint (X)");
    draw_text(10, 54, 0.5f, C_TEXT, C2D_AlignLeft, 380, "%s", g_url[0] ? g_url : "(not set)");

    draw_text(10, 78, 0.45f, C_DIM, C2D_AlignLeft, 0, "Folder");
    draw_text(10, 94, 0.5f, C_TEXT, C2D_AlignLeft, 380, "%s", g_dir);

    C2D_DrawRectSolid(10, 120, 0, 380, 1, C_PANEL);

    if (g_count > 0)
    {
        Entry *e = &g_entries[g_sel];
        if (e->isDir)
        {
            draw_text(10, 126, 0.5f, C_TEXT, C2D_AlignLeft, 380, "Selected: [DIR] %s", e->name);
        }
        else
        {
            fmt_size(e->size, sizebuf, sizeof sizebuf);
            draw_text(10, 126, 0.5f, C_TEXT, C2D_AlignLeft, 380, "Selected: %s", e->name);
            draw_text(10, 144, 0.45f, C_DIM, C2D_AlignLeft, 380, "Size: %s   [A] = upload this file", sizebuf);
        }
    }
    else
    {
        draw_text(10, 126, 0.5f, C_DIM, C2D_AlignLeft, 380, "(empty folder)");
    }

    if (g_up_state == UP_RUNNING)
    {
        static const char spin[4] = { '|', '/', '-', '\\' };
        char szbuf[32];
        fmt_size(g_up_size, szbuf, sizeof szbuf);
        if (g_up_total > 1)
            draw_text(10, 168, 0.5f, C_ACCENT, C2D_AlignLeft, 380, "%d/%d %s ... %c",
                      (int)g_up_cur, (int)g_up_total, g_up_name, spin[(g_frames / 6) & 3]);
        else
            draw_text(10, 168, 0.5f, C_ACCENT, C2D_AlignLeft, 380, "Uploading %s (%s) ... %c",
                      g_up_name, szbuf, spin[(g_frames / 6) & 3]);
        /* indeterminate progress bar */
        C2D_DrawRectSolid(10, 190, 0, 380, 12, C_PANEL);
        float bx = (float)((g_frames * 6) % 380);
        float bw = 60.0f;
        if (bx + bw > 390.0f)
            bw = 390.0f - bx;
        C2D_DrawRectSolid(10 + bx, 190, 0, bw, 12, C_ACCENT);
    }
    else
    {
        draw_text(10, 170, 0.5f, g_status_color, C2D_AlignLeft, 380, "%s", g_status);
    }

    draw_text(10, 220, 0.42f, C_DIM, C2D_AlignLeft, 380,
              "A upload  B up  X url  Y reload  R imgs  L del  START exit");
}

static void draw_bottom(void)
{
    C2D_TargetClear(g_bot, C_BG);
    C2D_SceneBegin(g_bot);

    if (g_count == 0)
    {
        draw_text(160, 96, 0.5f, C_DIM, C2D_AlignCenter, 300, "Nothing here");
    }
    else
    {
        for (int r = 0; r < LIST_ROWS; r++)
        {
            int idx = g_scroll + r;
            if (idx >= g_count)
                break;

            float y = (float)r * ROW_H;
            Entry *e = &g_entries[idx];

            if (idx == g_sel)
                C2D_DrawRectSolid(0, y, 0, 320, ROW_H - 1, C_SEL);
            else if (r & 1)
                C2D_DrawRectSolid(0, y, 0, 320, ROW_H - 1, C_PANEL);

            if (e->isDir)
                draw_text(8, y + 4, 0.5f, C_TEXT, C2D_AlignLeft, 300, "[D] %s", e->name);
            else
                draw_text(8, y + 4, 0.5f, C_TEXT, C2D_AlignLeft, 300, "    %s", e->name);
        }
    }

    /* bottom bar */
    C2D_DrawRectSolid(0, BAR_Y, 0, 160, 240 - BAR_Y, C_PANEL);
    C2D_DrawRectSolid(160, BAR_Y, 0, 160, 240 - BAR_Y,
                      g_up_state == UP_RUNNING ? C_PANEL : C_ACCENT);
    draw_text(80, BAR_Y + 8, 0.45f, C_TEXT, C2D_AlignCenter, 150, "Set URL (X)");
    draw_text(240, BAR_Y + 8, 0.45f, C_TEXT, C2D_AlignCenter, 150,
              g_up_state == UP_RUNNING ? "Uploading..." : "Upload (A)");

    if (g_confirm_delete)
    {
        /* The list is drawn at z=0 and text at z=0.5, so the modal must sit
           above those in depth to actually cover them. */
        C2D_DrawRectSolid(0, 0, 0.8f, 320, 240, C2D_Color32(0x00, 0x00, 0x00, 0xc0));
        C2D_DrawRectSolid(20, 68, 0.9f, 280, 108, C_PANEL);
        C2D_DrawRectSolid(20, 68, 0.95f, 280, 3, C_RED);
        g_text_z = 1.0f;
        draw_text(160, 80, 0.55f, C_TEXT, C2D_AlignCenter, 260, "Delete images?");
        draw_text(160, 104, 0.45f, C_TEXT, C2D_AlignCenter, 260, "%d BMP file(s) in this folder", g_confirm_count);
        draw_text(160, 124, 0.4f, C_DIM, C2D_AlignCenter, 260, "%s", g_dir);
        draw_text(160, 148, 0.45f, C_TEXT, C2D_AlignCenter, 260, "[A] Delete   [B] Cancel");
        g_text_z = 0.5f;
    }
}

static void draw_ui(void)
{
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TextBufClear(g_textbuf);
    draw_top();
    draw_bottom();
    C3D_FrameEnd(0);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int main(void)
{
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    g_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    g_bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_textbuf = C2D_TextBufNew(4096);

    g_status_color = C_DIM;
    config_load_url(g_url, sizeof g_url);
    config_pic_url(g_url, g_pic_url, sizeof g_pic_url);
    load_dir("sdmc:/");

    while (aptMainLoop())
    {
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kRepeat = hidKeysDownRepeat();
        touchPosition tp;
        hidTouchRead(&tp);

        poll_upload();

        if (kDown & KEY_START)
            break;

        if (g_confirm_delete)
        {
            if (kDown & KEY_A)
                do_delete_images();
            else if (kDown & KEY_B)
            {
                g_confirm_delete = false;
                set_status("Delete cancelled.", C_DIM);
            }
        }
        else if (g_up_state != UP_RUNNING)
        {
            if (kDown & KEY_X)
                edit_url();

            if (kDown & KEY_B)
                go_up();

            if (kDown & KEY_Y)
                load_dir(g_dir);

            if (kDown & KEY_R)
                upload_images();

            if (kDown & KEY_L)
                ask_delete_images();

            if (g_count > 0)
            {
                if (kRepeat & KEY_DOWN)
                {
                    g_sel++;
                    if (g_sel >= g_count)
                        g_sel = 0;
                    ensure_visible();
                }
                if (kRepeat & KEY_UP)
                {
                    g_sel--;
                    if (g_sel < 0)
                        g_sel = g_count - 1;
                    ensure_visible();
                }
                if (kDown & KEY_A)
                    activate();
            }

            /* touch: bottom bar buttons + list rows */
            if (kDown & KEY_TOUCH)
            {
                if (tp.py >= (int)BAR_Y)
                {
                    if (tp.px < 160)
                        edit_url();
                    else
                        activate();
                }
                else
                {
                    int row = (int)((float)tp.py / ROW_H);
                    int idx = g_scroll + row;
                    if (idx >= 0 && idx < g_count)
                    {
                        if (idx == g_sel)
                            activate();   /* second tap on the same row activates */
                        else
                        {
                            g_sel = idx;
                            ensure_visible();
                        }
                    }
                }
            }
        }

        draw_ui();
        g_frames++;
    }

    C2D_TextBufDelete(g_textbuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
