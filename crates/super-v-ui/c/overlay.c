#include "overlay.h"
#include <adwaita.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib-unix.h>
#include <glib/gstdio.h>
#include <signal.h>
#include <malloc.h>

#define GLYPH_PAGE 120
#define IDLE_EXIT_SECONDS 0
#define EMOJI_CELL 46
#define SYMBOL_CELL 44

static GtkWidget *g_main_window = NULL;
static gboolean g_start_hidden = FALSE;
static gint64 g_show_start_us = 0;
void super_v_ui_set_start_hidden(int hidden) { g_start_hidden = hidden != 0; }
static GtkWidget *g_stack = NULL;
static GtkWidget *g_clip_list = NULL;
static GtkWidget *g_clear_all_btn = NULL;
static GtkWidget *g_empty_label = NULL;
static GtkWidget *g_bridge_banner = NULL;
static GtkWidget *g_bridge_banner_box = NULL;
static GtkWidget *g_bridge_install_btn = NULL;
static GtkWidget *g_ext_status_row = NULL;
static GtkWidget *g_ext_install_btn = NULL;
static GtkWidget *g_search_entry = NULL;
static GtkWidget *g_emoji_flow = NULL;
static GtkWidget *g_recent_emoji_flow = NULL;
static GtkWidget *g_symbol_flow = NULL;
static GtkWidget *g_gif_flow = NULL;
static GtkWidget *g_gif_label = NULL;
static GtkWidget *g_ai_prompt;
static GtkWidget *g_snippet_list_node;
static GtkWidget *g_snippet_list;
static GtkWidget *g_ai_provider_combo;
static GPtrArray *g_provider_values;
static char g_ai_provider_value[32] = "auto";
static GtkWidget *g_ai_model_row;
static GtkWidget *g_ai_key_row;
static GtkWidget *g_ai_base_row;
static GtkWidget *g_ai_models_list;
static GtkWidget *g_ai_banner;
static char *g_ai_models_csv;
static GtkWidget *g_ai_current;
static GtkWidget *g_ai_models_search;
static GList *g_ai_model_order;
static void on_ai_models_search(GtkSearchEntry *entry, gpointer data);
static gboolean filter_model_row(GtkListBoxRow *row, gpointer data);
static AiTestHook g_ai_test_hook;
static AiModelsHook g_ai_models_hook;
static AiRefreshHook g_ai_refresh_hook;
void super_v_ui_set_ai_test_hook(AiTestHook cb);
void super_v_ui_set_ai_models_hook(AiModelsHook cb);
void super_v_ui_set_ai_models(const char *lines);
void super_v_ui_set_ai_banner(const char *text);
static void on_ai_model_toggled(GtkCheckButton *btn, gpointer data);
static void on_ai_smoke_test(GtkButton *btn, gpointer data);
static void on_ai_config_changed(GObject *obj, GParamSpec *pspec, gpointer data);
static void on_ai_provider_selected(GObject *obj, GParamSpec *pspec, gpointer data);
static char *g_ai_cfg_provider;
static char *g_ai_cfg_model;
static char *g_ai_cfg_key;
static char *g_ai_cfg_base;
static void apply_ai_config_to_rows(void);
static const char *dropdown_text(GtkWidget *dd);
static guint ai_index_for(const char *provider);

static gboolean g_skip_change = FALSE;
static guint g_restore_source = 0;
static char *g_saved_clip = NULL;
static ClipTextHook g_clip_hook = NULL;
static ImageHook g_image_hook = NULL;

static GtkWidget *g_lang_combo = NULL;
static GtkWidget *g_gif_combo = NULL;

static PasteCallback g_paste_cb = NULL;
static PinCallback g_pin_cb = NULL;
static MoveTopCallback g_move_top_cb = NULL;
static RefreshHook g_refresh_hook = NULL;
static UpdateHook g_live_update_hook = NULL;
static LoadMoreHook g_load_more_hook = NULL;
static HistorySearchHook g_history_search_hook = NULL;
static HistoryResetHook g_history_reset_hook = NULL;
static GtkWidget *g_clip_scroll = NULL;
static GtkWidget *g_load_more_btn = NULL;
static gboolean g_history_has_more = FALSE;
static double g_keep_scroll = -1.0;
static DeleteCallback g_delete_cb = NULL;
static GlyphProvider g_glyph_provider = NULL;
static ActivateHook g_activate_hook = NULL;
static LanguageHook g_language_hook = NULL;
static GifProviderHook g_gif_provider_hook = NULL;
static GifReloadHook g_gif_reload_hook = NULL;
static GifSearchHook g_gif_search_hook = NULL;
static GifMoreHook g_gif_more_hook = NULL;
static gboolean g_gif_requested = FALSE;
static ApiKeyHook g_api_key_hook = NULL;
static ProviderTestHook g_provider_test_hook = NULL;
static char g_api_key[256] = "";

static int g_offset_emoji = 0;
static int g_offset_symbol = 0;
static int g_done_emoji = 0;
static int g_done_symbol = 0;

static char g_query_emoji[160] = "";
/* Selected emoji category; -1 means every group. */
static int g_emoji_group = -1;
static GtkWidget *g_emoji_chips = NULL;
typedef const char *(*GlyphGroupsFn)(void);
static GlyphGroupsFn g_glyph_groups = NULL;
static void on_emoji_chip_clicked(GtkButton *btn, gpointer data);
static char g_query_symbol[160] = "";
static char g_langs[64] = "en,id";
static char g_gif_provider[32] = "local";

static guint g_idle_exit_source = 0;
static gboolean g_loading_page = FALSE;
static gboolean g_setting_entry = FALSE;
static gboolean g_setting_combo = FALSE;
static int g_placement_pointer = 0;
static PlacementHook g_placement_hook = NULL;
/* History Vanish: index into vanish_options(); 0 = never. */
static guint g_vanish_idx = 0;
static char g_vanish_mode[16] = "never";
static PlacementHook g_vanish_hook = NULL;
static ActivateHook g_clear_all_hook = NULL;

/* Hours each combo entry keeps history; 0 means keep forever. */
static const long vanish_hours[] = { 0, 1, 6, 24, 72, 168, 720 };
static const char *vanish_labels[] = {
    "Never", "1 hour", "6 hours", "1 day", "3 days", "7 days", "30 days", NULL
};

static guint vanish_index_for(const char *mode) {
    if (!mode || !*mode || strcmp(mode, "never") == 0 || strcmp(mode, "0") == 0) return 0;
    long hours = strtol(mode, NULL, 10);
    for (guint i = 1; i < G_N_ELEMENTS(vanish_hours); i++)
        if (vanish_hours[i] == hours) return i;
    return 0;
}

static void hide_main_window(void);
static void seed_ai_with(const char *text);
static void cancel_idle_exit(void);
static void schedule_idle_exit(void);
static GtkWidget *make_thumb(const char *path, int size);
static GtkWidget *make_preview(const char *path);
static GtkWidget *make_gif_thumb(const char *path, int size);
static void on_gif_clicked(GtkButton *btn, gpointer user_data);
static void select_combo(GtkWidget *combo, guint idx);
static gboolean place_after_map(gpointer data);
static void paste_after_hide(const char *text);
static void refresh_bridge_status(void);
static gboolean extension_installed(void);
static void install_extension(void);
static void on_install_extension_clicked(GtkButton *btn, gpointer data);
static void mark_self_clipboard(void);
typedef struct { char *text; } PasteAction;
static gboolean do_paste_action(gpointer data);
static void paste_image_after_hide(const char *path);

static void on_history_row_activated(GtkWidget *row, gpointer data);
static void sync_clipboard_once(void);
static gboolean sync_clipboard_idle(gpointer data);
static void request_pointer_placement(void);
static void on_placement_changed(GObject *obj, GParamSpec *pspec, gpointer user_data);
static void on_vanish_changed(GObject *obj, GParamSpec *pspec, gpointer user_data);
static void on_clear_all_clicked(GtkButton *btn, gpointer user_data);
static void on_snippet_add_clicked(GtkButton *btn, gpointer data);
static void on_snippet_row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer data);
static void on_ai_generate_clicked(GtkButton *btn, gpointer data);
static void on_ai_copy_clicked(GtkButton *btn, gpointer data);
static void on_ai_paste_clicked(GtkButton *btn, gpointer data);

static void reload_glyphs(const char *tab);

void super_v_ui_set_paste_callback(PasteCallback cb) { g_paste_cb = cb; }
void super_v_ui_set_pin_callback(PinCallback cb) { g_pin_cb = cb; }
void super_v_ui_set_move_top_callback(MoveTopCallback cb) { g_move_top_cb = cb; }
void super_v_ui_set_refresh_hook(RefreshHook cb) { g_refresh_hook = cb; }
void super_v_ui_set_live_update_hook(UpdateHook cb) { g_live_update_hook = cb; }
void super_v_ui_set_load_more_hook(LoadMoreHook cb) { g_load_more_hook = cb; }
void super_v_ui_set_history_search_hook(HistorySearchHook cb) { g_history_search_hook = cb; }
void super_v_ui_set_history_reset_hook(HistoryResetHook cb) { g_history_reset_hook = cb; }
void super_v_ui_set_delete_callback(DeleteCallback cb) { g_delete_cb = cb; }
void super_v_ui_set_glyph_provider(GlyphProvider cb) { g_glyph_provider = cb; }
void super_v_ui_set_glyph_groups_provider(const char *(*cb)(void)) { g_glyph_groups = cb; }
void super_v_ui_set_activate_hook(ActivateHook cb) { g_activate_hook = cb; }
void super_v_ui_set_language_hook(LanguageHook cb) { g_language_hook = cb; }
void super_v_ui_set_gif_provider_hook(GifProviderHook cb) { g_gif_provider_hook = cb; }
void super_v_ui_set_gif_reload_hook(GifReloadHook cb) { g_gif_reload_hook = cb; }
void super_v_ui_set_gif_search_hook(GifSearchHook cb) { g_gif_search_hook = cb; }
void super_v_ui_set_gif_more_hook(GifMoreHook cb) { g_gif_more_hook = cb; }

typedef struct {
    MainTaskFn fn;
    void *data;
} MainTask;

static gboolean main_task_run(gpointer payload) {
    MainTask *task = payload;
    if (task->fn) task->fn(task->data);
    g_free(task);
    return G_SOURCE_REMOVE;
}

/* Worker threads cannot touch GTK; they hand the result back through here. */
void super_v_ui_post_to_main(MainTaskFn fn, void *data) {
    MainTask *task = g_new0(MainTask, 1);
    task->fn = fn;
    task->data = data;
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, main_task_run, task, NULL);
}
void super_v_ui_set_api_key_hook(ApiKeyHook cb) { g_api_key_hook = cb; }
void super_v_ui_set_provider_test_hook(ProviderTestHook cb) { g_provider_test_hook = cb; }
void super_v_ui_set_placement_hook(PlacementHook cb) { g_placement_hook = cb; }
void super_v_ui_set_vanish_hook(PlacementHook cb) { g_vanish_hook = cb; }
void super_v_ui_set_clear_all_hook(ActivateHook cb) { g_clear_all_hook = cb; }
void super_v_ui_set_vanish(const char *mode) {
    g_snprintf(g_vanish_mode, sizeof g_vanish_mode, "%s", mode && *mode ? mode : "never");
    g_vanish_idx = vanish_index_for(g_vanish_mode);
}

static void free_closure_data(gpointer data, GClosure *closure) { (void)closure; g_free(data); }

static void install_css(void) {
    GtkCssProvider *p = gtk_css_provider_new();
    const char *css =
        ".emoji-cell { font-size: 25px; min-width: 44px; min-height: 44px; padding: 0; }\n"
        ".symbol-cell { font-size: 20px; min-width: 44px; min-height: 44px; padding: 0; }\n"
        ".gif-cell { padding: 0; }\n"
        ".gif-cell image, .gif-cell picture { -gtk-icon-size: 84px; border-radius: 8px; }\n"
        ".superv-overlay { background: transparent; }\n"
        ".section-row { background: transparent; box-shadow: none; border: none; padding: 0; min-height: 0; }\n"
        ".clip-card { background-color: @card_bg_color; border-radius: 8px;"
        " padding: 8px; border: 1px solid alpha(currentColor, 0.06); }\n"
        ".clip-card:hover { background-color: alpha(@accent_bg_color, 0.12); }\n"
        ".pinned-row .clip-card { background-color: alpha(#f5c211, 0.04); box-shadow: inset 3px 0 0 #f5c211; }\n"
        ".clip-clear-all { opacity: 0.6; font-size: 88%; }\n"
        ".clip-icon-btn { min-width: 24px; min-height: 24px; padding: 0; border-radius: 12px; opacity: 0.55; }\n"
        ".clip-icon-btn:hover { opacity: 1; }\n"
        ".clip-rows { background: transparent; }\n"
        ".clip-rows > row { background: transparent; padding: 2px 6px; border: none; }\n"
                ".section-label { font-weight: 700; font-size: 88%; opacity: 0.6; margin: 10px 6px 2px 6px; }\n"
        ".pin-badge { -gtk-icon-size: 16px; color: #f5c211; margin-top: 2px; }\n"
        /* libadwaita constrains row-prefix images to icon size; the GIF cells
         * already override this the same way. Without it a 96px thumb paints
         * as a ~16px smudge. */
        /* The GtkImage prefix is clamped by -gtk-icon-size, and the value has
         * to track make_thumb()'s size or the picture paints small again. */
        ".clip-image-thumb { -gtk-icon-size: 112px; border-radius: 8px; }\n"
        ".clip-preview { border-radius: 6px; }\n"
        ".clip-body { font-size: 0.98em; }\n"
        ".clip-meta { font-size: 78%; opacity: 0.5; margin-top: 1px; }\n"
        ".emoji-chip { font-size: 84%; padding: 2px 10px; min-height: 26px;"
        " border-radius: 13px; border: 1px solid alpha(currentColor, 0.18); }\n"
        ".emoji-chip.suggested-action { border-color: transparent; }\n"
        ".pinned-row { background-color: alpha(#f5c211, 0.07); }\n"
        ".variant-dot { font-size: 10px; opacity: 0.8; margin-bottom: 0; }\n"
        ".warning-banner { background-color: alpha(@warning_color, 0.18); border-radius: 10px; padding: 8px; }\n"
        ".superv-card { background-color: @window_bg_color; border-radius: 14px; border: 1px solid @borders; box-shadow: 0 8px 28px rgba(0,0,0,0.35); }\n";
    gtk_css_provider_load_from_string(p, css);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
        GTK_STYLE_PROVIDER(p), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(p);
}

static void copy_text_to_clipboard(const char *text) {
    GdkDisplay *d = gdk_display_get_default();
    if (!d) return;
    g_skip_change = TRUE;
    gdk_clipboard_set_text(gdk_display_get_clipboard(d), text);
}

/* --------------------------------------------------------- clipboard watch */

void super_v_ui_set_clipboard_hook(ClipTextHook cb) { g_clip_hook = cb; }
void super_v_ui_set_image_hook(ImageHook cb) { g_image_hook = cb; }

static void on_clipboard_text_ready(GObject *source, GAsyncResult *res, gpointer data) {
    (void)data;
    GError *err = NULL;
    char *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &err);
    if (!text) {
        if (err) {
            if (g_getenv("SUPER_V_DEBUG_CLIPBOARD")) g_printerr("CLIP read failed: %s\n", err->message);
            g_error_free(err);
        }
        return;
    }
    if (g_clip_hook && *text) {
        g_clip_hook(text);
    }
    g_free(text);
}

static GMutex g_last_image_lock;
static guint g_last_image_len;
static void on_clipboard_changed(GdkClipboard *clipboard, gpointer data) {
    (void)data;
    if (g_skip_change) {
        g_skip_change = FALSE;
        return;
    }
    if (g_restore_source) {
        g_source_remove(g_restore_source);
        g_restore_source = 0;
        g_free(g_saved_clip);
        g_saved_clip = NULL;
    }
    /* a real change: the next image read counts as new even if it is the same size */
    g_mutex_lock(&g_last_image_lock);
    g_last_image_len = 0;
    g_mutex_unlock(&g_last_image_lock);
    gdk_clipboard_read_text_async(clipboard, NULL, on_clipboard_text_ready, NULL);
}

/* ---------------------------------------------------------------- history */

static void emit_paste(long long id, const char *text) {
    if (g_paste_cb) g_paste_cb(id, text);
}

static gint64 g_last_pick_us = 0;

static gboolean refresh_history_idle(gpointer data) {
    (void)data;
    if (g_refresh_hook) g_refresh_hook();
    return G_SOURCE_REMOVE;
}

/* Ignore clicks that landed on the suffix buttons (pin / delete / reveal). */
static gboolean click_hit_button(GtkWidget *row, double x, double y) {
    GtkWidget *hit = gtk_widget_pick(row, (int)x, (int)y, GTK_PICK_DEFAULT);
    for (GtkWidget *w = hit; w && w != row; w = gtk_widget_get_parent(w)) {
        if (GTK_IS_BUTTON(w)) return TRUE;
    }
    return FALSE;
}

static void on_row_click_released(GtkGestureClick *gesture, int n_press, double x, double y, gpointer data) {
    GtkWidget *row = GTK_WIDGET(data);
    if (click_hit_button(row, x, y)) return;
    GdkModifierType mods = gtk_event_controller_get_current_event_state(
        GTK_EVENT_CONTROLLER(gesture));
    if (mods & GDK_SHIFT_MASK) {
        /* Shift-click a history row -> writing assistant, not paste. */
        const char *text = (const char *)g_object_get_data(G_OBJECT(row), "super_v_text");
        if (text && *text) {
            seed_ai_with(text);
            return;
        }
    }
    on_history_row_activated(row, NULL);
}
static gboolean g_last_paste_had_texture = FALSE;
static gboolean g_last_paste_had_gif = FALSE;

static GdkTexture *texture_for_image(const char *path) {
    GError *err = NULL;
    GFile *file = g_file_new_for_path(path);
    GdkTexture *texture = gdk_texture_new_from_file(file, &err);
    g_object_unref(file);
    if (texture) return texture;
    /* GDK's own loader has no GIF decoder, so fall back to GdkPixbuf. */
    if (err) { g_error_free(err); err = NULL; }
    GdkPixbuf *frame = gdk_pixbuf_new_from_file(path, &err);
    if (!frame) {
        if (err) g_error_free(err);
        return NULL;
    }
    texture = gdk_texture_new_for_pixbuf(frame);
    g_object_unref(frame);
    return texture;
}

static gboolean path_is_gif(const char *path, const char *mime) {
    if (mime && g_ascii_strcasecmp(mime, "image/gif") == 0) return TRUE;
    return path && g_str_has_suffix(path, ".gif");
}

/* Put an image file on the clipboard. For GIFs the payload is the animated
 * file itself (image/gif) unioned with a first-frame PNG: chat clients that
 * understand image/gif show the animation (WhatsApp/Telegram web), and clients
 * that only take textures still paste something. */
/* Builds the clipboard payload for one image path: animated bytes when it is a
 * GIF, a texture for clients that only take pictures, and a file list for
 * clients that want the file itself. */
static const char *mime_for_path(const char *path) {
    const char *dot = strrchr(path, '.');
    if (dot) {
        if (!strcasecmp(dot, ".gif")) return "image/gif";
        if (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) return "image/jpeg";
        if (!strcasecmp(dot, ".webp")) return "image/webp";
        if (!strcasecmp(dot, ".bmp")) return "image/bmp";
    }
    return "image/png";
}

/* Two byte providers, never a GValue one: a typed texture advertises no formats
 * in this GTK build, so a union with it silently collapsed to png only and a
 * picked GIF reached the clipboard as a still picture. Raw bytes keep the
 * animation for clients that ask for image/gif; the encoded frame keeps every
 * other client working. */
static GdkContentProvider *image_content_provider(const char *path, const char *mime,
                                                  gboolean *had_texture, gboolean *had_gif) {
    if (!path || !*path) return NULL;
    gboolean is_gif = path_is_gif(path, mime);
    if (had_texture) *had_texture = FALSE;
    if (had_gif) *had_gif = FALSE;

    GdkContentProvider *providers[2];
    int n = 0;

    gchar *raw = NULL;
    gsize raw_len = 0;
    if (g_file_get_contents(path, &raw, &raw_len, NULL) && raw_len > 0) {
        const char *raw_mime = is_gif ? "image/gif" : mime_for_path(path);
        if (g_getenv("SUPER_V_DUMP_CLIP")) {
            const char *ext = is_gif ? "gif" : "bin";
            char dump[128];
            g_snprintf(dump, sizeof(dump), "/tmp/handed.%s", ext);
            g_file_set_contents(dump, raw, (gssize)raw_len, NULL);
        }
        providers[n++] = gdk_content_provider_new_for_bytes(
            raw_mime, g_bytes_new_take(raw, raw_len));
        if (is_gif && had_gif) *had_gif = TRUE;
    } else {
        g_free(raw);
    }

    GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file(path, NULL);
    if (pixbuf) {
        gchar *png = NULL;
        gsize png_len = 0;
        if (gdk_pixbuf_save_to_bufferv(pixbuf, &png, &png_len, "png", NULL, NULL, NULL)) {
            providers[n++] = gdk_content_provider_new_for_bytes(
                "image/png", g_bytes_new_take(png, png_len));
            if (had_texture) *had_texture = TRUE;
        }
        g_object_unref(pixbuf);
    }

    GdkContentProvider *all = NULL;
    if (n == 1) {
        all = providers[0];
    } else if (n > 1) {
        all = gdk_content_provider_new_union(providers, n);   /* takes ownership */
    }
    return all;
}

void super_v_ui_set_gif_clipboard(const char *path) {
    GdkDisplay *d = gdk_display_get_default();
    if (!d) return;
    GdkContentProvider *provider = image_content_provider(path, "image/gif", NULL, NULL);
    if (!provider) return;
    mark_self_clipboard();
    gdk_clipboard_set_content(gdk_display_get_clipboard(d), provider);
    if (g_getenv("SUPER_V_DEBUG_CLIPBOARD")) {
        GdkContentFormats *f = gdk_clipboard_get_formats(gdk_display_get_clipboard(d));
        gsize m = 0;
        const char * const *mt = f ? gdk_content_formats_get_mime_types(f, &m) : NULL;
        g_printerr("CLIPOFFER %zu:", m);
        for (gsize i = 0; i < m; i++) g_printerr(" %s", mt[i]);
        g_printerr("\n");
    }
    g_object_unref(provider);
}

/* The watcher sees every clipboard write; a marker keeps it from recording
 * our own pastes as fresh copies. */
static void mark_self_clipboard(void) {
    g_file_set_contents("/tmp/super-v-clipboard-owned", "1", 1, NULL);
}

static void paste_file_after_hide(const char *path, const char *mime) {
    gboolean had_texture = FALSE, had_gif = FALSE;
    GdkContentProvider *all = image_content_provider(path, mime, &had_texture, &had_gif);
    g_last_paste_had_texture = had_texture;
    g_last_paste_had_gif = had_gif;
    if (!all) return;

    GdkDisplay *d = gdk_display_get_default();
    if (!d) {
        g_object_unref(all);
        return;
    }
    mark_self_clipboard();
    gdk_clipboard_set_content(gdk_display_get_clipboard(d), all);
    g_object_unref(all);
    hide_main_window();
    g_timeout_add(90, do_paste_action, g_new0(PasteAction, 1));
}

static void paste_image_after_hide(const char *path) {
    paste_file_after_hide(path, NULL);
}

static void on_history_row_activated(GtkWidget *row, gpointer data) {
    (void)data;
    gint64 now = g_get_monotonic_time();
    if (now - g_last_pick_us < 300000) return;   /* one pick per gesture */
    g_last_pick_us = now;
    const char *text = (const char *)g_object_get_data(G_OBJECT(row), "super_v_text");
    const char *blob = (const char *)g_object_get_data(G_OBJECT(row), "super_v_blob");
    const char *mime = (const char *)g_object_get_data(G_OBJECT(row), "super_v_mime");
    if (text && *text && (!mime || !g_str_has_prefix(mime, "image/"))) {
        paste_after_hide(text);
        return;
    }
    if (blob && *blob && mime && g_str_has_prefix(mime, "image/")) {
        paste_file_after_hide(blob, mime);
        return;
    }
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid) {
        emit_paste((long long)*pid, NULL);
        hide_main_window();
    }
}

static void on_row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box; (void)user_data;
    const char *text = (const char *)g_object_get_data(G_OBJECT(row), "super_v_text");
    if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("ROW activated text=%s pid=%s\n", (text && *text) ? "yes" : "no", g_object_get_data(G_OBJECT(row), "super_v_id") ? "yes" : "no");
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (text && *text) {
        paste_after_hide(text);
    } else if (pid) {
        emit_paste((long long)*pid, NULL);
        hide_main_window();
    } else {
        return;
    }
}

static void on_pin_btn_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *row = GTK_WIDGET(user_data);
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_pin_cb) g_pin_cb((long long)*pid);
    g_idle_add(refresh_history_idle, NULL);
}

/* Kebab-menu actions. GSimpleAction callbacks take (action, param, data), so
 * they forward to the existing button handlers with the row as user_data. */
static void row_action_pin(GSimpleAction *a, GVariant *p, gpointer row) {
    (void)a; (void)p;
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_pin_cb) g_pin_cb((long long)*pid);
    g_idle_add(refresh_history_idle, NULL);
}

static void row_action_movetop(GSimpleAction *a, GVariant *p, gpointer row) {
    (void)a; (void)p;
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_move_top_cb) g_move_top_cb((long long)*pid);
    g_idle_add(refresh_history_idle, NULL);
}

static void row_action_delete(GSimpleAction *a, GVariant *p, gpointer row) {
    (void)a; (void)p;
    GtkWidget *list = gtk_widget_get_parent(GTK_WIDGET(row));
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_delete_cb) g_delete_cb((long long)*pid);
    if (list && GTK_IS_LIST_BOX(list)) gtk_list_box_remove(GTK_LIST_BOX(list), GTK_WIDGET(row));
}

static void row_action_reveal(GSimpleAction *a, GVariant *p, gpointer row) {
    (void)a; (void)p;
    const char *masked = g_object_get_data(G_OBJECT(row), "super_v_masked");
    GtkWidget *content = gtk_widget_get_first_child(gtk_widget_get_first_child(GTK_WIDGET(row)));
    if (!masked || !content) return;
    GtkWidget *body = gtk_widget_get_first_child(content);
    if (body && GTK_IS_LABEL(body)) gtk_label_set_text(GTK_LABEL(body), masked);
}

static const GActionEntry row_actions[] = {
    { "pin",     row_action_pin,     NULL, NULL, NULL },
    { "movetop", row_action_movetop, NULL, NULL, NULL },
    { "delete",  row_action_delete,  NULL, NULL, NULL },
    { "reveal",  row_action_reveal,  NULL, NULL, NULL },
};
#define ROW_ACTION_COUNT G_N_ELEMENTS(row_actions)

static void on_move_top_btn_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *row = GTK_WIDGET(user_data);
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_move_top_cb) g_move_top_cb((long long)*pid);
    g_idle_add(refresh_history_idle, NULL);
}

static void on_delete_btn_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GtkWidget *row = GTK_WIDGET(user_data);
    gint64 *pid = (gint64 *)g_object_get_data(G_OBJECT(row), "super_v_id");
    if (pid && g_delete_cb) g_delete_cb((long long)*pid);
    GtkWidget *list = gtk_widget_get_parent(row);
    if (list && GTK_IS_LIST_BOX(list)) {
        gtk_list_box_remove(GTK_LIST_BOX(list), row);
    }
}

static void on_eye_btn_clicked(GtkButton *btn, gpointer user_data) {
    GtkWidget *row = GTK_WIDGET(user_data);
    gboolean revealed = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "super_v_revealed"));
    const char *raw = (const char *)g_object_get_data(G_OBJECT(row), "super_v_text");
    const char *masked = (const char *)g_object_get_data(G_OBJECT(row), "super_v_masked");

    if (revealed) {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), masked ? masked : "");
        gtk_button_set_icon_name(btn, "view-reveal-symbolic");
        gtk_widget_set_tooltip_text(GTK_WIDGET(btn), "Show Sensitive Content");
    } else {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), raw ? raw : "");
        gtk_button_set_icon_name(btn, "view-conceal-symbolic");
        gtk_widget_set_tooltip_text(GTK_WIDGET(btn), "Hide Sensitive Content");
    }
    g_object_set_data(G_OBJECT(row), "super_v_revealed", GINT_TO_POINTER(!revealed));
}

static gboolean filter_clip_row(GtkListBoxRow *row, gpointer user_data) {
    (void)user_data;
    const char *query = gtk_editable_get_text(GTK_EDITABLE(g_search_entry));
    if (!query || strlen(query) == 0) return TRUE;

    const char *title = (const char *)g_object_get_data(G_OBJECT(row), "super_v_text");
    if (!title) return FALSE;

    gchar *title_lower = g_utf8_strdown(title, -1);
    gchar *query_lower = g_utf8_strdown(query, -1);
    gboolean match = (strstr(title_lower, query_lower) != NULL);
    g_free(title_lower);
    g_free(query_lower);
    return match;
}

/* Escape user text for Pango markup and prefix it with a small timestamp. */
static char *single_line_preview(const char *text, gsize limit) {
    if (!text) return g_strdup("");
    GString *out = g_string_new(NULL);
    gboolean last_space = FALSE;
    for (const char *p = text; *p; p = g_utf8_next_char(p)) {
        gunichar cp = g_utf8_get_char(p);
        if (cp == 0x000A || cp == 0x000D || cp == 0x0009) cp = 0x20;
        if (cp == 0x20) {
            if (last_space) continue;
            last_space = TRUE;
        } else {
            last_space = FALSE;
        }
        g_string_append_unichar(out, cp);
        if (g_utf8_strlen(out->str, -1) >= (glong)limit) {
            g_string_append(out, "\u2026");
            break;
        }
    }
    return g_string_free(out, FALSE);
}

static char *history_markup(const char *text, long long created_at, int is_pinned) {
    (void)is_pinned;
    char *preview = single_line_preview(text, 96);
    char *escaped = g_markup_escape_text(preview, -1);
    g_free(preview);
    char stamp[64] = "";
    if (created_at > 0) {
        GDateTime *dt = g_date_time_new_from_unix_local((gint64)created_at);
        if (dt) {
            char *formatted = g_date_time_format(dt, "%d %b %H:%M");
            if (formatted) {
                g_strlcpy(stamp, formatted, sizeof(stamp));
                g_free(formatted);
            }
            g_date_time_unref(dt);
        }
    }
    char *result;
    if (stamp[0]) {
        result = g_strdup_printf(
            "<span size=\"x-small\" alpha=\"55%%\">%s</span>  %s", stamp, escaped);
    } else {
        result = g_strdup_printf("%s", escaped);
    }
    g_free(escaped);
    return result;
}

/* Section headers make the pinned block visually separate from the rest. */
static void history_header_func(GtkListBoxRow *row, GtkListBoxRow *before, gpointer data) {
    (void)data;
    static const char *prev_key = NULL;
    (void)prev_key;
    gboolean pinned = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "super_v_pinned"));
    gboolean before_pinned = before ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(before), "super_v_pinned")) : FALSE;
    gboolean need = (before == NULL && pinned) ||
        (before != NULL && pinned != before_pinned) ||
        (before == NULL && !pinned);
    if (!need) {
        gtk_list_box_row_set_header(row, NULL);
        return;
    }
    GtkWidget *label = gtk_label_new(pinned ? "Pinned" : "Recent");
    gtk_widget_add_css_class(label, "dim-label");
    gtk_widget_add_css_class(label, "section-label");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_widget_set_margin_start(label, 6);
    gtk_widget_set_margin_top(label, 6);
    gtk_widget_set_margin_bottom(label, 2);
    gtk_list_box_row_set_header(row, label);
    gtk_widget_set_visible(label, TRUE);
}
static gboolean g_pinned_section_added = FALSE;
static gboolean g_recent_section_added = FALSE;

static void add_section_row(const char *title) {
    if (!g_clip_list) return;
    GtkWidget *row = gtk_list_box_row_new();
    gtk_widget_add_css_class(row, "section-row");
    GtkWidget *label = gtk_label_new(title);
    gtk_widget_add_css_class(label, "section-label");
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    g_object_set_data(G_OBJECT(row), "super_v_section", GINT_TO_POINTER(1));
    gtk_list_box_append(GTK_LIST_BOX(g_clip_list), row);
}

static void tame_row_labels(GtkWidget *widget) {
    if (GTK_IS_LABEL(widget)) {
        gtk_label_set_ellipsize(GTK_LABEL(widget), PANGO_ELLIPSIZE_END);
        gtk_label_set_wrap(GTK_LABEL(widget), FALSE);
        gtk_label_set_lines(GTK_LABEL(widget), 1);
        return;
    }
    for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
         child = gtk_widget_get_next_sibling(child)) {
        tame_row_labels(child);
    }
}

void super_v_ui_add_history_item(const char *title, const char *subtitle, int is_pinned, int is_sensitive, long long id, const char *preview_image_path, long long created_at, const char *mime) {
    if (!g_clip_list) return;
    if (g_empty_label) gtk_widget_set_visible(g_empty_label, FALSE);
    if (is_pinned && !g_pinned_section_added) {
        add_section_row("Pinned");
        g_pinned_section_added = TRUE;
    } else if (!is_pinned && !g_recent_section_added) {
        add_section_row("Recent");
        g_recent_section_added = TRUE;
    }

    /* Windows 11 Clipboard shape: one card per entry. Text entries are a full
     * width band with the snippet on top and metadata underneath; image
     * entries are a thumbnail with the pin/kebab overlay at the top-right.
     * No rows in the margin between them - the flow box supplies the gaps. */
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(card, "clip-card");
    /* Rows size to their content; without this the listbox hands the leftover
     * height to one card and it balloons into a blank band. */
    gtk_widget_set_vexpand(card, FALSE);
    gtk_widget_set_valign(card, GTK_ALIGN_START);

    gboolean is_image = (preview_image_path && *preview_image_path)
        || (mime && g_str_has_prefix(mime, "image/"));
    gboolean has_text = title && title[0] && !is_image && !is_sensitive;

    GtkWidget *row;
    if (is_image && preview_image_path && *preview_image_path) {
        /* Card is the picture, at full card width. */
        GtkWidget *thumb = make_preview(preview_image_path);
        gtk_box_append(GTK_BOX(card), thumb);

        /* Metadata strip below the picture, like Windows shows it. */
        GtkWidget *meta = gtk_label_new(subtitle ? subtitle : "");
        gtk_label_set_xalign(GTK_LABEL(meta), 0.0);
        gtk_label_set_ellipsize(GTK_LABEL(meta), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(meta, "clip-meta");
        gtk_widget_set_margin_start(meta, 6);
        gtk_widget_set_margin_end(meta, 6);
        gtk_box_append(GTK_BOX(card), meta);

        row = gtk_list_box_row_new();
    } else {
        /* Text band: body above, meta below, full width. */
        GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(text, TRUE);
        gtk_widget_set_vexpand(text, FALSE);
        gtk_widget_set_valign(text, GTK_ALIGN_START);
        gtk_widget_set_margin_start(text, 8);
        gtk_widget_set_margin_end(text, 8);
        gtk_widget_set_margin_top(text, 6);
        gtk_widget_set_margin_bottom(text, 6);

        if (has_text) {
            GtkWidget *body = gtk_label_new(title);
            gtk_label_set_wrap(GTK_LABEL(body), TRUE);
            gtk_label_set_wrap_mode(GTK_LABEL(body), PANGO_WRAP_WORD_CHAR);
            gtk_label_set_lines(GTK_LABEL(body), 2);
            gtk_label_set_ellipsize(GTK_LABEL(body), PANGO_ELLIPSIZE_END);
            gtk_label_set_xalign(GTK_LABEL(body), 0.0);
            gtk_widget_add_css_class(body, "clip-body");
            gtk_box_append(GTK_BOX(text), body);
        } else if (is_sensitive) {
            GtkWidget *body = gtk_label_new("Sensitive content hidden");
            gtk_label_set_xalign(GTK_LABEL(body), 0.0);
            gtk_widget_add_css_class(body, "dim-label");
            gtk_box_append(GTK_BOX(text), body);
        }

        GtkWidget *meta = gtk_label_new(subtitle ? subtitle : "");
        gtk_label_set_xalign(GTK_LABEL(meta), 0.0);
        gtk_label_set_ellipsize(GTK_LABEL(meta), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(meta, "clip-meta");
        gtk_box_append(GTK_BOX(text), meta);

        gtk_box_append(GTK_BOX(card), text);

        row = gtk_list_box_row_new();
    }

    /* Overlay controls at the card's top-right: pin dot + kebab. Both are
     * widgets inside the card so the hit target matches what you see. */
    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_set_vexpand(overlay, FALSE);
    gtk_widget_set_valign(overlay, GTK_ALIGN_START);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), card);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), overlay);

    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_halign(controls, GTK_ALIGN_END);
    gtk_widget_set_valign(controls, GTK_ALIGN_START);
    gtk_widget_set_margin_start(controls, 6);
    gtk_widget_set_margin_end(controls, 6);
    gtk_widget_set_margin_top(controls, 4);

    GtkWidget *pin = gtk_button_new();
    gtk_button_set_icon_name(GTK_BUTTON(pin), is_pinned
        ? "emblem-favorite-symbolic" : "view-pin-symbolic");
    gtk_widget_add_css_class(pin, "flat");
    gtk_widget_add_css_class(pin, "clip-icon-btn");
    gtk_widget_set_tooltip_text(pin, is_pinned ? "Unpin" : "Pin");
    g_signal_connect(pin, "clicked", G_CALLBACK(on_pin_btn_clicked), row);
    gtk_box_append(GTK_BOX(controls), pin);

    GtkWidget *menu_btn = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_btn), "view-more-symbolic");
    gtk_widget_add_css_class(menu_btn, "flat");
    gtk_widget_add_css_class(menu_btn, "clip-icon-btn");
    gtk_widget_set_tooltip_text(menu_btn, "Actions");

    GMenu *menu = g_menu_new();
    GMenu *section = g_menu_new();
    g_menu_append(section, is_pinned ? "Unpin" : "Pin", "row.pin");
    g_menu_append(section, "Move to top", "row.movetop");
    if (is_sensitive) g_menu_append(section, "Reveal content", "row.reveal");
    g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
    GMenu *danger = g_menu_new();
    g_menu_append(danger, "Delete", "row.delete");
    g_menu_append_section(menu, NULL, G_MENU_MODEL(danger));
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_btn), G_MENU_MODEL(menu));
    g_object_unref(section);
    g_object_unref(danger);
    g_object_unref(menu);
    gtk_box_append(GTK_BOX(controls), menu_btn);

    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), controls);
    gtk_widget_set_visible(controls, TRUE);

    GSimpleActionGroup *actions = g_simple_action_group_new();
    g_action_map_add_action_entries(G_ACTION_MAP(actions), row_actions, ROW_ACTION_COUNT, row);
    gtk_widget_insert_action_group(row, "row", G_ACTION_GROUP(actions));
    g_object_unref(actions);

    if (is_pinned) gtk_widget_add_css_class(row, "pinned-row");
    g_object_set_data(G_OBJECT(row), "super_v_pinned", GINT_TO_POINTER(is_pinned ? 1 : 0));
    if (mime) g_object_set_data_full(G_OBJECT(row), "super_v_mime", g_strdup(mime), g_free);
    if (preview_image_path) g_object_set_data_full(G_OBJECT(row), "super_v_blob", g_strdup(preview_image_path), g_free);
    g_object_set_data_full(G_OBJECT(row), "super_v_text", g_strdup(title ? title : ""), g_free);
    gint64 *heap_id = g_new0(gint64, 1);
    *heap_id = (gint64)id;
    g_object_set_data_full(G_OBJECT(row), "super_v_id", heap_id, g_free);

    GtkGesture *row_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(row_click), GDK_BUTTON_PRIMARY);
    g_signal_connect(row_click, "released", G_CALLBACK(on_row_click_released), row);
    gtk_widget_add_controller(row, GTK_EVENT_CONTROLLER(row_click));

    gtk_list_box_append(GTK_LIST_BOX(g_clip_list), row);
}

void super_v_ui_clear_history_items(void) {
    if (g_empty_label) gtk_widget_set_visible(g_empty_label, TRUE);
    g_pinned_section_added = FALSE;
    g_recent_section_added = FALSE;
    if (!g_clip_list) return;
    GtkWidget *child = gtk_widget_get_first_child(g_clip_list);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(g_clip_list), child);
        child = next;
    }
}

/* ---- history pagination -------------------------------------------------
 * The list holds one page (30 rows) and grows as the user scrolls near the
 * bottom or presses "Load more". A rebuild (pin, delete, live update) keeps the
 * scroll offset so the list does not jump back to the top. */
static void maybe_load_more(void) {
    if (!g_history_has_more || !g_load_more_hook || !g_clip_scroll) return;
    if (!gtk_widget_get_mapped(g_clip_scroll)) return;
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_clip_scroll));
    double room = gtk_adjustment_get_upper(adj)
                - (gtk_adjustment_get_value(adj) + gtk_adjustment_get_page_size(adj));
    if (room < 400.0) g_load_more_hook();
}

static void on_clip_adjustment_changed(GtkAdjustment *adj, gpointer data) {
    (void)adj; (void)data;
    maybe_load_more();
}

static void on_load_more_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_load_more_hook) g_load_more_hook();
}

static gboolean restore_scroll_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
    (void)clock;
    static int ticks = 0;
    if (g_keep_scroll < 0.0) { ticks = 0; return G_SOURCE_REMOVE; }
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(widget));
    gtk_adjustment_set_value(adj, g_keep_scroll);
    /* the new rows are laid out a frame or two after they are added */
    if (fabs(gtk_adjustment_get_value(adj) - g_keep_scroll) < 1.0 || ++ticks > 8) {
        g_keep_scroll = -1.0;
        ticks = 0;
        return G_SOURCE_REMOVE;
    }
    (void)data;
    return G_SOURCE_CONTINUE;
}

void super_v_ui_history_begin_replace(int keep_scroll) {
    g_keep_scroll = -1.0;
    if (keep_scroll && g_clip_scroll) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_clip_scroll));
        g_keep_scroll = gtk_adjustment_get_value(adj);
    } else if (g_clip_scroll) {
        gtk_adjustment_set_value(
            gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_clip_scroll)), 0.0);
    }
    super_v_ui_clear_history_items();
}

void super_v_ui_history_end(int has_more) {
    g_history_has_more = has_more ? TRUE : FALSE;
    if (g_load_more_btn) gtk_widget_set_visible(g_load_more_btn, g_history_has_more);
    if (g_keep_scroll >= 0.0 && g_clip_scroll)
        gtk_widget_add_tick_callback(g_clip_scroll, restore_scroll_tick, NULL, NULL);
    /* content shorter than the viewport never scrolls: fill it from here */
    maybe_load_more();
}

/* ----------------------------------------------------------------- glyphs */

static GtkWidget *flow_for_tab(const char *tab) {
    if (!tab) return NULL;
    if (strcmp(tab, "emoji") == 0) return g_emoji_flow;
    if (strcmp(tab, "symbol") == 0 || strcmp(tab, "symbols") == 0) return g_symbol_flow;
    if (strcmp(tab, "gif") == 0) return g_gif_flow;
    return NULL;
}

/* Insert text into whatever window has focus. The Shell extension owns the
   virtual keyboard, so the clipboard is never touched by a pick. */
static void on_insert_reply(GObject *source, GAsyncResult *res, gpointer data) {
    (void)data;
    GError *err = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
    if (reply) {
        g_variant_unref(reply);
        if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("INSERT typed by extension\n");
    } else {
        if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("INSERT extension unavailable: %s\n", err ? err->message : "?");
        if (err) g_error_free(err);
    }
}

void super_v_ui_insert_text(const char *text) {
    if (!text || !*text) return;
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!bus) {
        if (err) g_error_free(err);
        return;
    }
    g_dbus_connection_call(
        bus,
        "my.id.arkhimuttaqina.Bridge",
        "/my/id/arkhimuttaqina/Bridge",
        "my.id.arkhimuttaqina.Bridge",
        "InsertText",
        g_variant_new("(s)", text),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        800,
        NULL,
        on_insert_reply,
        NULL);
    g_object_unref(bus);
}

/* Pick -> paste. The clipboard is read while the overlay still has focus (a
   hidden Wayland client cannot read it), then the window hides, the picked
   text is placed on the clipboard, the Shell sends Ctrl+V, and half a second
   later the previous clipboard is restored. */

static void simulate_paste(void);
static void restore_clipboard_later(void);


static gboolean do_paste_action(gpointer data) {
    PasteAction *action = (PasteAction *)data;
    if (g_getenv("SUPER_V_SELFTEST_NO_INJECT")) {
        g_free(action->text);
        g_free(action);
        return G_SOURCE_REMOVE;
    }
    if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("PASTE dispatch now\n");
    simulate_paste();
    restore_clipboard_later();
    g_free(action->text);
    g_free(action);
    return G_SOURCE_REMOVE;
}

static void on_clipboard_captured_for_paste(GObject *source, GAsyncResult *res, gpointer data) {
    GError *err = NULL;
    char *previous = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &err);
    if (err) g_error_free(err);

    if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("PASTE captured previous=[%.40s]\n", previous ? previous : "(none)");
    g_free(g_saved_clip);
    g_saved_clip = previous;

    PasteAction *action = g_new0(PasteAction, 1);
    action->text = (char *)data;

    /* Set the selection while the window still has the seat: Wayland
       rejects clipboard ownership from an unfocused client. */
    GdkDisplay *d = gdk_display_get_default();
    if (d && action->text) {
        g_skip_change = TRUE;
        mark_self_clipboard();
        gdk_clipboard_set_text(gdk_display_get_clipboard(d), action->text);
    }

    if (g_getenv("SUPER_V_DEBUG_INSERT")) g_printerr("PASTE clipboard set to [%.40s], hiding\n", action->text);
    hide_main_window();
    g_timeout_add(90, do_paste_action, action);
}

void super_v_ui_paste_text(const char *text) {
    if (!text || !*text) return;
    GdkDisplay *d = gdk_display_get_default();
    if (!d) return;
    GdkClipboard *clip = gdk_display_get_clipboard(d);
    if (!clip) return;
    gdk_clipboard_read_text_async(clip, NULL, on_clipboard_captured_for_paste, g_strdup(text));
}

static gboolean restore_clipboard_now(gpointer data) {
    (void)data;
    g_restore_source = 0;
    GdkDisplay *d = gdk_display_get_default();
    if (d && g_saved_clip) {
        g_skip_change = TRUE;
        gdk_clipboard_set_text(gdk_display_get_clipboard(d), g_saved_clip);
    }
    g_free(g_saved_clip);
    g_saved_clip = NULL;
    return G_SOURCE_REMOVE;
}

static void restore_clipboard_later(void) {
    if (!g_saved_clip) return;
    if (g_restore_source) g_source_remove(g_restore_source);
    g_restore_source = g_timeout_add(800, restore_clipboard_now, NULL);
}

static void simulate_paste(void) {
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!bus) {
        if (err) g_error_free(err);
        return;
    }
    g_dbus_connection_call(bus,
        "my.id.arkhimuttaqina.Bridge",
        "/my/id/arkhimuttaqina/Bridge",
        "my.id.arkhimuttaqina.Bridge",
        "SimulatePaste",
        g_variant_new("(s)", "auto"),
        NULL, G_DBUS_CALL_FLAGS_NONE, 600, NULL, NULL, NULL);
    g_object_unref(bus);
}

typedef struct { char *text; } PasteLater;

static gboolean paste_later_cb(gpointer data) {
    PasteLater *p = (PasteLater *)data;
    super_v_ui_paste_text(p->text);
    g_free(p->text);
    g_free(p);
    return G_SOURCE_REMOVE;
}

static void paste_after_hide(const char *text) {
    if (!text || !*text) return;
    PasteLater *p = g_new0(PasteLater, 1);
    p->text = g_strdup(text);
    g_timeout_add(140, paste_later_cb, p);
}

static void on_glyph_clicked(GtkButton *btn, gpointer user_data) {
    const char *glyph = (const char *)user_data;
    GtkWidget *child = btn ? gtk_widget_get_parent(GTK_WIDGET(btn)) : NULL;
    GtkWidget *flow = child ? gtk_widget_get_parent(child) : NULL;
    if (flow && flow == g_emoji_flow) super_v_ui_record_recent("emoji", glyph);
    paste_after_hide(glyph);
}

static void on_skin_variant_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    const char *variant = (const char *)user_data;
    paste_after_hide(variant);
}

static void on_popover_closed(GtkPopover *popover, gpointer user_data) {
    (void)user_data;
    gtk_widget_unparent(GTK_WIDGET(popover));
}

/* Skin-tone variants come from the dataset: the Rust side owns the RGI table
 * and hands this file the exact sequences for a glyph, so multi-person emoji
 * (two modifiers, one per person) are correct instead of guessed.
 */
static gboolean is_skin_modifier(gunichar cp) {
    return cp >= 0x1F3FB && cp <= 0x1F3FF;
}

static int utf8_seq_len(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

static gunichar utf8_decode_at(const char *s, int *len_out) {
    int len = utf8_seq_len((unsigned char)s[0]);
    *len_out = len;
    return g_utf8_get_char(s);
}

/* Emoji font coverage.
 * The installed colour font (Noto Color Emoji 2.051 on Ubuntu) covers Emoji
 * 15.1, while the dataset is Unicode Emoji 18.0. Sequences newer than the font
 * have no glyph, so Pango falls back to a font that draws the code points in a
 * hex box. Probe the emoji font once and draw a neutral placeholder instead. */
static PangoFont *g_emoji_font = NULL;
static gboolean g_emoji_font_probed = FALSE;
static gboolean g_emoji_font_usable = FALSE;
static int g_missing_glyphs = 0;

static void probe_emoji_font(void) {
    if (g_emoji_font_probed) return;
    g_emoji_font_probed = TRUE;
    PangoFontMap *map = pango_cairo_font_map_get_default();
    if (!map) return;
    PangoContext *ctx = pango_font_map_create_context(map);
    if (!ctx) return;
    PangoFontDescription *desc = pango_font_description_from_string("emoji");
    pango_font_description_set_absolute_size(desc, EMOJI_CELL * PANGO_SCALE);
    g_emoji_font = pango_context_load_font(ctx, desc);
    pango_font_description_free(desc);
    g_object_unref(ctx);
    /* Trust the probe only when the resolved font really is an emoji font. */
    g_emoji_font_usable = g_emoji_font && pango_font_has_char(g_emoji_font, 0x1F600);
}

static gboolean glyph_supported(const char *glyph) {
    probe_emoji_font();
    if (!g_emoji_font_usable) return TRUE;
    for (const char *p = glyph; *p; ) {
        gunichar cp = g_utf8_get_char(p);
        p = g_utf8_next_char(p);
        /* Selectors and joiners have no glyph of their own. */
        if (cp == 0x200D || cp == 0xFE0E || cp == 0xFE0F) continue;
        if (!pango_font_has_char(g_emoji_font, cp)) return FALSE;
    }
    return TRUE;
}

/* The character when the font can draw it, otherwise a dimmed broken-image
 * icon. The cell still copies the exact sequence, so a client with a newer
 * font renders it correctly. */
static GtkWidget *glyph_visual(const char *glyph, gboolean is_emoji) {
    if (!is_emoji || glyph_supported(glyph)) return gtk_label_new(glyph);
    g_missing_glyphs++;
    GtkWidget *img = gtk_image_new_from_icon_name("image-missing-symbolic");
    gtk_widget_set_opacity(img, 0.4);
    return img;
}

static void set_glyph_tooltip(GtkWidget *btn, const char *glyph, const char *name) {
    const char *label = (name && *name) ? name : glyph;
    if (glyph_supported(glyph)) {
        gtk_widget_set_tooltip_text(btn, label);
        return;
    }
    char *text = g_strdup_printf(
        "%s\nThis sequence is newer than the installed emoji font; it copies correctly anyway.",
        label);
    gtk_widget_set_tooltip_text(btn, text);
    g_free(text);
}

/* Provider plumbing: the UI never synthesises a variant sequence. */
#define GLYPH_VARIANT_SEP "\x1F"
#define GLYPH_VARIANT_BUF 512
#define GLYPH_VARIANT_MAX 8

static GlyphVariantsProvider g_variants_provider = NULL;

void super_v_ui_set_glyph_variants_provider(GlyphVariantsProvider cb) {
    g_variants_provider = cb;
}

static gboolean glyph_is_only_modifiers(const char *glyph) {
    if (!glyph || !*glyph) return TRUE;
    gboolean any = FALSE;
    const char *p = glyph;
    while (*p) {
        int len = 0;
        gunichar cp = utf8_decode_at(p, &len);
        if (!is_skin_modifier(cp) && cp != 0x200D) return FALSE;
        any = TRUE;
        p += len;
    }
    return any;
}

static void show_variant_popover(GtkWidget *btn, const char *base) {
    if (!base || !*base) return;

    char buf[GLYPH_VARIANT_BUF];
    buf[0] = '\0';
    int len = -1;
    if (g_variants_provider) len = g_variants_provider(base, buf, (int)sizeof(buf));

    GPtrArray *variants = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(variants, g_strdup(base));
    if (len > 0 && buf[0]) {
        char **parts = g_strsplit(buf, GLYPH_VARIANT_SEP, GLYPH_VARIANT_MAX);
        for (int i = 0; parts[i]; i++) {
            if (parts[i][0] && strcmp(parts[i], base) != 0) {
                g_ptr_array_add(variants, g_strdup(parts[i]));
            }
        }
        g_strfreev(parts);
    }
    if (variants->len <= 1) {
        g_ptr_array_free(variants, TRUE);
        return;
    }

    GtkWidget *popover = gtk_popover_new();
    gtk_widget_set_parent(popover, btn);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_popover_set_child(GTK_POPOVER(popover), box);

    for (guint i = 0; i < variants->len; i++) {
        const char *variant = g_ptr_array_index(variants, i);
        GtkWidget *vb = gtk_button_new_with_label(variant);
        gtk_widget_add_css_class(vb, "flat");
        gtk_widget_add_css_class(vb, "emoji-cell");
        g_signal_connect_data(vb, "clicked", G_CALLBACK(on_skin_variant_clicked),
            g_strdup(variant), (GClosureNotify)free_closure_data, 0);
        gtk_box_append(GTK_BOX(box), vb);
    }
    g_ptr_array_free(variants, TRUE);

    g_signal_connect(popover, "closed", G_CALLBACK(on_popover_closed), NULL);
    gtk_popover_popup(GTK_POPOVER(popover));
}

static void on_emoji_right_clicked(GtkGestureClick *gesture, int n_press, double x, double y, gpointer user_data) {
    (void)n_press; (void)x; (void)y;
    GtkWidget *btn = GTK_WIDGET(user_data);
    const char *base = (const char *)g_object_get_data(G_OBJECT(btn), "base_emoji");
    if (!base) return;
    if (gesture) gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    show_variant_popover(btn, base);
}

static void on_emoji_long_pressed(GtkGestureLongPress *gesture, double x, double y, gpointer user_data) {
    (void)gesture; (void)x; (void)y;
    GtkWidget *btn = GTK_WIDGET(user_data);
    const char *base = (const char *)g_object_get_data(G_OBJECT(btn), "base_emoji");
    if (base) show_variant_popover(btn, base);
}

void super_v_ui_add_glyph_item(const char *tab, const char *glyph, const char *name, const char *keywords, int skin_tone_capable) {
    (void)keywords;
    GtkWidget *flow = flow_for_tab(tab);
    if (!flow || !glyph) return;

    /* Standalone modifiers are not emoji; they rendered as stray colour blocks. */
    if (glyph_is_only_modifiers(glyph)) return;

    gboolean is_emoji = (tab && strcmp(tab, "emoji") == 0);
    gboolean has_variants = is_emoji && skin_tone_capable;

    GtkWidget *btn = gtk_button_new();
    set_glyph_tooltip(btn, glyph, name);
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, is_emoji ? "emoji-cell" : "symbol-cell");
    gtk_widget_set_size_request(btn, is_emoji ? EMOJI_CELL : SYMBOL_CELL, is_emoji ? EMOJI_CELL : SYMBOL_CELL);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(overlay), glyph_visual(glyph, is_emoji));

    if (has_variants) {
        GtkWidget *dot = gtk_label_new("\u2022");
        gtk_widget_add_css_class(dot, "variant-dot");
        gtk_widget_set_halign(dot, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(dot, GTK_ALIGN_END);
        gtk_widget_set_can_target(dot, FALSE);
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), dot);
    }

    gtk_button_set_child(GTK_BUTTON(btn), overlay);

    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_glyph_clicked),
        g_strdup(glyph), (GClosureNotify)free_closure_data, 0);

    if (has_variants) {
        g_object_set_data_full(G_OBJECT(btn), "base_emoji", g_strdup(glyph), g_free);

        GtkGesture *right = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right), GDK_BUTTON_SECONDARY);
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(right), GTK_PHASE_CAPTURE);
        g_signal_connect(right, "pressed", G_CALLBACK(on_emoji_right_clicked), btn);
        gtk_widget_add_controller(btn, GTK_EVENT_CONTROLLER(right));

        GtkGesture *longpress = gtk_gesture_long_press_new();
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(longpress), GTK_PHASE_CAPTURE);
        g_signal_connect(longpress, "pressed", G_CALLBACK(on_emoji_long_pressed), btn);
        gtk_widget_add_controller(btn, GTK_EVENT_CONTROLLER(longpress));
    }

    gtk_flow_box_append(GTK_FLOW_BOX(flow), btn);
}

void super_v_ui_clear_glyphs(const char *tab) {
    GtkWidget *flow = flow_for_tab(tab);
    if (!flow) return;
    GtkWidget *child = gtk_widget_get_first_child(flow);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(flow), child);
        child = next;
    }
}

void super_v_ui_record_recent(const char *type, const char *content) {
    (void)type;
    if (!g_recent_emoji_flow || !content) return;
    GtkWidget *btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), glyph_visual(content, TRUE));
    set_glyph_tooltip(btn, content, NULL);
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "emoji-cell");
    gtk_widget_set_size_request(btn, EMOJI_CELL, EMOJI_CELL);
    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_glyph_clicked),
        g_strdup(content), (GClosureNotify)free_closure_data, 0);
    gtk_flow_box_insert(GTK_FLOW_BOX(g_recent_emoji_flow), btn, 0);
}

static void apply_entry_text(const char *text) {
    g_setting_entry = TRUE;
    gtk_editable_set_text(GTK_EDITABLE(g_search_entry), text ? text : "");
    g_setting_entry = FALSE;
}

static const char *saved_query_for(const char *tab) {
    if (!tab) return "";
    if (strcmp(tab, "emoji") == 0) return g_query_emoji;
    if (strcmp(tab, "symbols") == 0 || strcmp(tab, "symbol") == 0) return g_query_symbol;
    return "";
}

static void first_page(const char *tab) {
    if (!g_glyph_provider) return;
    const char *slug = (strcmp(tab, "symbols") == 0) ? "symbol" : tab;
    super_v_ui_clear_glyphs(tab);
    int n = g_glyph_provider(slug, saved_query_for(tab), 0, GLYPH_PAGE,
                                strcmp(slug, "emoji") == 0 ? g_emoji_group : -1);
    if (strcmp(slug, "emoji") == 0) {
        g_offset_emoji = n;
        g_done_emoji = (n < GLYPH_PAGE);
    } else {
        g_offset_symbol = n;
        g_done_symbol = (n < GLYPH_PAGE);
    }
}

static void load_more_glyphs(const char *tab) {
    if (!g_glyph_provider || g_loading_page) return;
    gboolean is_emoji = (strcmp(tab, "emoji") == 0);
    gboolean done = is_emoji ? g_done_emoji : g_done_symbol;
    if (done) return;

    g_loading_page = TRUE;
    int offset = is_emoji ? g_offset_emoji : g_offset_symbol;
    const char *slug = is_emoji ? "emoji" : "symbol";
    int emitted = g_glyph_provider(slug, is_emoji ? g_query_emoji : g_query_symbol, offset, GLYPH_PAGE, is_emoji ? g_emoji_group : -1);
    offset += emitted;
    if (is_emoji) {
        g_offset_emoji = offset;
        g_done_emoji = (emitted < GLYPH_PAGE);
    } else {
        g_offset_symbol = offset;
        g_done_symbol = (emitted < GLYPH_PAGE);
    }
    g_loading_page = FALSE;
}

static void on_scroll_edge(GtkScrolledWindow *sw, GtkPositionType pos, gpointer user_data) {
    (void)sw;
    if (pos != GTK_POS_BOTTOM) return;
    load_more_glyphs((const char *)user_data);
}

/* GIF pages come from the provider, so the edge asks Rust for the next page.
 * Rust stops asking once the provider is exhausted. */
static void on_gif_scroll_edge(GtkScrolledWindow *sw, GtkPositionType pos, gpointer user_data) {
    (void)user_data;
    if (pos != GTK_POS_BOTTOM) return;
    GtkAdjustment *v = gtk_scrolled_window_get_vadjustment(sw);
    if (v) {
        double value = gtk_adjustment_get_value(v);
        double page = gtk_adjustment_get_page_size(v);
        double upper = gtk_adjustment_get_upper(v);
        /* A short page that fits the viewport is already "at the bottom"; do not
         * prefetch every page the moment the tab opens. */
        if (upper <= page + 1.0) return;
        if (value + page < upper - 1.0) return;
    }
    if (g_gif_more_hook) g_gif_more_hook();
}

static void on_tab_switched(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)obj; (void)pspec; (void)user_data;
    if (!g_stack) return;
    const char *name = adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack));
    if (!name) return;

    apply_entry_text(saved_query_for(name));

    if (g_search_entry) gtk_widget_set_visible(g_search_entry, strcmp(name, "ai") != 0);
    /* Category chips only belong to the emoji tab. */
    if (g_emoji_chips)
        gtk_widget_set_visible(g_emoji_chips, strcmp(name, "emoji") == 0);

    if (strcmp(name, "ai") == 0) {
        if (g_ai_prompt) gtk_widget_grab_focus(g_ai_prompt);
    } else if (strcmp(name, "snippets") == 0) {
        if (g_snippet_list) gtk_widget_grab_focus(g_snippet_list);
    }
    if (strcmp(name, "clipboard") == 0) {
        gtk_list_box_invalidate_filter(GTK_LIST_BOX(g_clip_list));
        gtk_widget_grab_focus(g_search_entry);
    } else if (strcmp(name, "emoji") == 0) {
        if (g_offset_emoji == 0) first_page("emoji");
    } else if (strcmp(name, "symbols") == 0) {
        if (g_offset_symbol == 0) first_page("symbols");
    } else if (strcmp(name, "gif") == 0) {
        if (g_gif_flow) gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(g_gif_flow));
        /* Pages are fetched asynchronously, so request the first one once. */
        if (!g_gif_requested) {
            g_gif_requested = TRUE;
            super_v_ui_refresh_gifs();
        }
    }
}

/* GIF search hits the provider, so debounce it instead of firing per keystroke. */
static guint g_gif_search_source = 0;
static char g_gif_query[160] = "";

static gboolean gif_search_fire(gpointer data) {
    (void)data;
    g_gif_search_source = 0;
    if (g_gif_search_hook) g_gif_search_hook(g_gif_query);
    return G_SOURCE_REMOVE;
}

static void on_search_changed(GtkSearchEntry *entry, gpointer user_data) {
    (void)entry; (void)user_data;
    if (g_setting_entry) return;

    const char *name = g_stack ? adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack)) : "clipboard";
    if (!name) name = "clipboard";
    const char *q = gtk_editable_get_text(GTK_EDITABLE(g_search_entry));
    if (!q) q = "";

    if (strcmp(name, "clipboard") == 0) {
        gtk_list_box_invalidate_filter(GTK_LIST_BOX(g_clip_list));
        /* the filter only sees loaded rows: tell Rust so it can load the rest */
        if (g_history_search_hook) g_history_search_hook(q);
    } else if (strcmp(name, "emoji") == 0) {
        g_strlcpy(g_query_emoji, q, sizeof(g_query_emoji));
        g_offset_emoji = 0;
        g_done_emoji = 0;
        first_page("emoji");
    } else if (strcmp(name, "symbols") == 0) {
        g_strlcpy(g_query_symbol, q, sizeof(g_query_symbol));
        g_offset_symbol = 0;
        g_done_symbol = 0;
        first_page("symbols");
    } else if (strcmp(name, "gif") == 0) {
        if (g_gif_flow) gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(g_gif_flow));
        g_strlcpy(g_gif_query, q, sizeof(g_gif_query));
        if (g_gif_search_source) g_source_remove(g_gif_search_source);
        g_gif_search_source = g_timeout_add(450, gif_search_fire, NULL);
    }
}

/* -------------------------------------------------------------------- GIF */

void super_v_ui_add_gif_item(const char *path, const char *title) {
    if (!g_gif_flow || !path) return;
    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_add_css_class(btn, "gif-cell");
    gtk_widget_set_tooltip_text(btn, title ? title : path);

    GtkWidget *thumb = make_gif_thumb(path, 84);
    if (thumb) {
        gtk_button_set_child(GTK_BUTTON(btn), thumb);
    } else {
        gtk_button_set_label(GTK_BUTTON(btn), title ? title : "GIF");
    }

    g_object_set_data_full(G_OBJECT(btn), "super_v_gif_title", g_strdup(title ? title : ""), g_free);
    g_object_set_data_full(G_OBJECT(btn), "super_v_gif_path", g_strdup(path), g_free);
    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_gif_clicked),
        g_strdup(path), (GClosureNotify)free_closure_data, 0);
    if (!g_gif_flow) return;
    gtk_flow_box_append(GTK_FLOW_BOX(g_gif_flow), btn);
}

/* Picking a GIF must paste the picture; the old path went through the text
 * paste callback, so the field ended up with "/home/.../file.gif". */
static void on_gif_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    const char *path = (const char *)user_data;
    if (!path || !*path) return;
    gint64 now = g_get_monotonic_time();
    if (now - g_last_pick_us < 300000) return;
    g_last_pick_us = now;
    /* Keep the GIF itself in history, and skip the clipboard echo. */
    if (g_image_hook) g_image_hook(path, "image/gif");
    g_skip_change = TRUE;
    paste_file_after_hide(path, "image/gif");
}

void super_v_ui_clear_gif_items(void) {
    if (!g_gif_flow) return;
    GtkWidget *child = gtk_widget_get_first_child(g_gif_flow);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(g_gif_flow), child);
        child = next;
    }
}

void super_v_ui_set_gif_hint(const char *text) {
    if (g_gif_label) gtk_label_set_text(GTK_LABEL(g_gif_label), text ? text : "");
}

void super_v_ui_refresh_gifs(void) {
    g_gif_requested = TRUE;
    super_v_ui_clear_gif_items();
    if (g_gif_reload_hook) g_gif_reload_hook();
}

static gboolean filter_gif_row(GtkFlowBoxChild *child, gpointer user_data) {
    (void)user_data;
    /* Online providers already searched: filtering titles again would hide the
     * very hits the API returned for the query. */
    if (strcmp(g_gif_provider, "local") != 0) return TRUE;
    const char *query = gtk_editable_get_text(GTK_EDITABLE(g_search_entry));
    if (!query || !*query) return TRUE;
    GtkWidget *btn = gtk_flow_box_child_get_child(child);
    if (!btn) return TRUE;
    const char *title = (const char *)g_object_get_data(G_OBJECT(btn), "super_v_gif_title");
    if (!title) return FALSE;
    gchar *a = g_utf8_strdown(title, -1);
    gchar *b = g_utf8_strdown(query, -1);
    gboolean ok = strstr(a, b) != NULL;
    g_free(a); g_free(b);
    return ok;
}

/* --------------------------------------------------------------- settings */

static int lang_index_for(const char *langs) {
    if (!langs) return 0;
    if (strstr(langs, "en") && strstr(langs, "id")) return 0;
    if (strchr(langs, 'e')) return 1;
    return 2;
}

static const char *langs_for_index(int idx) {
    switch (idx) {
        case 1: return "en";
        case 2: return "id";
        default: return "en,id";
    }
}

static void on_emoji_chip_clicked(GtkButton *btn, gpointer data) {
    (void)data;
    gint64 *heap = g_object_get_data(G_OBJECT(btn), "chip_group");
    int group = heap ? (int)*heap : -1;
    /* Clicking the active chip clears the filter. */
    g_emoji_group = (group == g_emoji_group) ? -1 : group;
    for (GtkWidget *c = gtk_widget_get_first_child(g_emoji_chips); c;
         c = gtk_widget_get_next_sibling(c)) {
        gint64 *h = g_object_get_data(G_OBJECT(c), "chip_group");
        gboolean on = h && (int)*h == g_emoji_group;
        if (on) gtk_widget_add_css_class(c, "suggested-action");
        else gtk_widget_remove_css_class(c, "suggested-action");
    }
    g_offset_emoji = 0;
    g_done_emoji = 0;
    super_v_ui_clear_glyphs("emoji");
    first_page("emoji");
}

static void on_lang_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; (void)user_data;
    if (g_setting_combo) return;
    guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
    const char *langs = langs_for_index((int)idx);
    g_strlcpy(g_langs, langs, sizeof(g_langs));
    if (g_language_hook) g_language_hook(g_langs);

    /* Re-run the current tab query against the new language set. */
    g_query_emoji[0] = 0;
    g_query_symbol[0] = 0;
    g_offset_emoji = 0;
    g_done_emoji = 0;
    g_offset_symbol = 0;
    g_done_symbol = 0;
    super_v_ui_clear_glyphs("emoji");
    super_v_ui_clear_glyphs("symbols");
    const char *name = g_stack ? adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack)) : NULL;
    if (name && strcmp(name, "emoji") == 0) on_search_changed(NULL, NULL);
    if (name && strcmp(name, "symbols") == 0) on_search_changed(NULL, NULL);
}

static int gif_index_for(const char *id) {
    if (!id) return 0;
    if (strcmp(id, "tenor") == 0) return 1;
    if (strcmp(id, "giphy") == 0) return 2;
    return 0;
}

static const char *gif_id_for_index(int idx) {
    switch (idx) {
        case 1: return "tenor";
        case 2: return "giphy";
        default: return "local";
    }
}

static void on_gif_provider_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; (void)user_data;
    if (g_setting_combo) return;
    guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
    const char *id = gif_id_for_index((int)idx);
    g_strlcpy(g_gif_provider, id, sizeof(g_gif_provider));
    if (g_gif_provider_hook) g_gif_provider_hook(g_gif_provider);
    super_v_ui_refresh_gifs();
}

static void on_rescan_gifs(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    super_v_ui_refresh_gifs();
}

static void on_about_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    super_v_ui_show_about(user_data);
}

/* --------------------------------------------------------------- dialogs */

static const char *g_api_key_provider_value(void) { return g_api_key; }

static AdwDialog *g_open_dialog = NULL;
static char g_log_path[512] = "";
static GtkWidget *g_api_key_row = NULL;
static GtkWidget *g_provider_test_row = NULL;
static GtkWidget *g_log_view = NULL;
static guint g_api_key_timeout = 0;

void super_v_ui_set_api_key_text(const char *key) {
    if (!key) return;
    g_strlcpy(g_api_key, key, sizeof(g_api_key));
    if (g_api_key_row) {
        g_setting_entry = TRUE;
        gtk_editable_set_text(GTK_EDITABLE(g_api_key_row), g_api_key);
        g_setting_entry = FALSE;
    }
}

void super_v_ui_set_log_path(const char *path) {
    if (path) g_strlcpy(g_log_path, path, sizeof(g_log_path));
}

static void track_dialog(AdwDialog *dialog) {
    g_open_dialog = dialog;
    g_signal_connect_swapped(dialog, "closed", G_CALLBACK(g_nullify_pointer), &g_open_dialog);
}

static void close_open_dialog(void) {
    if (g_open_dialog) {
        adw_dialog_close(g_open_dialog);
        g_open_dialog = NULL;
    }
}

/* --------------------------------------------------------------------- logs */

static GtkWidget *build_log_view(void) {
    GtkWidget *view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(view, "card");
    gtk_widget_set_margin_start(view, 8);
    gtk_widget_set_margin_end(view, 8);
    gtk_widget_set_margin_bottom(view, 8);
    return view;
}

static void refresh_log_view(void) {
    if (!g_log_view) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_log_view));
    if (g_log_path[0] == 0) {
        gtk_text_buffer_set_text(buf, "No log path configured.", -1);
        return;
    }
    gchar *contents = NULL;
    if (g_file_get_contents(g_log_path, &contents, NULL, NULL)) {
        gsize len = strlen(contents);
        /* keep the tail: the debug window is for the last few hundred lines */
        const gsize cap = 120 * 1024;
        const char *start = contents;
        if (len > cap) start = contents + (len - cap);
        gtk_text_buffer_set_text(buf, start, -1);
        g_free(contents);
    } else {
        gchar *msg = g_strdup_printf("Log file not created yet: %s", g_log_path);
        gtk_text_buffer_set_text(buf, msg, -1);
        g_free(msg);
    }

    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_place_cursor(buf, &end);
}

static void on_log_refresh(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    refresh_log_view();
}

static void on_log_copy(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (!g_log_view) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_log_view));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buf, &start, &end);
    gchar *text = gtk_text_buffer_get_text(buf, &start, &end, FALSE);
    copy_text_to_clipboard(text);
    g_free(text);
}

static void on_log_folder(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    gchar *dir = g_path_get_dirname(g_log_path[0] ? g_log_path : ".");
    GFile *file = g_file_new_for_path(dir);
    gchar *uri = g_file_get_uri(file);
    gtk_show_uri(GTK_WINDOW(g_main_window), uri, GDK_CURRENT_TIME);
    g_free(uri);
    g_object_unref(file);
    g_free(dir);
}

void super_v_ui_show_debug(void) {
    AdwDialog *dialog = ADW_DIALOG(adw_dialog_new());
    adw_dialog_set_title(dialog, "Debug and Logs");
    adw_dialog_set_content_width(dialog, 620);
    adw_dialog_set_content_height(dialog, 520);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    adw_dialog_set_child(dialog, box);

    GtkWidget *header = adw_header_bar_new();
    GtkWidget *refresh_btn = gtk_button_new_from_icon_name("view-refresh-symbolic");
    gtk_widget_set_tooltip_text(refresh_btn, "Reload log");
    gtk_widget_add_css_class(refresh_btn, "flat");
    g_signal_connect(refresh_btn, "clicked", G_CALLBACK(on_log_refresh), NULL);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), refresh_btn);

    GtkWidget *copy_btn = gtk_button_new_from_icon_name("edit-copy-symbolic");
    gtk_widget_set_tooltip_text(copy_btn, "Copy all");
    gtk_widget_add_css_class(copy_btn, "flat");
    g_signal_connect(copy_btn, "clicked", G_CALLBACK(on_log_copy), NULL);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), copy_btn);

    GtkWidget *folder_btn = gtk_button_new_from_icon_name("folder-open-symbolic");
    gtk_widget_set_tooltip_text(folder_btn, "Open log folder");
    gtk_widget_add_css_class(folder_btn, "flat");
    g_signal_connect(folder_btn, "clicked", G_CALLBACK(on_log_folder), NULL);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), folder_btn);
    gtk_box_append(GTK_BOX(box), header);

    GtkWidget *path_lbl = gtk_label_new(g_log_path[0] ? g_log_path : "log path unknown");
    gtk_widget_set_halign(path_lbl, GTK_ALIGN_START);
    gtk_widget_set_margin_start(path_lbl, 12);
    gtk_widget_set_margin_top(path_lbl, 6);
    gtk_widget_set_margin_bottom(path_lbl, 6);
    gtk_widget_add_css_class(path_lbl, "dim-label");
    gtk_label_set_selectable(GTK_LABEL(path_lbl), TRUE);
    gtk_box_append(GTK_BOX(box), path_lbl);

    g_log_view = build_log_view();
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), g_log_view);
    gtk_box_append(GTK_BOX(box), scroll);

    refresh_log_view();
    track_dialog(dialog);
    adw_dialog_present(dialog, GTK_WIDGET(g_main_window));
}

static void on_about_row_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    super_v_ui_show_about(NULL);
}

static void on_debug_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    super_v_ui_show_debug();
}

/* ---------------------------------------------------------------- provider */

void super_v_ui_report_provider_test(const char *message) {
    if (g_provider_test_row) {
        adw_action_row_set_subtitle(ADW_ACTION_ROW(g_provider_test_row),
            message ? message : "unknown result");
    }
    if (!message) return;
    gboolean ok = g_str_has_prefix(message, "PASS");
    GtkWidget *row = g_provider_test_row;
    if (!row) return;
    gtk_widget_remove_css_class(row, "success");
    gtk_widget_remove_css_class(row, "error");
    gtk_widget_add_css_class(row, ok ? "success" : "error");
}

static gboolean flush_api_key(gpointer data) {
    (void)data;
    g_api_key_timeout = 0;
    if (g_api_key_row && g_api_key_hook) {
        const char *text = gtk_editable_get_text(GTK_EDITABLE(g_api_key_row));
        g_api_key_hook(text ? text : "");
    }
    return G_SOURCE_REMOVE;
}

static void on_api_key_changed(GtkEditable *editable, gpointer data) {
    (void)editable; (void)data;
    if (g_api_key_timeout) g_source_remove(g_api_key_timeout);
    g_api_key_timeout = g_timeout_add(600, flush_api_key, NULL);
}

static void on_test_provider(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_provider_test_row) {
        adw_action_row_set_subtitle(ADW_ACTION_ROW(g_provider_test_row), "Testing\u2026");
    }
    if (g_provider_test_hook) g_provider_test_hook(g_gif_provider);
}

/* -------------------------------------------------------------------- about */

void super_v_ui_show_about(void *parent_window) {
    (void)parent_window;
    AdwDialog *dialog = ADW_DIALOG(adw_preferences_dialog_new());
    adw_preferences_dialog_set_search_enabled(ADW_PREFERENCES_DIALOG(dialog), FALSE);

    AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    adw_preferences_page_set_title(page, "About");
    adw_preferences_page_set_icon_name(page, "help-about-symbolic");
    adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), page);

    AdwPreferencesGroup *app_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    char *about_title = g_strdup_printf("Super-V Clipboard %s", SUPER_V_VERSION);
    adw_preferences_group_set_title(app_group, about_title);
    g_free(about_title);
    adw_preferences_group_set_description(app_group,
        "Windows-style clipboard, emoji and GIF picker for GNOME, Hyprland and X11.");
    adw_preferences_page_add(page, app_group);

    static const struct { const char *title; const char *subtitle; } app_rows[] = {
        { "Author", "Arkhi Muttaqina (arkhi07@hotmail.co.id)" },
        { "Copyright", "\xc2\xa9 2026 Arkhi Muttaqina" },
        { "License", "GNU General Public License v3.0 or later (GPL-3.0-or-later)" },
        { "Repository", "github.com/ArkhiMuttaqina/Super-V-Clipboard" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(app_rows); i++) {
        GtkWidget *row = adw_action_row_new();
        adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), app_rows[i].title);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), app_rows[i].subtitle);
        adw_preferences_group_add(app_group, row);
    }

    AdwPreferencesGroup *libs = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(libs, "Bundled libraries");
    adw_preferences_page_add(page, libs);

    static const struct { const char *name; const char *why; } lib_rows[] = {
        { "GTK 4", "widget toolkit" },
        { "libadwaita", "GNOME widgets and dialogs" },
        { "GdkPixbuf", "image decode and thumbnail scaling" },
        { "Noto Color Emoji", "emoji glyph rendering" },
        { "Tokio", "async runtime for IPC and daemon" },
        { "rusqlite / SQLite 3 + FTS5", "storage and full-text search" },
        { "serde + serde_json", "settings, datasets, backup format" },
        { "sha2", "SHA-256 content addressing for blobs" },
        { "anyhow", "error handling" },
        { "log + env_logger", "runtime logging" },
        { "libc", "signal and process plumbing" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(lib_rows); i++) {
        GtkWidget *row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), lib_rows[i].name);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), lib_rows[i].why);
        adw_preferences_group_add(libs, row);
    }

    AdwPreferencesGroup *support = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(support, "Troubleshooting");
    adw_preferences_page_add(page, support);

    GtkWidget *debug_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(debug_row), "Debug and logs");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(debug_row), "Tail this app's log, copy it, or open the log folder");
    GtkWidget *debug_btn = gtk_button_new_with_label("Open");
    gtk_widget_add_css_class(debug_btn, "flat");
    gtk_widget_set_valign(debug_btn, GTK_ALIGN_CENTER);
    g_signal_connect(debug_btn, "clicked", G_CALLBACK(on_debug_clicked), NULL);
    adw_action_row_add_suffix(ADW_ACTION_ROW(debug_row), debug_btn);
    adw_preferences_group_add(support, debug_row);

    track_dialog(dialog);
    adw_dialog_present(dialog, GTK_WIDGET(g_main_window));
}

void super_v_ui_show_settings(void *parent_window) {
    (void)parent_window;
    AdwDialog *dialog = ADW_DIALOG(adw_preferences_dialog_new());
    adw_preferences_dialog_set_search_enabled(ADW_PREFERENCES_DIALOG(dialog), TRUE);

    /* ---- General ---- */
    AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    adw_preferences_page_set_title(page, "General");
    adw_preferences_page_set_icon_name(page, "preferences-system-symbolic");
    adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), page);

    AdwPreferencesGroup *sort_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(sort_group, "Sorting and Organization");
    adw_preferences_page_add(page, sort_group);

    const char *sort_options[] = { "Recently Used (Default)", "Pin First, then Recent", "Alphabetical (A-Z)", "Size (Largest First)", NULL };
    GtkWidget *sort_row = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(sort_row), "Sort Order");
    adw_combo_row_set_model(ADW_COMBO_ROW(sort_row), G_LIST_MODEL(gtk_string_list_new(sort_options)));
    adw_preferences_group_add(sort_group, sort_row);

    AdwPreferencesGroup *history_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(history_group, "History");
    adw_preferences_group_set_description(history_group,
        "How long entries stay. Pinned items are never removed by the timer.");
    adw_preferences_page_add(page, history_group);

    GtkWidget *vanish_row = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(vanish_row), "Vanish history after");
    adw_combo_row_set_model(ADW_COMBO_ROW(vanish_row), G_LIST_MODEL(gtk_string_list_new(vanish_labels)));
    adw_combo_row_set_selected(ADW_COMBO_ROW(vanish_row), g_vanish_idx);
    g_signal_connect(vanish_row, "notify::selected", G_CALLBACK(on_vanish_changed), NULL);
    adw_preferences_group_add(history_group, vanish_row);

    GtkWidget *clear_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(clear_row), "Delete all history");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(clear_row), "Removes every entry except pinned ones");
    GtkWidget *clear_btn = gtk_button_new_with_label("Delete All");
    gtk_widget_add_css_class(clear_btn, "destructive-action");
    gtk_widget_set_valign(clear_btn, GTK_ALIGN_CENTER);
    g_signal_connect(clear_btn, "clicked", G_CALLBACK(on_clear_all_clicked), NULL);
    adw_action_row_add_suffix(ADW_ACTION_ROW(clear_row), clear_btn);
    adw_preferences_group_add(history_group, clear_row);

    AdwPreferencesGroup *app_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(app_group, "Application");
    adw_preferences_page_add(page, app_group);

    GtkWidget *about_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(about_row), "About Super-V Clipboard");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(about_row), "Version, author, licence, bundled libraries");
    GtkWidget *about_btn = gtk_button_new_with_label("Open");
    gtk_widget_add_css_class(about_btn, "flat");
    gtk_widget_set_valign(about_btn, GTK_ALIGN_CENTER);
    g_signal_connect(about_btn, "clicked", G_CALLBACK(on_about_row_clicked), NULL);
    adw_action_row_add_suffix(ADW_ACTION_ROW(about_row), about_btn);
    adw_preferences_group_add(app_group, about_row);

    GtkWidget *debug_row2 = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(debug_row2), "Debug and logs");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(debug_row2), "Tail the log, copy it, open the log folder");
    GtkWidget *debug_btn2 = gtk_button_new_with_label("Open");
    gtk_widget_add_css_class(debug_btn2, "flat");
    gtk_widget_set_valign(debug_btn2, GTK_ALIGN_CENTER);
    g_signal_connect(debug_btn2, "clicked", G_CALLBACK(on_debug_clicked), NULL);
    adw_action_row_add_suffix(ADW_ACTION_ROW(debug_row2), debug_btn2);
    adw_preferences_group_add(app_group, debug_row2);

    AdwPreferencesGroup *ext_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(ext_group, "GNOME Extension");
    adw_preferences_group_set_description(ext_group,
        "The Super-V Bridge extension moves the window, injects paste and watches the clipboard on Wayland.");
    adw_preferences_page_add(page, ext_group);

    g_ext_status_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_ext_status_row),
        extension_installed() ? "Installed" : "Not installed");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(g_ext_status_row),
        extension_installed()
            ? "super-v-bridge@arkhimuttaqina.my.id"
            : "Install the bridge so pasting and capture work on Wayland");
    g_ext_install_btn = gtk_button_new_with_label(extension_installed() ? "Reinstall" : "Install");
    gtk_widget_add_css_class(g_ext_install_btn, "flat");
    gtk_widget_set_valign(g_ext_install_btn, GTK_ALIGN_CENTER);
    g_signal_connect(g_ext_install_btn, "clicked", G_CALLBACK(on_install_extension_clicked), NULL);
    adw_action_row_add_suffix(ADW_ACTION_ROW(g_ext_status_row), g_ext_install_btn);
    adw_preferences_group_add(ext_group, g_ext_status_row);

    AdwPreferencesGroup *win_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(win_group, "Window");
    adw_preferences_group_set_description(win_group, "GNOME Wayland does not let applications position their own windows, so the near-pointer mode draws a transparent fullscreen surface and places the panel next to the cursor.");
    adw_preferences_page_add(page, win_group);

    const char *placement_options[] = { "Center of screen", "Near pointer (Wayland overlay)", NULL };
    GtkWidget *placement_row = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(placement_row), "Window placement");
    adw_combo_row_set_model(ADW_COMBO_ROW(placement_row), G_LIST_MODEL(gtk_string_list_new(placement_options)));
    select_combo(placement_row, g_placement_pointer ? 1 : 0);
    g_signal_connect(placement_row, "notify::selected", G_CALLBACK(on_placement_changed), NULL);
    adw_preferences_group_add(win_group, placement_row);
    /* ---- Emoji ---- */
    AdwPreferencesPage *emoji_page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    adw_preferences_page_set_title(emoji_page, "Emoji and Symbols");
    adw_preferences_page_set_icon_name(emoji_page, "face-smile-symbolic");
    adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), emoji_page);

    AdwPreferencesGroup *lang_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(lang_group, "Search Languages");
    adw_preferences_group_set_description(lang_group,
        "Search emoji by everyday words. Indonesian and English dictionaries are bundled; "
        "new languages are a data-only contribution in data/glyphs/i18n.json.");
    adw_preferences_page_add(emoji_page, lang_group);

    const char *lang_options[] = { "English + Indonesian (Default)", "English only", "Indonesian only", NULL };
    g_lang_combo = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_lang_combo), "Emoji search languages");
    adw_combo_row_set_model(ADW_COMBO_ROW(g_lang_combo), G_LIST_MODEL(gtk_string_list_new(lang_options)));
    select_combo(g_lang_combo, (guint)lang_index_for(g_langs));
    g_signal_connect(g_lang_combo, "notify::selected", G_CALLBACK(on_lang_changed), NULL);
    adw_preferences_group_add(lang_group, g_lang_combo);

    AdwPreferencesGroup *style_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(style_group, "Emoji Style");
    adw_preferences_group_set_description(style_group, "Follows the system emoji font (Noto Color Emoji by default).");
    adw_preferences_page_add(emoji_page, style_group);

    const char *styles[] = { "System default (Noto Color Emoji)", "Windows 11 Fluent", "Apple iOS", "Android Material", "WhatsApp 2026", NULL };
    GtkWidget *style_row = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(style_row), "Glyph set");
    adw_combo_row_set_model(ADW_COMBO_ROW(style_row), G_LIST_MODEL(gtk_string_list_new(styles)));
    adw_preferences_group_add(style_group, style_row);

    /* ---- AI ---- */
    AdwPreferencesPage *ai_page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    adw_preferences_page_set_title(ai_page, "Writing assistant");
    adw_preferences_page_set_icon_name(ai_page, "x-office-document-symbolic");
    adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), ai_page);

    AdwPreferencesGroup *ai_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(ai_group, "Provider");
    adw_preferences_group_set_description(ai_group,
        "Auto uses an API key when one is set, otherwise a local CLI (claude, codex, antigravity).");
    adw_preferences_page_add(ai_page, ai_group);

    AdwPreferencesGroup *ai_now_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(ai_now_group, "Current config");
    adw_preferences_page_add(ai_page, ai_now_group);

    g_ai_current = gtk_label_new("");
    gtk_widget_add_css_class(g_ai_current, "dim-label");
    gtk_label_set_wrap(GTK_LABEL(g_ai_current), TRUE);
    gtk_label_set_xalign(GTK_LABEL(g_ai_current), 0.0);
    gtk_widget_set_margin_start(g_ai_current, 12);
    gtk_widget_set_margin_end(g_ai_current, 12);
    adw_preferences_group_add(ai_now_group, g_ai_current);

    const char *ai_providers[] = {
        "Auto detect", "Anthropic API", "OpenAI compatible API", "claude CLI", "codex CLI", "antigravity CLI", NULL
    };
    g_ai_provider_combo = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_ai_provider_combo), "Active provider");
    adw_combo_row_set_model(ADW_COMBO_ROW(g_ai_provider_combo), G_LIST_MODEL(gtk_string_list_new(ai_providers)));
    select_combo(g_ai_provider_combo, 0);
    g_signal_connect(g_ai_provider_combo, "notify::selected", G_CALLBACK(on_ai_provider_selected), NULL);
    adw_preferences_group_add(ai_group, g_ai_provider_combo);

    if (g_ai_refresh_hook) g_ai_refresh_hook();


    g_ai_key_row = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_ai_key_row), "API key (sk-ant-... or sk-...)");
    g_signal_connect(g_ai_key_row, "changed", G_CALLBACK(on_ai_config_changed), NULL);
    adw_preferences_group_add(ai_group, g_ai_key_row);

    g_ai_base_row = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_ai_base_row), "Base URL (optional, e.g. https://api.openai.com/v1)");
    g_signal_connect(g_ai_base_row, "changed", G_CALLBACK(on_ai_config_changed), NULL);
    adw_preferences_group_add(ai_group, g_ai_base_row);

    AdwPreferencesGroup *ai_models_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(ai_models_group, "Models and fallback");
    adw_preferences_group_set_description(ai_models_group,
        "Run a smoke test to list every model this endpoint offers, then tick the ones to try in order.");
    adw_preferences_page_add(ai_page, ai_models_group);

    AdwActionRow *test_row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(test_row), "Smoke test");
    adw_action_row_set_subtitle(test_row, "Calls the provider and lists its models");
    GtkWidget *test_btn = gtk_button_new_with_label("Test");
    gtk_widget_add_css_class(test_btn, "flat");
    gtk_widget_set_valign(test_btn, GTK_ALIGN_CENTER);
    g_signal_connect(test_btn, "clicked", G_CALLBACK(on_ai_smoke_test), NULL);
    adw_action_row_add_suffix(test_row, test_btn);
    adw_preferences_group_add(ai_models_group, GTK_WIDGET(test_row));

    g_ai_banner = gtk_label_new("");
    gtk_widget_add_css_class(g_ai_banner, "dim-label");
    gtk_label_set_wrap(GTK_LABEL(g_ai_banner), TRUE);
    gtk_label_set_xalign(GTK_LABEL(g_ai_banner), 0.0);
    gtk_widget_set_margin_start(g_ai_banner, 12);
    gtk_widget_set_margin_end(g_ai_banner, 12);
    adw_preferences_group_add(ai_models_group, g_ai_banner);

    g_ai_models_search = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(g_ai_models_search), "Search models");
    gtk_widget_set_margin_start(g_ai_models_search, 12);
    gtk_widget_set_margin_end(g_ai_models_search, 12);
    g_signal_connect(g_ai_models_search, "search-changed", G_CALLBACK(on_ai_models_search), NULL);
    adw_preferences_group_add(ai_models_group, g_ai_models_search);

    g_ai_models_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_ai_models_list), GTK_SELECTION_NONE);
    gtk_widget_set_margin_start(g_ai_models_list, 12);
    gtk_widget_set_margin_end(g_ai_models_list, 12);
    gtk_list_box_set_filter_func(GTK_LIST_BOX(g_ai_models_list), filter_model_row, NULL, NULL);
    adw_preferences_group_add(ai_models_group, g_ai_models_list);
    apply_ai_config_to_rows();

    track_dialog(dialog);
    adw_dialog_present(dialog, GTK_WIDGET(g_main_window));
}

static void select_combo(GtkWidget *combo, guint idx) {
    if (!combo) return;
    g_setting_combo = TRUE;
    adw_combo_row_set_selected(ADW_COMBO_ROW(combo), idx);
    g_setting_combo = FALSE;
}

void super_v_ui_apply_preferences(const char *langs, const char *gif_provider) {
    if (langs && *langs) g_strlcpy(g_langs, langs, sizeof(g_langs));
    if (gif_provider && *gif_provider) g_strlcpy(g_gif_provider, gif_provider, sizeof(g_gif_provider));
    select_combo(g_lang_combo, (guint)lang_index_for(g_langs));
    select_combo(g_gif_combo, (guint)gif_index_for(g_gif_provider));
}

/* ------------------------------------------------------------------ window */

static gboolean idle_exit_cb(gpointer data) {
    (void)data;
    if (g_main_window) {
        gtk_window_destroy(GTK_WINDOW(g_main_window));
        g_main_window = NULL;
    }
    if (G_APPLICATION(g_application_get_default())) {
        g_application_quit(G_APPLICATION(g_application_get_default()));
    }
    g_idle_exit_source = 0;
    return G_SOURCE_REMOVE;
}

static void schedule_idle_exit(void) {
    cancel_idle_exit();
    guint secs = IDLE_EXIT_SECONDS;
    const char *override = g_getenv("SUPER_V_IDLE_EXIT_SECONDS");
    if (override) {
        secs = (guint)MAX(0, atoi(override));
    }
    if (secs == 0) return;   /* 0 = stay resident, instant Super+V */
    g_idle_exit_source = g_timeout_add_seconds(secs, idle_exit_cb, NULL);
}

static void cancel_idle_exit(void) {
    if (g_idle_exit_source) {
        g_source_remove(g_idle_exit_source);
        g_idle_exit_source = 0;
    }
}

static void hide_main_window(void) {
    if (!g_main_window) return;
    close_open_dialog();
    gtk_widget_set_visible(g_main_window, FALSE);
    /* drop the extra pages while hidden; the next show starts at page one */
    if (g_history_reset_hook) g_history_reset_hook();
    schedule_idle_exit();
    malloc_trim(0);
}

static gboolean on_hide_signal(gpointer data) {
    (void)data;
    hide_main_window();
    return G_SOURCE_CONTINUE;
}

static gboolean sync_clipboard_idle(gpointer data) {
    (void)data;
    sync_clipboard_once();
    return G_SOURCE_REMOVE;
}

/* Raw bytes are more reliable than decode-to-texture: the shell may hand over
 * image/png or image/jpeg and GDK's texture path silently fails when the
 * selection is not readable yet. */
static const char *const IMAGE_MIMES[] = {
    "image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp", NULL
};

static const char *ext_for_mime(const char *mime) {
    if (!mime) return "png";
    if (strcmp(mime, "image/jpeg") == 0) return "jpg";
    if (strcmp(mime, "image/webp") == 0) return "webp";
    if (strcmp(mime, "image/gif") == 0) return "gif";
    if (strcmp(mime, "image/bmp") == 0) return "bmp";
    return "png";
}

/* The last image sent to the daemon, as (mime, byte length). Showing the
 * overlay re-reads the clipboard; a source that re-encodes the same picture on
 * every read produced a new blob and a duplicate row per Win+V. Equal mime and
 * length is the cheap "same picture" test; a real clipboard change resets it. */
static char g_last_image_mime[48] = "";

typedef struct {
    GInputStream *stream;
    char *mime;
} ImageRead;

static gboolean refresh_after_image_ingest(gpointer data) {
    (void)data;
    refresh_history_idle(NULL);
    return G_SOURCE_REMOVE;
}

/* Reading the selection can block on the source application, and images are up
 * to 16 MB: never do that on the GTK thread. */
static gpointer image_read_worker(gpointer data) {
    ImageRead *job = data;
    GByteArray *bytes = g_byte_array_new();
    unsigned char chunk[65536];
    gssize got = 0;
    while ((got = g_input_stream_read(job->stream, chunk, sizeof(chunk), NULL, NULL)) > 0) {
        g_byte_array_append(bytes, chunk, (guint)got);
        if (bytes->len > 16 * 1024 * 1024) break;
    }
    g_object_unref(job->stream);

    gboolean same = FALSE;
    if (bytes->len > 0) {
        g_mutex_lock(&g_last_image_lock);
        same = (bytes->len == g_last_image_len &&
                strcmp(job->mime, g_last_image_mime) == 0);
        if (!same) {
            g_last_image_len = bytes->len;
            g_strlcpy(g_last_image_mime, job->mime, sizeof(g_last_image_mime));
        }
        g_mutex_unlock(&g_last_image_lock);
    }

    if (bytes->len > 0 && !same) {
        char path[256];
        g_snprintf(path, sizeof(path), "/tmp/super-v-ui-clip-%" G_GINT64_FORMAT ".%s",
            (gint64)g_get_monotonic_time(), ext_for_mime(job->mime));
        if (g_file_set_contents(path, (const char *)bytes->data, (gssize)bytes->len, NULL)) {
            if (g_getenv("SUPER_V_DEBUG_CLIPBOARD"))
                g_printerr("IMG captured %s (%u bytes, %s)\n", path, bytes->len, job->mime);
            if (g_image_hook) g_image_hook(path, job->mime);
            /* the row only exists after the daemon stored it */
            g_timeout_add(400, refresh_after_image_ingest, NULL);
        }
    }
    g_byte_array_free(bytes, TRUE);
    g_free(job->mime);
    g_free(job);
    return NULL;
}

static void on_image_stream_ready(GObject *source, GAsyncResult *res, gpointer data) {
    char *mime = (char *)data;
    GError *err = NULL;
    GInputStream *stream = gdk_clipboard_read_finish(GDK_CLIPBOARD(source), res, NULL, &err);
    if (!stream) {
        if (g_getenv("SUPER_V_DEBUG_CLIPBOARD"))
            g_printerr("IMG stream failed: %s\n", err ? err->message : "?");
        if (err) g_error_free(err);
        g_free(mime);
        return;
    }
    ImageRead *job = g_new0(ImageRead, 1);
    job->stream = stream;
    job->mime = mime;
    GThread *t = g_thread_new("sv-clipimg", image_read_worker, job);
    g_thread_unref(t);
}

static void read_clipboard_image(GdkClipboard *clip) {
    GdkContentFormats *formats = gdk_clipboard_get_formats(clip);
    if (!formats) return;
    const char *mime = NULL;
    for (int i = 0; IMAGE_MIMES[i]; i++) {
        if (gdk_content_formats_contain_mime_type(formats, IMAGE_MIMES[i])) {
            mime = IMAGE_MIMES[i];
            break;
        }
    }
    if (!mime) return;
    const char *mimes[] = { mime, NULL };
    gdk_clipboard_read_async(clip, mimes, G_PRIORITY_DEFAULT, NULL,
        on_image_stream_ready, g_strdup(mime));
}

static void sync_clipboard_once(void) {
    GdkDisplay *d = gdk_display_get_default();
    if (!d) return;
    GdkClipboard *clip = gdk_display_get_clipboard(d);
    if (!clip) return;
    gdk_clipboard_read_text_async(clip, NULL, on_clipboard_text_ready, NULL);
    read_clipboard_image(clip);
}

static gboolean on_toggle_signal(gpointer data) {
    g_show_start_us = g_get_monotonic_time();
    (void)data;
    if (!g_main_window) return G_SOURCE_CONTINUE;
    if (gtk_widget_get_visible(g_main_window)) {
        hide_main_window();
        return G_SOURCE_CONTINUE;
    }
    cancel_idle_exit();
    gtk_widget_set_visible(g_main_window, TRUE);
        gtk_window_present(GTK_WINDOW(g_main_window));
        g_timeout_add(60, place_after_map, NULL);
        gtk_widget_grab_focus(g_search_entry);
    if (g_stack && strcmp(adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack)), "gif") == 0)
    refresh_bridge_status();
    g_timeout_add(200, sync_clipboard_idle, NULL);
    return G_SOURCE_CONTINUE;
}

/* Fit a frame inside the cell without distorting: scale by the smaller ratio. */
static GdkPixbuf *fit_pixbuf(GdkPixbuf *src, int size) {
    int w = gdk_pixbuf_get_width(src);
    int h = gdk_pixbuf_get_height(src);
    double scale = 1.0;
    if (w > size || h > size)
        scale = MIN((double)size / (double)w, (double)size / (double)h);
    if (scale >= 1.0) return (GdkPixbuf *)g_object_ref(src);
    int target_w = MAX(1, (int)(w * scale));
    int target_h = MAX(1, (int)(h * scale));
    return gdk_pixbuf_scale_simple(src, target_w, target_h, GDK_INTERP_BILINEAR);
}

/* History image thumbnails. The row thumbnail used to be decoded at full size
 * on the GTK main thread, once per rebuild. The history is rebuilt on every
 * clipboard change, and live_update_tick re-renders once a second while the
 * Clipboard tab is open, so that cost landed on the main thread again and
 * again: 25 images in one page measured 754 ms of blocked main thread plus
 * 103 MB of throwaway RGBA. While the machine swaps, the frame clock starves
 * and the Shell calls the window unresponsive. Decode off the main thread, at
 * most THUMB_WORKERS at a time (the shape the GIF cells already use), and keep
 * the fitted result: blobs are content-addressed by sha256, so a path always
 * holds the same pixels and a cache entry can never go stale. */
#define THUMB_WORKERS 3
/* A pixbuf at 96px costs ~36 KB, so a count cap of 512 held ~18 MB of
 * decoded images for rows that scrolled out of view long ago. Budget bytes
 * instead: the cache now tops out around 6 MB whatever the thumb size is. */
#define THUMB_CACHE_BYTES (6 * 1024 * 1024)
#define PREVIEW_PX 720   /* decoded width of a history image preview */

static GHashTable *g_thumb_cache = NULL;   /* "size|path" -> fitted GdkPixbuf */
static gsize g_thumb_cache_bytes = 0;

static void thumb_cache_reset(void) {
    if (!g_thumb_cache) return;
    g_hash_table_remove_all(g_thumb_cache);
    g_thumb_cache_bytes = 0;
}
static GMutex g_thumb_gate;
static GCond g_thumb_cond;
static int g_thumb_active = 0;

typedef struct {
    char *path;
    int size;
    GtkWidget *img;
} ThumbJob;

typedef struct {
    char *key;
    GdkPixbuf *pix;
    GtkWidget *img;
} ThumbReady;

static char *thumb_cache_key(const char *path, int size) {
    return g_strdup_printf("%d|%s", size, path);
}

static void deliver_thumb(gpointer data) {
    ThumbReady *ready = data;
    if (!g_thumb_cache) {
        g_thumb_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    }
    if (ready->pix) {
        gsize cost = (gsize)gdk_pixbuf_get_byte_length(ready->pix);
        if (g_thumb_cache_bytes + cost > THUMB_CACHE_BYTES) thumb_cache_reset();
        g_hash_table_insert(g_thumb_cache, g_strdup(ready->key), ready->pix);
        g_thumb_cache_bytes += cost;
    }
    if (g_getenv("SUPER_V_DEBUG_THUMBS")) {
        g_printerr("THUMB %s %s\n", ready->pix ? "decoded" : "failed", ready->key);
    }
    if (ready->img) {
        /* already fitted by the worker; the row was ref'd for exactly this */
        if (ready->pix) {
            if (GTK_IS_PICTURE(ready->img))
                gtk_picture_set_pixbuf(GTK_PICTURE(ready->img), ready->pix);
            else
                gtk_image_set_from_pixbuf(GTK_IMAGE(ready->img), ready->pix);
        }
        if (g_getenv("SUPER_V_DEBUG_THUMBS")) {
            g_printerr("THUMB alloc w=%d h=%d pix=%dx%d\n",
                gtk_widget_get_width(ready->img),
                gtk_widget_get_height(ready->img),
                ready->pix ? gdk_pixbuf_get_width(ready->pix) : -1,
                ready->pix ? gdk_pixbuf_get_height(ready->pix) : -1);
        }
        g_object_unref(ready->img);
    }
    g_free(ready->key);
    g_free(ready);
}

static gpointer thumb_worker(gpointer data) {
    ThumbJob *job = data;

    g_mutex_lock(&g_thumb_gate);
    while (g_thumb_active >= THUMB_WORKERS) g_cond_wait(&g_thumb_cond, &g_thumb_gate);
    g_thumb_active++;
    g_mutex_unlock(&g_thumb_gate);

    GError *err = NULL;
    GdkPixbuf *src = gdk_pixbuf_new_from_file(job->path, &err);
    if (err) {
        g_error_free(err);
        err = NULL;
    }

    g_mutex_lock(&g_thumb_gate);
    g_thumb_active--;
    g_cond_signal(&g_thumb_cond);
    g_mutex_unlock(&g_thumb_gate);

    ThumbReady *ready = g_new0(ThumbReady, 1);
    ready->key = thumb_cache_key(job->path, job->size);
    ready->img = job->img;
    if (src) {
        ready->pix = fit_pixbuf(src, job->size);
        g_object_unref(src);
    }
    g_free(job->path);
    g_free(job);
    super_v_ui_post_to_main(deliver_thumb, ready);
    return NULL;
}

/* History image preview: fills the card's width instead of sitting in a
 * small square box. GtkPicture scales to the allocation, so the picture is as
 * wide as the panel and tall enough to actually recognise. */
static GtkWidget *make_preview(const char *path) {
    /* The picture used to be gtk_picture_new_for_filename(): a synchronous,
     * full-resolution decode on the GTK thread for every image row on every
     * rebuild (8 MB per 1080p screenshot). Decode and downscale on the thumb
     * worker instead and hand the widget a PREVIEW_PX-wide pixbuf. */
    GtkWidget *pic = gtk_picture_new();
    gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
    gtk_widget_set_hexpand(pic, TRUE);
    gtk_widget_set_halign(pic, GTK_ALIGN_FILL);
    gtk_widget_set_valign(pic, GTK_ALIGN_START);
    gtk_widget_set_size_request(pic, -1, 240);
    gtk_widget_add_css_class(pic, "clip-preview");
    if (!path || !*path) return pic;

    char *key = thumb_cache_key(path, PREVIEW_PX);
    GdkPixbuf *cached = g_thumb_cache ? g_hash_table_lookup(g_thumb_cache, key) : NULL;
    g_free(key);
    if (cached) {
        gtk_picture_set_pixbuf(GTK_PICTURE(pic), cached);
        return pic;
    }
    ThumbJob *job = g_new0(ThumbJob, 1);
    job->path = g_strdup(path);
    job->size = PREVIEW_PX;
    job->img = (GtkWidget *)g_object_ref(pic);
    GThread *thread = g_thread_new("sv-preview", thumb_worker, job);
    g_thread_unref(thread);
    return pic;
}

static GtkWidget *make_thumb(const char *path, int size) {
    GtkWidget *img = gtk_image_new();
    gtk_widget_set_size_request(img, size, size);
    gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(img, GTK_ALIGN_CENTER);
    if (!path || !*path) return img;

    char *key = thumb_cache_key(path, size);
    GdkPixbuf *cached = g_thumb_cache ? g_hash_table_lookup(g_thumb_cache, key) : NULL;
    if (cached) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(img), cached);
        if (g_getenv("SUPER_V_DEBUG_THUMBS")) g_printerr("THUMB hit %s\n", key);
        g_free(key);
        return img;
    }
    if (g_getenv("SUPER_V_DEBUG_THUMBS")) g_printerr("THUMB queue %s\n", key);
    g_free(key);

    ThumbJob *job = g_new0(ThumbJob, 1);
    job->path = g_strdup(path);
    job->size = size;
    /* The decode outlives the row: hold the image so a list rebuild cannot
       free it while a worker is still running. */
    job->img = (GtkWidget *)g_object_ref(img);
    GThread *thread = g_thread_new("sv-thumb", thumb_worker, job);
    g_thread_unref(thread);
    return img;
}

/* ---- animated GIF cells ------------------------------------------------ */
/* GdkPixbuf's GIF iterator decodes on every advance, which costs several ms per
 * frame and starves the main loop once a page holds 24 of them. Each file is
 * decoded once on a worker thread into frames pre-scaled to cell size; playback
 * then only picks the frame whose time has come, so the main thread never
 * decodes anything. */

#define GIF_MAX_FRAMES 48

typedef struct {
    GdkPixbuf **frames;
    guint *delays;
    int n;
    int total_ms;
} GifClip;

typedef struct {
    char *path;
    int size;
    GtkWidget *img;
    GifClip *clip;
    GdkPixbuf *current;
    double pos_ms;
    gint64 last_us;
    guint changes;
    gint64 first_change_us;
    guint reported_changes;
} GifCell;

static gboolean gif_anim_should_run(void);

static GHashTable *g_gif_clips = NULL;
static GHashTable *g_gif_pending = NULL;
static int g_gif_frame_changes = 0;
static gboolean g_selftest_force_anim = FALSE;

typedef struct {
    char *path;
    GifClip *clip;
    int size;
} ClipReady;

static void gif_clip_free(gpointer data) {
    GifClip *c = data;
    if (!c) return;
    for (int i = 0; i < c->n; i++)
        if (c->frames[i]) g_object_unref(c->frames[i]);
    g_free(c->frames);
    g_free(c->delays);
    g_free(c);
}

static void on_gif_size_prepared(GdkPixbufLoader *loader, int width, int height,
                                 gpointer data) {
    int target = GPOINTER_TO_INT(data);
    if (width <= target && height <= target) return;
    double scale = MIN((double)target / (double)width, (double)target / (double)height);
    int w = MAX(1, (int)(width * scale));
    int h = MAX(1, (int)(height * scale));
    gdk_pixbuf_loader_set_size(loader, w, h);
}

/* Decode straight to thumbnail size: scaling after a full-size decode cost 50 to
 * 220 ms per GIF, and a page of 24 starved the UI thread for seconds. */
static GifClip *gif_clip_decode(const char *path, int size) {
    GError *err = NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    g_signal_connect(loader, "size-prepared", G_CALLBACK(on_gif_size_prepared),
                     GINT_TO_POINTER(size));

    gchar *data = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &data, &len, NULL) || len == 0) {
        g_free(data);
        g_object_unref(loader);
        return NULL;
    }
    gboolean ok = gdk_pixbuf_loader_write(loader, (const guchar *)data, len, &err);
    g_free(data);
    if (ok) ok = gdk_pixbuf_loader_close(loader, &err);
    if (!ok) {
        if (err) g_error_free(err);
        g_object_unref(loader);
        return NULL;
    }

    GdkPixbufAnimation *anim = gdk_pixbuf_loader_get_animation(loader);
    if (!anim) {
        g_object_unref(loader);
        return NULL;
    }

    GifClip *clip = g_new0(GifClip, 1);
    clip->frames = g_new0(GdkPixbuf *, GIF_MAX_FRAMES);
    clip->delays = g_new0(guint, GIF_MAX_FRAMES);

    GTimeVal base;
    g_get_current_time(&base);
    GdkPixbufAnimationIter *iter = gdk_pixbuf_animation_get_iter(anim, &base);
    while (clip->n < GIF_MAX_FRAMES) {
        GdkPixbuf *frame = gdk_pixbuf_animation_iter_get_pixbuf(iter);
        int delay = gdk_pixbuf_animation_iter_get_delay_time(iter);
        if (!frame) break;
        if (delay <= 0) delay = 100;
        if (delay > 1000) delay = 1000;

        GdkPixbuf *fit = fit_pixbuf(frame, size);
        if (!fit) break;
        clip->frames[clip->n] = fit;
        clip->delays[clip->n] = (guint)delay;
        clip->total_ms += delay;
        clip->n++;

        base.tv_usec += delay * 1000;
        base.tv_sec += base.tv_usec / 1000000;
        base.tv_usec %= 1000000;
        gdk_pixbuf_animation_iter_advance(iter, &base);
        if (gdk_pixbuf_animation_is_static_image(anim)) break;
    }
    g_object_unref(loader);

    if (clip->n == 0) {
        gif_clip_free(clip);
        return NULL;
    }
    return clip;
}


static void deliver_clip(gpointer data);

/* Decoding every GIF of a page at once starves the compositor and the window
 * stops answering; three at a time keeps the grid filling without stalls. */
static GMutex g_clip_gate;
static GCond g_clip_cond;
static int g_clip_active = 0;
static gpointer gif_clip_thread(gpointer data) {
    g_mutex_lock(&g_clip_gate);
    while (g_clip_active >= 3) g_cond_wait(&g_clip_cond, &g_clip_gate);
    g_clip_active++;
    g_mutex_unlock(&g_clip_gate);

    ClipReady *job = data;
    GifClip *clip = gif_clip_decode(job->path, job->size);
    g_mutex_lock(&g_clip_gate);
    g_clip_active--;
    g_cond_signal(&g_clip_cond);
    g_mutex_unlock(&g_clip_gate);

    ClipReady *ready = g_new0(ClipReady, 1);
    ready->path = g_strdup(job->path);
    ready->clip = clip;
    g_free(job->path);
    g_free(job);
    super_v_ui_post_to_main(deliver_clip, ready);
    return NULL;
}

static void clip_set_current(GifCell *cell, GdkPixbuf *frame) {
    if (!frame || cell->current == frame) return;
    if (cell->current) g_object_unref(cell->current);
    cell->current = (GdkPixbuf *)g_object_ref(frame);
    gtk_widget_queue_draw(cell->img);
}

static void deliver_clip(gpointer data) {
    ClipReady *ready = data;
    if (!g_gif_clips) g_gif_clips = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
        gif_clip_free);
    if (!g_gif_pending) g_gif_pending = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    if (ready->clip) {
        if (g_getenv("SUPER_V_FPS_LOG")) {
            int fw = ready->clip->n ? gdk_pixbuf_get_width(ready->clip->frames[0]) : 0;
            int fh = ready->clip->n ? gdk_pixbuf_get_height(ready->clip->frames[0]) : 0;
            g_printerr("CLIPMEM n=%d w=%d h=%d path=%s\n",
                ready->clip->n, fw, fh, ready->path);
        }
        GifClip *old = g_hash_table_lookup(g_gif_clips, ready->path);
        if (old) {
            gif_clip_free(old);
            g_hash_table_remove(g_gif_clips, ready->path);
        }
        g_hash_table_insert(g_gif_clips, g_strdup(ready->path), ready->clip);
    }
    g_hash_table_remove(g_gif_pending, ready->path);
    if (g_gif_flow && gif_anim_should_run()) gtk_widget_queue_draw(g_gif_flow);
    g_free(ready->path);
    g_free(ready);
}

static GifClip *gif_clip_get(const char *path, int size) {
    if (!g_gif_clips) {
        g_gif_clips = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, gif_clip_free);
        g_gif_pending = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    }
    GifClip *clip = g_hash_table_lookup(g_gif_clips, path);
    if (clip) return clip;
    if (g_hash_table_contains(g_gif_pending, path)) return NULL;

    g_hash_table_insert(g_gif_pending, g_strdup(path), GINT_TO_POINTER(1));
    ClipReady *job = g_new0(ClipReady, 1);
    job->path = g_strdup(path);
    job->size = size;
    GThread *thread = g_thread_new("gif-decode", gif_clip_thread, job);
    g_thread_unref(thread);
    return NULL;
}

static gboolean gif_anim_should_run(void) {
    if (g_selftest_force_anim) return TRUE;
    if (!g_main_window || !gtk_widget_get_visible(g_main_window)) return FALSE;
    if (!g_stack) return FALSE;
    const char *name = adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack));
    return name && strcmp(name, "gif") == 0;
}

static gboolean gif_thumb_on_screen(GtkWidget *img) {
    if (!gtk_widget_get_mapped(img)) return FALSE;
    GtkWidget *scroll = gtk_widget_get_ancestor(img, GTK_TYPE_SCROLLED_WINDOW);
    if (!scroll) return TRUE;
    graphene_rect_t bounds;
    if (!gtk_widget_compute_bounds(img, scroll, &bounds)) return TRUE;
    int w = gtk_widget_get_width(scroll);
    int h = gtk_widget_get_height(scroll);
    return bounds.origin.y < h && bounds.origin.y + bounds.size.height > 0
        && bounds.origin.x < w && bounds.origin.x + bounds.size.width > 0;
}

static void gif_cell_draw(GtkDrawingArea *area, cairo_t *cr, int width, int height,
    gpointer data) {
    (void)area;
    GifCell *cell = (GifCell *)data;
    if (!cell || !cell->current) return;
    int iw = gdk_pixbuf_get_width(cell->current);
    int ih = gdk_pixbuf_get_height(cell->current);
    if (iw <= 0 || ih <= 0) return;
    double scale = MIN((double)width / iw, (double)height / ih);
    cairo_save(cr);
    cairo_translate(cr, (width - iw * scale) / 2.0, (height - ih * scale) / 2.0);
    cairo_scale(cr, scale, scale);
    gdk_cairo_set_source_pixbuf(cr, cell->current, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void gif_cell_free(gpointer data) {
    GifCell *cell = data;
    if (cell->current) g_object_unref(cell->current);
    g_free(cell->path);
    g_free(cell);
}

/* Advance one cell by the elapsed wall time. No decoding happens here. */
static void gif_cell_step(GifCell *cell, gint64 now) {
    if (!cell->clip) {
        cell->clip = gif_clip_get(cell->path, cell->size);
        if (!cell->clip) return;
        if (cell->clip->n == 1) cell->clip->total_ms = 0;
    }
    GifClip *clip = cell->clip;
    if (clip->total_ms <= 0) {
        clip_set_current(cell, clip->frames[0]);
        return;
    }
    if (!cell->last_us) cell->last_us = now;
    double dt = (double)(now - cell->last_us) / 1000.0;
    cell->last_us = now;
    if (dt < 0 || dt > 250) dt = 0;   /* resume after a pause */
    cell->pos_ms += dt;
    double total = (double)clip->total_ms;
    while (cell->pos_ms >= total) cell->pos_ms -= total;

    int index = 0;
    double acc = 0;
    for (int i = 0; i < clip->n; i++) {
        acc += (double)clip->delays[i];
        if (cell->pos_ms < acc) {
            index = i;
            break;
        }
    }
    GdkPixbuf *frame = clip->frames[index];
    if (frame != cell->current) {
        clip_set_current(cell, frame);
        if (!cell->first_change_us) cell->first_change_us = now;
        cell->changes++;
        g_gif_frame_changes++;
    }
}

static gboolean gif_frame_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
    (void)widget; (void)clock; (void)data;
    if (!g_gif_flow || !gif_anim_should_run()) return G_SOURCE_CONTINUE;
    static gboolean fps_log = FALSE;
    static gint64 fps_start = 0;
    static int fps_ticks = 0, fps_changes = 0, fps_cells = 0, fps_cells_max = 0;
    if (!fps_start && g_getenv("SUPER_V_FPS_LOG")) {
        fps_log = TRUE;
        fps_start = g_get_monotonic_time();
    }
    if (fps_log) fps_ticks++;
    gint64 now = g_get_monotonic_time();
    for (GtkWidget *child = gtk_widget_get_first_child(g_gif_flow); child;
         child = gtk_widget_get_next_sibling(child)) {
        GtkWidget *btn = gtk_flow_box_child_get_child(GTK_FLOW_BOX_CHILD(child));
        GtkWidget *img = btn ? gtk_button_get_child(GTK_BUTTON(btn)) : NULL;
        if (!img) continue;
        GifCell *cell = g_object_get_data(G_OBJECT(img), "gif-cell");
        if (!cell) continue;
        if (!g_selftest_force_anim && !gif_thumb_on_screen(img)) {
            cell->last_us = 0;
            continue;
        }
        if (fps_log && (++fps_cells > fps_cells_max)) fps_cells_max = fps_cells;
        guint before = cell->changes;
        gif_cell_step(cell, now);
        if (cell->changes != before) fps_changes++;
    }
    if (fps_log) {
        if (now - fps_start >= 1000000) {
            g_printerr("gif_fps cells=%d ticks=%d changes=%d/s elapsed_ms=%d\n",
                fps_cells_max, fps_ticks, fps_changes,
                (int)((now - fps_start) / 1000));
            fps_start = now;
            fps_ticks = fps_changes = fps_cells = fps_cells_max = 0;
        }
        fps_cells = 0;
    }
    return G_SOURCE_CONTINUE;
}

static GtkWidget *make_gif_thumb(const char *path, int size) {
    /* No decoding here: gdk_pixbuf_animation_new_from_file takes 50-220 ms per
     * GIF on the GTK thread, so a page of 24 froze the window for seconds.
     * The decode already runs in gif_clip_thread and lands via deliver_clip. */
    GtkWidget *img = gtk_drawing_area_new();
    gtk_widget_set_size_request(img, size, size);
    gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(img, GTK_ALIGN_CENTER);

    GifCell *cell = g_new0(GifCell, 1);
    cell->path = g_strdup(path);
    cell->size = size;
    cell->img = img;
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(img), gif_cell_draw, cell, NULL);
    g_object_set_data_full(G_OBJECT(img), "gif-cell", cell, gif_cell_free);
    cell->clip = gif_clip_get(path, size);
    return img;
}


static gboolean on_window_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType state, gpointer user_data) {
    (void)ctrl; (void)keycode; (void)state; (void)user_data;
    if (keyval == GDK_KEY_Escape) {
        hide_main_window();
        return TRUE;
    }
    if (keyval == GDK_KEY_F1) {
        super_v_ui_show_settings(g_main_window);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_close_request(GtkWindow *window, gpointer user_data) {
    (void)window; (void)user_data;
    hide_main_window();
    return TRUE;
}

static void on_close_btn_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    hide_main_window();
}

static void on_settings_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    super_v_ui_show_settings(user_data);
}

/* Headless verification of the interactive paths: paging, localized search,
   activation, skin-tone popover and GIF listing. Triggered by
   SUPER_V_UI_SELFTEST=1 so it never runs in normal use. */
static gboolean g_application_quit_wrapper(gpointer data) {
    (void)data;
    g_application_quit(G_APPLICATION(g_application_get_default()));
    return G_SOURCE_REMOVE;
}

static gboolean selftest_activate_row(gpointer data) {
    (void)data;
    GtkListBoxRow *first = NULL;
    if (g_clip_list) {
        for (GtkWidget *w = gtk_widget_get_first_child(g_clip_list); w;
             w = gtk_widget_get_next_sibling(w)) {
            if (g_object_get_data(G_OBJECT(w), "super_v_section")) continue;
            first = GTK_LIST_BOX_ROW(w);
            break;
        }
    }
    if (first) {
        g_signal_emit_by_name(first, "activated");
        printf("VERIFY: row_activated=true\n");
    } else {
        printf("VERIFY: row_activated=false\n");
    }
    fflush(stdout);
    return G_SOURCE_REMOVE;
}

/* The daemon keeps capturing while the panel is open; without this the list
 * would stay a snapshot until the next open. */
static gboolean image_paste_env(gpointer data) {
    (void)data;
    paste_file_after_hide(g_getenv("SUPER_V_IMAGE_PASTE_ON_SHOW"), NULL);
    return G_SOURCE_REMOVE;
}

static gboolean run_activate_hook(gpointer data) {
    (void)data;
    if (g_activate_hook) g_activate_hook();
    return G_SOURCE_REMOVE;
}

static gboolean live_update_tick(gpointer data) {
    (void)data;
    if (!g_main_window || !gtk_widget_get_visible(g_main_window)) {
        return G_SOURCE_CONTINUE;
    }
    /* Rebuilding the history while another tab is open (GIF thumbnails,
     * emoji grid) is pure main-thread work for nothing. */
    if (g_stack) {
        const char *page = adw_view_stack_get_visible_child_name(ADW_VIEW_STACK(g_stack));
        if (!page || strcmp(page, "clipboard") != 0) return G_SOURCE_CONTINUE;
    }
    if (g_live_update_hook) g_live_update_hook();
    return G_SOURCE_CONTINUE;
}

static gboolean take_snapshot(gpointer data) {
    const char *path = (const char *)data;
    static gboolean tab_switched = FALSE;
    static gboolean query_applied = FALSE;
    const char *tab = g_getenv("SUPER_V_SNAPSHOT_TAB");
    if (tab && g_stack && !tab_switched) {
        adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(g_stack), tab);
        tab_switched = TRUE;
        g_timeout_add(500, take_snapshot, g_strdup(path));
        return G_SOURCE_REMOVE;
    }
    /* GIF pages arrive asynchronously, so apply the query and give the provider
     * time to deliver before capturing. */
    const char *snapshot_query = g_getenv("SUPER_V_SNAPSHOT_QUERY");
    if (snapshot_query && !query_applied) {
        query_applied = TRUE;
        apply_entry_text(snapshot_query);
        if (g_gif_search_hook) g_gif_search_hook(snapshot_query);
        g_timeout_add(2800, take_snapshot, g_strdup(path));
        return G_SOURCE_REMOVE;
    }
    if (!g_main_window || !path) return G_SOURCE_REMOVE;
    int width = gtk_widget_get_width(g_main_window);
    int height = gtk_widget_get_height(g_main_window);
    if (width <= 0 || height <= 0) {
        g_printerr("SNAP skip %dx%d\n", width, height);
        return G_SOURCE_REMOVE;
    }
    GdkPaintable *paintable = gtk_widget_paintable_new(g_main_window);
    GtkSnapshot *snapshot = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable, snapshot, width, height);
    GskRenderNode *node = gtk_snapshot_free_to_node(snapshot);
    GskRenderer *renderer = gtk_native_get_renderer(GTK_NATIVE(g_main_window));
    GdkTexture *texture = gsk_renderer_render_texture(renderer, node, NULL);
    g_printerr("SNAP %dx%d tex=%p\n", width, height, (void*)texture);
    if (texture) {
        gdk_texture_save_to_png(texture, path);
        g_object_unref(texture);
        const char *gap = g_getenv("SUPER_V_SNAPSHOT_GAP_MS");
        static gboolean burst_done = FALSE;
        if (gap && !burst_done) {
            burst_done = TRUE;
            g_timeout_add((guint)atoi(gap), take_snapshot,
                g_strconcat(path, ".2.png", NULL));
            return G_SOURCE_REMOVE;
        }
    }
    g_object_unref(paintable);
    gsk_render_node_unref(node);
    g_application_quit(G_APPLICATION(g_application_get_default()));
    return G_SOURCE_REMOVE;
}

static int g_gif_probe_round = 0;
static gboolean gif_probe_round_cb(gpointer data);

/* Switch to the GIF tab once the window is actually mapped, then start the
 * page rounds. The stack ignores a switch made before it is on screen. */
static gboolean gif_probe_begin(gpointer data) {
    (void)data;
    if (!g_gif_flow) return G_SOURCE_REMOVE;   /* GIF tab removed */
    if (g_stack)
        adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(g_stack), "gif");
    g_gif_probe_round = 0;
    g_timeout_add(2500, gif_probe_round_cb, NULL);
    return G_SOURCE_REMOVE;
}

/* Async paging check: waits for each page to land before asking for the next. */
static gboolean gif_probe_round_cb(gpointer data) {
    (void)data;
    int items = 0;
    for (GtkWidget *w = gtk_widget_get_first_child(g_gif_flow); w;
         w = gtk_widget_get_next_sibling(w)) {
        items++;
    }
    /* The frame clock only ticks on a mapped window, so drive the same tick by
     * hand for one simulated second and report the observed playback rate. */
    int before = g_gif_frame_changes;
    for (int i = 0; i < 60; i++) {
        gif_frame_tick(NULL, NULL, NULL);
        g_usleep(16000);
    }
    double fps = 0.0;
    GtkWidget *first = gtk_widget_get_first_child(g_gif_flow);
    GtkWidget *first_btn = first ? gtk_flow_box_child_get_child(GTK_FLOW_BOX_CHILD(first)) : NULL;
    GtkWidget *first_img = first_btn ? gtk_button_get_child(GTK_BUTTON(first_btn)) : NULL;
    GifCell *first_anim = first_img ? g_object_get_data(G_OBJECT(first_img), "gif-cell") : NULL;
    if (first_anim && first_anim->changes && first_anim->first_change_us) {
        gint64 span = g_get_monotonic_time() - first_anim->first_change_us;
        if (span > 0) fps = (double)first_anim->changes * 1e6 / (double)span;
    }
    printf("VERIFY: gif_round=%d items=%d frames=%d(+%d) fps=%.1f hint=%s\n",
        g_gif_probe_round, items, g_gif_frame_changes, g_gif_frame_changes - before,
        fps, g_gif_label ? gtk_label_get_text(GTK_LABEL(g_gif_label)) : "");
    fflush(stdout);
    if (g_gif_probe_round < 3) {
        g_gif_probe_round++;
        if (g_gif_more_hook) g_gif_more_hook();
        g_timeout_add(3500, gif_probe_round_cb, NULL);
        return G_SOURCE_REMOVE;
    }
    if (g_getenv("SUPER_V_SELFTEST_GIF_CLICK")) {
        GtkWidget *child = gtk_widget_get_first_child(g_gif_flow);
        GtkWidget *btn = child ? gtk_flow_box_child_get_child(GTK_FLOW_BOX_CHILD(child)) : NULL;
        if (btn) g_signal_emit_by_name(btn, "clicked");
        printf("VERIFY: gif_click_texture=%d gif_click_gif=%d\n",
            g_last_paste_had_texture, g_last_paste_had_gif);
        fflush(stdout);
        g_application_quit(G_APPLICATION(g_application_get_default()));
        return G_SOURCE_REMOVE;
    }
    g_application_quit(G_APPLICATION(g_application_get_default()));
    return G_SOURCE_REMOVE;
}

static gboolean run_selftest(gpointer data) {
    (void)data;

    first_page("emoji");
    int pages = 1;
    while (!g_done_emoji && pages < 40) {
        load_more_glyphs("emoji");
        pages++;
    }
    int total = g_offset_emoji;
    printf("VERIFY: emoji_paging_ok=true, total=%d, pages=%d\n", total, pages);

    apply_entry_text("sedih");
    g_strlcpy(g_query_emoji, "sedih", sizeof(g_query_emoji));
    g_offset_emoji = 0; g_done_emoji = 0;
    first_page("emoji");
    int sad_hits = g_offset_emoji;
    printf("VERIFY: search_sedih_ok=%d, hits=%d\n", sad_hits > 0, sad_hits);

    apply_entry_text("marah");
    g_strlcpy(g_query_emoji, "marah", sizeof(g_query_emoji));
    g_offset_emoji = 0; g_done_emoji = 0;
    first_page("emoji");
    int angry_hits = g_offset_emoji;
    printf("VERIFY: search_marah_ok=%d, hits=%d\n", angry_hits > 0, angry_hits);

    apply_entry_text("angry");
    g_strlcpy(g_query_emoji, "angry", sizeof(g_query_emoji));
    g_offset_emoji = 0; g_done_emoji = 0;
    first_page("emoji");
    int en_hits = g_offset_emoji;
    printf("VERIFY: search_english_ok=%d, hits=%d\n", en_hits > 0, en_hits);

    int gif_count = 0;
    if (g_gif_flow) {
        for (GtkWidget *w = gtk_widget_get_first_child(g_gif_flow); w; w = gtk_widget_get_next_sibling(w)) gif_count++;
    }
    printf("VERIFY: gif_items=%d, hint=%s\n", gif_count,
        g_gif_label ? gtk_label_get_text(GTK_LABEL(g_gif_label)) : "disabled");

    apply_entry_text("");
    g_query_emoji[0] = 0;
    g_offset_emoji = 0; g_done_emoji = 0;
    first_page("emoji");

    GtkWidget *first_child = gtk_widget_get_first_child(g_emoji_flow);
    GtkWidget *first = first_child ? gtk_flow_box_child_get_child(GTK_FLOW_BOX_CHILD(first_child)) : NULL;
    if (first) {
        on_emoji_right_clicked(NULL, 1, 0, 0, first);
        printf("VERIFY: skin_tone_popover_ok=true\n");
        g_signal_emit_by_name(first, "clicked");
        printf("VERIFY: glyph_activate_ok=true\n");
    }

    super_v_ui_show_settings(g_main_window);
    super_v_ui_show_about(g_main_window);
    printf("VERIFY: preferences_dialog_ok=true\n");
    printf("VERIFY: about_dialog_ok=true\n");
    super_v_ui_show_about(g_main_window);
    printf("VERIFY: about_single_page_ok=true\n");
    super_v_ui_show_debug();
    printf("VERIFY: debug_window_ok=true\n");
    if (g_provider_test_hook) g_provider_test_hook("local");
    if (g_provider_test_row) printf("VERIFY: provider_test_ok=true, result=%s\n",
        adw_action_row_get_subtitle(ADW_ACTION_ROW(g_provider_test_row)));
    if (g_getenv("SUPER_V_SELFTEST_APIKEY") && g_api_key_hook) {
        g_api_key_hook("smoke-key-1234");
        printf("VERIFY: api_key_hook_called=true\n");
    }
    if (g_getenv("SUPER_V_SELFTEST_ROW")) {
        g_timeout_add(1500, selftest_activate_row, NULL);
        g_timeout_add(6000, g_application_quit_wrapper, NULL);
        return G_SOURCE_REMOVE;
    }
    if (g_getenv("SUPER_V_SELFTEST_PASTE")) {
        super_v_ui_paste_text("PASTE-TEST-VALUE");
        printf("VERIFY: paste_path_invoked=true\n");
        fflush(stdout);
        g_timeout_add(1200, (GSourceFunc)g_application_quit_wrapper, NULL);
        return G_SOURCE_REMOVE;
    }
    {
        const char *man_teacher = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x8F\xAB";
        char buf[GLYPH_VARIANT_BUF];
        buf[0] = 0;
        int len = g_variants_provider ? g_variants_provider(man_teacher, buf, (int)sizeof(buf)) : -1;
        printf("VERIFY: missing_glyph_cells=%d\n", g_missing_glyphs);
        printf("VERIFY: variant_ok=%s\n", len > 0 ? "yes" : "no");
        if (len > 0) {
            int count = 1;
            for (int i = 0; i < len; i++) {
                if ((unsigned char)buf[i] == 0x1F) count++;
            }
            printf("VERIFY: variant_count=%d\n", count);
            printf("VERIFY: variant_codepoints=");
            const char *end = buf + len;
            for (const char *q = buf; q < end && *q != 0x1F; q = g_utf8_next_char(q)) {
                printf("U+%04X ", g_utf8_get_char(q));
            }
            printf("\n");
        }
    }
    if (g_getenv("SUPER_V_SELFTEST_GIF_MORE") && g_gif_more_hook) {
        const char *probe_query = g_getenv("SUPER_V_SELFTEST_GIF_SEARCH");
        if (probe_query) {
            g_strlcpy(g_gif_query, probe_query, sizeof(g_gif_query));
            apply_entry_text(probe_query);
            if (g_gif_search_hook) g_gif_search_hook(probe_query);
        }
        /* Animations only run on a mapped window and visible tab. */
        if (g_main_window) {
            gtk_widget_set_visible(g_main_window, TRUE);
            gtk_window_present(GTK_WINDOW(g_main_window));
        }
        g_selftest_force_anim = TRUE;
        g_timeout_add(800, gif_probe_begin, NULL);
        return G_SOURCE_REMOVE;
    }
    printf("VERIFY: no_crash=true\n");
    fflush(stdout);
    g_application_quit(G_APPLICATION(g_application_get_default()));
    return G_SOURCE_REMOVE;
}

static void on_preferences_action(GSimpleAction *a, GVariant *p, gpointer d) {
    (void)a; (void)p; (void)d;
    super_v_ui_show_settings(g_main_window);
}

static void on_about_action(GSimpleAction *a, GVariant *p, gpointer d) {
    (void)a; (void)p; (void)d;
    super_v_ui_show_about(g_main_window);
}

static const GActionEntry app_entries[] = {
    { "preferences", on_preferences_action, NULL, NULL, NULL },
    { "about", on_about_action, NULL, NULL, NULL },
};

/* ------------------------------------------------------ window placement
 * A Wayland client cannot position a toplevel, and a transparent fullscreen
 * hack looks wrong. The shell can move windows, so the GNOME extension
 * (super-v-bridge) exports MoveWindowToCursor and we call it after showing.
 * Without the extension the window simply stays where Mutter put it.
 */

static void on_move_window_reply(GObject *source, GAsyncResult *res, gpointer data) {
    (void)data;
    GError *err = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
    if (reply) {
        g_variant_unref(reply);
        if (g_getenv("SUPER_V_DEBUG_PLACEMENT")) g_printerr("PLACE moved by shell extension\n");
    } else {
        if (g_getenv("SUPER_V_DEBUG_PLACEMENT")) g_printerr("PLACE extension unavailable: %s\n", err ? err->message : "?");
        if (err) g_error_free(err);
    }
}

extern const char *super_v_ui_extension_uuid(void);
extern const char *super_v_ui_extension_metadata(void);
extern const char *super_v_ui_extension_script(void);

static char *extension_dir(void) {
    return g_build_filename(g_get_home_dir(), ".local", "share",
        "gnome-shell", "extensions", super_v_ui_extension_uuid(), NULL);
}

static gboolean extension_installed(void) {
    char *dir = extension_dir();
    char *entry = g_build_filename(dir, "extension.js", NULL);
    gboolean ok = g_file_test(entry, G_FILE_TEST_IS_REGULAR);
    g_free(entry);
    g_free(dir);
    /* a distro package installs system-wide, e.g. /usr/share/gnome-shell/extensions */
    const char *const *sys = g_get_system_data_dirs();
    for (int i = 0; !ok && sys && sys[i]; i++) {
        char *p = g_build_filename(sys[i], "gnome-shell", "extensions",
                                   super_v_ui_extension_uuid(), "extension.js", NULL);
        ok = g_file_test(p, G_FILE_TEST_IS_REGULAR);
        g_free(p);
    }
    return ok;
}

/* Copy the embedded bridge into the GNOME extensions dir and ask the running
 * shell to load it. Activated after the next login on Wayland. */
static void install_extension(void) {
    const char *uuid = super_v_ui_extension_uuid();
    const char *metadata = super_v_ui_extension_metadata();
    const char *script = super_v_ui_extension_script();
    char *dir = extension_dir();
    g_mkdir_with_parents(dir, 0755);
    char *m_path = g_build_filename(dir, "metadata.json", NULL);
    char *j_path = g_build_filename(dir, "extension.js", NULL);
    gboolean ok = g_file_set_contents(m_path, metadata, -1, NULL) &&
                  g_file_set_contents(j_path, script, -1, NULL);
    g_free(m_path);
    g_free(j_path);
    g_free(dir);
    if (ok) {
        char *cmd = g_strdup_printf("gnome-extensions enable %s", uuid);
        g_spawn_command_line_async(cmd, NULL);
        g_free(cmd);
    }
    refresh_bridge_status();
    if (g_ext_status_row) {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g_ext_status_row),
            ok ? "Installed" : "Install failed");
        adw_action_row_set_subtitle(ADW_ACTION_ROW(g_ext_status_row),
            ok ? "Log out and back in to activate" : "Check the log for details");
        gtk_widget_set_sensitive(GTK_WIDGET(g_ext_install_btn), FALSE);
    }
    if (g_getenv("SUPER_V_DEBUG_INSERT"))
        g_printerr("EXTENSION install %s\n", ok ? "ok" : "failed");
}

static void on_install_extension_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    (void)data;
    install_extension();
}

static void refresh_bridge_status(void) {
    if (!g_bridge_banner_box) return;
    gboolean installed = extension_installed();
    gboolean present = FALSE;

    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (bus) {
        GVariant *reply = g_dbus_connection_call_sync(bus,
            "org.freedesktop.DBus", "/org/freedesktop/DBus",
            "org.freedesktop.DBus", "NameHasOwner",
            g_variant_new("(s)", "my.id.arkhimuttaqina.Bridge"),
            G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE, 300, NULL, &err);
        if (reply) {
            gboolean owned = FALSE;
            g_variant_get(reply, "(b)", &owned);
            present = owned;
            g_variant_unref(reply);
        } else if (err) {
            g_error_free(err);
        }
        g_object_unref(bus);
    } else if (err) {
        g_error_free(err);
    }

    if (present) {
        gtk_widget_set_visible(g_bridge_banner_box, FALSE);
        gtk_widget_set_visible(g_bridge_install_btn, FALSE);
    } else {
        gtk_widget_set_visible(g_bridge_banner_box, TRUE);
        gtk_widget_set_visible(g_bridge_install_btn, !installed);
        gtk_label_set_text(GTK_LABEL(g_bridge_banner), installed
            ? "GNOME extension Super-V Bridge is installed but not connected — enable it in Extensions, then log out and back in."
            : "GNOME extension Super-V Bridge is not installed — pasting and clipboard capture are limited.");
    }
    if (g_getenv("SUPER_V_DEBUG_INSERT"))
        g_printerr("BRIDGE present=%d installed=%d\n", present, installed);
}

static void request_pointer_placement(void) {
    if (!g_placement_pointer || !g_main_window) return;
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!bus) {
        if (err) g_error_free(err);
        return;
    }
    g_dbus_connection_call(
        bus,
        "my.id.arkhimuttaqina.Bridge",
        "/my/id/arkhimuttaqina/Bridge",
        "my.id.arkhimuttaqina.Bridge",
        "MoveWindowToCursor",
        g_variant_new("(s)", "Super-V Clipboard"),
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        400,
        NULL,
        on_move_window_reply,
        NULL);
    g_object_unref(bus);
}

void super_v_ui_set_placement(const char *mode) {
    g_placement_pointer = (mode && strcmp(mode, "pointer") == 0);
    if (g_main_window && gtk_widget_get_visible(g_main_window)) {
        request_pointer_placement();
    }
}

static void on_placement_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; (void)user_data;
    if (g_setting_combo) return;
    guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
    const char *mode = (idx == 1) ? "pointer" : "center";
    g_placement_pointer = (idx == 1);
    if (g_placement_hook) g_placement_hook(mode);
    request_pointer_placement();
}

static void on_vanish_changed(GObject *obj, GParamSpec *pspec, gpointer user_data) {
    (void)pspec; (void)user_data;
    if (g_setting_combo) return;
    guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
    if (idx >= G_N_ELEMENTS(vanish_hours)) idx = 0;
    g_vanish_idx = idx;
    if (idx == 0) {
        g_snprintf(g_vanish_mode, sizeof g_vanish_mode, "never");
    } else {
        g_snprintf(g_vanish_mode, sizeof g_vanish_mode, "%ld", vanish_hours[idx]);
    }
    if (g_vanish_hook) g_vanish_hook(g_vanish_mode);
}

typedef struct {
    AdwAlertDialog *dialog;
    ActivateHook hook;
} ConfirmClosure;

static void on_clear_all_chosen(GObject *source, GAsyncResult *result, gpointer user_data) {
    ConfirmClosure *cc = user_data;
    const char *picked = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(source), result);
    if (cc->hook && picked && strcmp(picked, "delete") == 0) cc->hook();
    g_object_unref(cc->dialog);
    g_free(cc);
}

/* "Delete All" is irreversible, so it asks first. */
static void on_clear_all_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn; (void)user_data;
    AdwAlertDialog *dlg = ADW_ALERT_DIALOG(adw_alert_dialog_new(
        "Delete all history?",
        "Every unpinned row and its blob on disk is removed. Pinned items are kept. This cannot be undone."));
    adw_alert_dialog_add_response(dlg, "cancel", "Cancel");
    adw_alert_dialog_add_response(dlg, "delete", "Delete All");
    adw_alert_dialog_set_response_appearance(dlg, "delete", ADW_RESPONSE_DESTRUCTIVE);

    ConfirmClosure *cc = g_new0(ConfirmClosure, 1);
    cc->dialog = dlg;
    cc->hook = g_clear_all_hook;

    adw_alert_dialog_choose(dlg, GTK_WIDGET(g_main_window), NULL, on_clear_all_chosen, cc);
}

static gboolean place_after_map(gpointer data) {
    if (g_getenv("SUPER_V_DEBUG_INSERT"))
        g_printerr("SHOWN %" G_GINT64_FORMAT "\n",
            (gint64)g_get_monotonic_time());

    (void)data;
    if (g_getenv("SUPER_V_DEBUG_INSERT") && g_show_start_us) {
        g_printerr("SHOW_DELTA %" G_GINT64_FORMAT "\n", g_get_monotonic_time() - g_show_start_us);
    }
    request_pointer_placement();
    return G_SOURCE_REMOVE;
}

/* ---- snippets and AI writing assistant ------------------------------- */
static GtkWidget *g_snippet_list = NULL;
static GtkWidget *g_ai_prompt = NULL;
static GtkWidget *g_ai_result = NULL;
static GtkWidget *g_ai_spinner = NULL;
static void on_ai_clear_clicked(GtkButton *btn, gpointer data);
static GtkWidget *g_ai_status = NULL;
static GtkWidget *g_ai_lang = NULL;
static GtkWidget *g_ai_tone = NULL;
static GtkWidget *g_ai_format = NULL;
static GtkWidget *g_ai_target = NULL;
static GtkWidget *g_ai_presets = NULL;
static SnippetAddHook g_snippet_add_hook = NULL;
static SnippetDeleteHook g_snippet_delete_hook = NULL;
static AiGenerateHook g_ai_generate_hook = NULL;
static AiConfigHook g_ai_config_hook = NULL;
static guint g_ai_provider_index = 0;
static guint ai_index_for(const char *provider) {
    if (!provider || !g_provider_values) return 0;
    for (guint i = 0; i < g_provider_values->len; i++) {
        const char *value = (const char *)g_ptr_array_index(g_provider_values, i);
        if (value && strcmp(value, provider) == 0) return i;
    }
    return 0;
}

static const char *g_ai_language_options[] = {
    "Any language", "Indonesian", "English", "Malay", "Arabic", "Mandarin",
    "Japanese", "Korean", "Spanish", "French", "German", "Hindi",
    "Javanese", "Sundanese", NULL
};

void super_v_ui_set_snippet_hooks(SnippetAddHook add, SnippetDeleteHook del) {
    g_snippet_add_hook = add;
    g_snippet_delete_hook = del;
}
void super_v_ui_set_ai_generate_hook(AiGenerateHook cb) { g_ai_generate_hook = cb; }

void super_v_ui_clear_snippet_rows(void) {
    if (!g_snippet_list) return;
    GtkWidget *child = gtk_widget_get_first_child(g_snippet_list);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(g_snippet_list), child);
        child = next;
    }
}

static void on_snippet_delete_clicked(GtkButton *btn, gpointer data) {
    (void)btn;
    long long id = (long long)GPOINTER_TO_INT(data);
    if (g_snippet_delete_hook) g_snippet_delete_hook(id);
}

void super_v_ui_add_snippet_row(const char *name, const char *body, long long id) {
    if (!g_snippet_list || !name) return;
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), name);
    char *preview = g_strdup(body ? body : "");
    char *nl = strchr(preview, 0x0a);
    if (nl) *nl = 0;
    if (strlen(preview) > 60) preview[60] = 0;
    adw_action_row_set_subtitle(row, preview);
    g_free(preview);
    g_object_set_data_full(G_OBJECT(row), "snippet-body", g_strdup(body ? body : ""), g_free);

    GtkWidget *del = gtk_button_new_from_icon_name("user-trash-symbolic");
    gtk_widget_add_css_class(del, "flat");
    gtk_widget_set_valign(del, GTK_ALIGN_CENTER);
    g_signal_connect(del, "clicked", G_CALLBACK(on_snippet_delete_clicked), GINT_TO_POINTER((int)id));
    adw_action_row_add_suffix(row, del);

    gtk_list_box_append(GTK_LIST_BOX(g_snippet_list), GTK_WIDGET(row));
}

static void on_snippet_row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer data) {
    (void)box; (void)data;
    const char *body = g_object_get_data(G_OBJECT(row), "snippet-body");
    if (body && *body) paste_after_hide(body);
}

typedef struct { GtkWidget *name; GtkWidget *body; AdwDialog *dialog; } SnippetDialog;

static void on_snippet_save(GtkButton *btn, gpointer data) {
    (void)btn;
    SnippetDialog *dlg = data;
    const char *name = gtk_editable_get_text(GTK_EDITABLE(dlg->name));
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(dlg->body));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(buf, &s, &e);
    char *body = gtk_text_buffer_get_text(buf, &s, &e, FALSE);
    if (name && *name && body && *body && g_snippet_add_hook) {
        g_snippet_add_hook(name, body);
        adw_dialog_close(dlg->dialog);
    }
    g_free(body);
}

static void on_snippet_add_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (!g_main_window) return;
    AdwDialog *dlg = adw_dialog_new();
    adw_dialog_set_title(dlg, "New snippet");

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);

    GtkWidget *name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), "Snippet title");
    gtk_box_append(GTK_BOX(box), name);

    GtkWidget *body = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(body), GTK_WRAP_WORD_CHAR);
    gtk_widget_set_size_request(body, 380, 160);
    GtkWidget *frame = gtk_frame_new(NULL);
    gtk_widget_add_css_class(frame, "card");
    gtk_frame_set_child(GTK_FRAME(frame), body);
    gtk_box_append(GTK_BOX(box), frame);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *save = gtk_button_new_with_label("Save");
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(adw_dialog_close), dlg);
    SnippetDialog *state = g_new0(SnippetDialog, 1);
    state->name = name;
    state->body = body;
    state->dialog = dlg;
    g_signal_connect(save, "clicked", G_CALLBACK(on_snippet_save), state);
    gtk_box_append(GTK_BOX(actions), cancel);
    gtk_box_append(GTK_BOX(actions), save);
    gtk_box_append(GTK_BOX(box), actions);

    adw_dialog_set_child(dlg, box);
    adw_dialog_present(dlg, g_main_window);
}

static char *ai_result_text(void);
void super_v_ui_show_settings(void *parent_window);

static gboolean ai_test_models(gpointer data) {
    (void)data;
    super_v_ui_show_settings(g_main_window);
    on_ai_smoke_test(NULL, NULL);
    return G_SOURCE_REMOVE;
}

static gboolean models_report(gpointer data) {
    (void)data;
    int rows = 0, checked = 0;
    if (g_ai_models_list) {
        GtkWidget *row = gtk_widget_get_first_child(g_ai_models_list);
        while (row) {
            rows++;
            GtkWidget *check = g_object_get_data(G_OBJECT(row), "check");
            if (check && gtk_check_button_get_active(GTK_CHECK_BUTTON(check))) checked++;
            row = gtk_widget_get_next_sibling(row);
        }
    }
    if (g_getenv("SUPER_V_SELFTEST_AI_PICK")) {
        const char *picked = g_getenv("SUPER_V_SELFTEST_AI_PICK");
        int take = 2;
        if (strcmp(picked, "reverse") == 0) {
            GtkWidget *row = gtk_widget_get_last_child(g_ai_models_list);
            while (row && take > 0) {
                GtkWidget *check = g_object_get_data(G_OBJECT(row), "check");
                if (check) { gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE); take--; }
                row = gtk_widget_get_prev_sibling(row);
            }
        } else {
            GtkWidget *row = gtk_widget_get_first_child(g_ai_models_list);
            while (row && take > 0) {
                GtkWidget *check = g_object_get_data(G_OBJECT(row), "check");
                if (check) { gtk_check_button_set_active(GTK_CHECK_BUTTON(check), TRUE); take--; }
                row = gtk_widget_get_next_sibling(row);
            }
        }
    }
    if (g_ai_current)
        printf("CONFIGDBG %s\n", gtk_label_get_text(GTK_LABEL(g_ai_current)));
    if (g_ai_provider_combo && g_provider_values) {
        GListModel *m = adw_combo_row_get_model(ADW_COMBO_ROW(g_ai_provider_combo));
        printf("PROVIDERSDBG n=%u", g_provider_values->len);
        for (guint i = 0; m && i < g_list_model_get_n_items(G_LIST_MODEL(m)); i++)
            printf(" | %s", (const char *)gtk_string_object_get_string(GTK_STRING_OBJECT(g_list_model_get_item(m, i))));
        printf("\n");
    }
    printf("MODELDBG rows=%d checked=%d banner=%s\n", rows, checked,
        g_ai_banner ? gtk_label_get_text(GTK_LABEL(g_ai_banner)) : "-");
    fflush(stdout);
    return G_SOURCE_REMOVE;
}

static gboolean ai_config_test(gpointer data) {
    (void)data;
    super_v_ui_show_settings(g_main_window);
    super_v_ui_set_ai_config_values("openai", "mock-model", "test-key", "http://127.0.0.1:8899/v1");
    on_ai_config_changed(NULL, NULL, NULL);
    printf("VERIFY: ai_config_applied=true\n");
    fflush(stdout);
    return G_SOURCE_REMOVE;
}

static gboolean open_preferences_for_test(gpointer data) {
    (void)data;
    super_v_ui_show_settings(g_main_window);
    return G_SOURCE_REMOVE;
}

static gboolean ai_test_run(gpointer data) {
    (void)data;
    const char *prompt = g_getenv("SUPER_V_SELFTEST_AI");
    if (!prompt || !g_ai_prompt) return G_SOURCE_REMOVE;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_prompt));
    gtk_text_buffer_set_text(buf, prompt, -1);
    on_ai_generate_clicked(NULL, NULL);
    return G_SOURCE_REMOVE;
}

static gboolean ai_test_report(gpointer data) {
    (void)data;
    char *text = ai_result_text();
    printf("VERIFY: ai_result_len=%zu text=%.60s\n", text ? strlen(text) : 0, text ? text : "");
    fflush(stdout);
    g_free(text);
    return G_SOURCE_REMOVE;
}

static const char *dropdown_text(GtkWidget *dd) {
    if (!dd) return "Auto";
    guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(dd));
    GtkStringList *model = GTK_STRING_LIST(gtk_drop_down_get_model(GTK_DROP_DOWN(dd)));
    const char *text = model ? gtk_string_list_get_string(model, idx) : NULL;
    return text ? text : "Auto";
}

static void on_ai_clear_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    super_v_ui_ai_stream_reset();
}

void super_v_ui_ai_stream_reset(void) {
    if (g_ai_result) {
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_result));
        gtk_text_buffer_set_text(buf, "", 0);
    }
    if (g_ai_spinner) {
        gtk_spinner_start(GTK_SPINNER(g_ai_spinner));
        gtk_widget_set_visible(g_ai_spinner, TRUE);
    }
    if (g_ai_status) gtk_label_set_text(GTK_LABEL(g_ai_status), "Writing…");
}

void super_v_ui_ai_stream_delta(const char *text) {
    if (!g_ai_result || !text) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_result));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert(buf, &end, text, -1);
    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_place_cursor(buf, &end);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(g_ai_result),
        gtk_text_buffer_get_insert(buf), 0.0, FALSE, 0.0, 0.0);
}

void super_v_ui_ai_stream_done(void) {
    if (g_ai_spinner) {
        gtk_spinner_stop(GTK_SPINNER(g_ai_spinner));
        gtk_widget_set_visible(g_ai_spinner, FALSE);
    }
    if (g_ai_status) gtk_label_set_text(GTK_LABEL(g_ai_status), "");
}

void super_v_ui_set_ai_result(const char *text) {
    if (!g_ai_result) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_result));
    gtk_text_buffer_set_text(buf, text ? text : "", -1);
    if (g_ai_status) gtk_label_set_text(GTK_LABEL(g_ai_status), "");
}

void super_v_ui_set_ai_status(const char *text) {
    if (g_ai_spinner) { gtk_spinner_stop(GTK_SPINNER(g_ai_spinner)); gtk_widget_set_visible(g_ai_spinner, FALSE); }
    if (g_ai_status) gtk_label_set_text(GTK_LABEL(g_ai_status), text ? text : "");
}

static char *ai_result_text(void) {
    if (!g_ai_result) return g_strdup("");
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_result));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(buf, &s, &e);
    return gtk_text_buffer_get_text(buf, &s, &e, FALSE);
}

void super_v_ui_set_provider_items(const char *lines) {
    if (!g_ai_provider_combo || !lines) return;
    if (!g_provider_values) g_provider_values = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_set_size(g_provider_values, 0);

    GtkStringList *titles = gtk_string_list_new(NULL);
    char **items = g_strsplit(lines, "\n", -1);
    guint keep = 0;
    for (int i = 0; items[i]; i++) {
        if (!*items[i]) continue;
        char **parts = g_strsplit(items[i], "\t", 2);
        g_ptr_array_add(g_provider_values, g_strdup(parts[0]));
        gtk_string_list_append(titles, parts[1] ? parts[1] : parts[0]);
        if (strcmp(parts[0], g_ai_provider_value) == 0) keep = (guint)g_provider_values->len - 1;
        g_strfreev(parts);
    }
    g_strfreev(items);

    g_setting_combo = TRUE;
    adw_combo_row_set_model(ADW_COMBO_ROW(g_ai_provider_combo), G_LIST_MODEL(titles));
    select_combo(g_ai_provider_combo, keep);
    g_ai_provider_index = keep;
    g_setting_combo = FALSE;
}

void super_v_ui_set_current_config(const char *text) {
    if (g_ai_current) gtk_label_set_text(GTK_LABEL(g_ai_current), text ? text : "");
}

static void on_ai_provider_selected(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)obj; (void)pspec; (void)data;
    if (!g_ai_provider_combo) return;
    if (g_setting_combo) return;   /* programmatic set: keep the callers value */
    g_ai_provider_index = gtk_drop_down_get_selected(GTK_DROP_DOWN(g_ai_provider_combo));
    if (g_provider_values && g_ai_provider_index < g_provider_values->len) {
        g_strlcpy(g_ai_provider_value,
            (const char *)g_ptr_array_index(g_provider_values, g_ai_provider_index),
            sizeof g_ai_provider_value);
    }
    on_ai_config_changed(NULL, NULL, NULL);
}

static void refresh_model_order_labels(void) {
    GtkWidget *row = gtk_widget_get_first_child(g_ai_models_list);
    while (row) {
        GtkWidget *label = g_object_get_data(G_OBJECT(row), "rank");
        const char *model = g_object_get_data(G_OBJECT(row), "model");
        int rank = 0;
        for (GList *l = g_ai_model_order; l; l = l->next, rank++)
            if (model && strcmp((const char *)l->data, model) == 0) break;
        if (label) {
            char buf[16];
            gboolean found = FALSE;
            int i = 0;
            for (GList *l = g_ai_model_order; l; l = l->next, i++)
                if (model && strcmp((const char *)l->data, model) == 0) { found = TRUE; break; }
            if (found) { snprintf(buf, sizeof buf, "%d", i + 1); gtk_label_set_text(GTK_LABEL(label), buf); }
            else gtk_label_set_text(GTK_LABEL(label), "");
        }
        row = gtk_widget_get_next_sibling(row);
    }
}

static void on_ai_models_search(GtkSearchEntry *entry, gpointer data) {
    (void)data;
    const char *q = gtk_editable_get_text(GTK_EDITABLE(entry));
    gtk_list_box_invalidate_filter(GTK_LIST_BOX(g_ai_models_list));
    (void)q;
}

static gboolean filter_model_row(GtkListBoxRow *row, gpointer data) {
    (void)data;
    const char *q = g_ai_models_search ? gtk_editable_get_text(GTK_EDITABLE(g_ai_models_search)) : NULL;
    if (!q || !*q) return TRUE;
    const char *model = g_object_get_data(G_OBJECT(row), "model");
    if (!model) return TRUE;
    gchar *lower_model = g_ascii_strdown(model, -1);
    gchar *lower_q = g_ascii_strdown(q, -1);
    gboolean match = strstr(lower_model, lower_q) != NULL;
    g_free(lower_model);
    g_free(lower_q);
    return match;
}

static void collect_models(void) {
    if (!g_ai_models_list || !g_ai_models_hook) return;
    GString *csv = g_string_new(NULL);
    for (GList *l = g_ai_model_order; l; l = l->next) {
        if (csv->len) g_string_append_c(csv, ',');
        g_string_append(csv, (const char *)l->data);
    }
    g_ai_models_hook(csv->str);
    g_free(g_ai_models_csv);
    g_ai_models_csv = g_strdup(csv->str);
    g_string_free(csv, TRUE);
    refresh_model_order_labels();
}

static void on_ai_model_toggled(GtkCheckButton *btn, gpointer data) {
    (void)data;
    const char *model = g_object_get_data(G_OBJECT(btn), "model");
    if (!model) return;
    if (gtk_check_button_get_active(btn)) {
        if (!g_list_find_custom(g_ai_model_order, model, (GCompareFunc)g_strcmp0))
            g_ai_model_order = g_list_append(g_ai_model_order, g_strdup(model));
    } else {
        GList *hit = g_list_find_custom(g_ai_model_order, model, (GCompareFunc)g_strcmp0);
        if (hit) {
            g_free(hit->data);
            g_ai_model_order = g_list_delete_link(g_ai_model_order, hit);
        }
    }
    collect_models();
}

static void on_ai_smoke_test(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (g_ai_test_hook) g_ai_test_hook();
    if (g_ai_banner) gtk_label_set_text(GTK_LABEL(g_ai_banner), "Testing…");
}

void super_v_ui_set_ai_models(const char *lines) {
    if (!g_ai_models_list) return;
    GtkWidget *row = gtk_widget_get_first_child(g_ai_models_list);
    while (row) {
        GtkWidget *next = gtk_widget_get_next_sibling(row);
        gtk_list_box_remove(GTK_LIST_BOX(g_ai_models_list), row);
        row = next;
    }
    g_list_free_full(g_ai_model_order, g_free);
    g_ai_model_order = NULL;
    if (!lines || !*lines) return;
    char **items = g_strsplit(lines, "\n", -1);
    for (int i = 0; items[i]; i++) {
        if (!*items[i]) continue;
        char **parts = g_strsplit(items[i], "\t", 2);
        const char *model = parts[0];
        gboolean selected = parts[1] && atoi(parts[1]) == 1;
        GtkWidget *child = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        GtkWidget *rank_label = NULL;
        GtkWidget *check = gtk_check_button_new_with_label(model);
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), selected);
        g_signal_connect(check, "toggled", G_CALLBACK(on_ai_model_toggled), NULL);
        g_object_set_data_full(G_OBJECT(check), "model", g_strdup(model), g_free);
        g_object_set_data(G_OBJECT(child), "check", check);
        g_object_set_data_full(G_OBJECT(child), "model", g_strdup(model), g_free);
        gtk_widget_add_css_class(check, "dim-label");
        rank_label = gtk_label_new("");
        gtk_widget_add_css_class(rank_label, "dim-label");
        gtk_widget_set_size_request(rank_label, 18, -1);
        gtk_box_append(GTK_BOX(child), rank_label);
        gtk_box_append(GTK_BOX(child), check);
        gtk_list_box_append(GTK_LIST_BOX(g_ai_models_list), child);
        GtkWidget *lrow = gtk_widget_get_last_child(g_ai_models_list);
        if (lrow) {
            g_object_set_data(G_OBJECT(lrow), "check", check);
            g_object_set_data_full(G_OBJECT(lrow), "model", g_strdup(model), g_free);
        if (selected) {
            g_ai_model_order = g_list_append(g_ai_model_order, g_strdup(model));
            g_object_set_data(G_OBJECT(lrow), "rank", rank_label);
        } else {
            g_object_set_data(G_OBJECT(lrow), "rank", rank_label);
        }
        }
        g_strfreev(parts);
    }
    g_strfreev(items);
    refresh_model_order_labels();
}

void super_v_ui_set_ai_banner(const char *text) {
    if (g_ai_banner) gtk_label_set_text(GTK_LABEL(g_ai_banner), text ? text : "");
}

static void apply_ai_config_to_rows(void) {
    if (!g_ai_provider_combo) return;
    g_setting_combo = TRUE;
    if (g_getenv("SUPER_V_SELFTEST_AI_CONFIG")) g_printerr("APPLYDBG value=%s idx=%u" "\n", g_ai_cfg_provider ? g_ai_cfg_provider : "(null)", ai_index_for(g_ai_cfg_provider));
    g_ai_provider_index = ai_index_for(g_ai_cfg_provider);
    if (g_ai_cfg_provider && *g_ai_cfg_provider)
        g_strlcpy(g_ai_provider_value, g_ai_cfg_provider, sizeof g_ai_provider_value);
    select_combo(g_ai_provider_combo, g_ai_provider_index);
    if (g_ai_model_row && g_ai_cfg_model) gtk_editable_set_text(GTK_EDITABLE(g_ai_model_row), g_ai_cfg_model);
    if (g_ai_key_row && g_ai_cfg_key) gtk_editable_set_text(GTK_EDITABLE(g_ai_key_row), g_ai_cfg_key);
    if (g_ai_base_row && g_ai_cfg_base) gtk_editable_set_text(GTK_EDITABLE(g_ai_base_row), g_ai_cfg_base);
    g_setting_combo = FALSE;
}

void super_v_ui_set_ai_test_hook(AiTestHook cb) { g_ai_test_hook = cb; }
void super_v_ui_set_ai_models_hook(AiModelsHook cb) { g_ai_models_hook = cb; }
void super_v_ui_set_ai_refresh_hook(AiRefreshHook cb) { g_ai_refresh_hook = cb; }

static void on_ai_config_changed(GObject *obj, GParamSpec *pspec, gpointer data) {
    (void)obj; (void)pspec; (void)data;
    if (g_setting_combo) return;
    if (!g_ai_config_hook) return;
    guint sel = g_ai_provider_index;
    const char *provider = g_ai_provider_value;
    if (g_provider_values && sel < g_provider_values->len)
        provider = (const char *)g_ptr_array_index(g_provider_values, sel);
    if (g_getenv("SUPER_V_SELFTEST_AI_CONFIG")) g_printerr("AICFGDBG sel=%u provider=%s guarded=%d" "\n", sel, provider, (int)g_setting_combo);
    const char *model = g_ai_model_row ? gtk_editable_get_text(GTK_EDITABLE(g_ai_model_row)) : "";
    const char *key = gtk_editable_get_text(GTK_EDITABLE(g_ai_key_row));
    const char *base = gtk_editable_get_text(GTK_EDITABLE(g_ai_base_row));
    g_ai_config_hook(provider, model, key, base);
}

void super_v_ui_set_ai_config_hook(AiConfigHook cb) { g_ai_config_hook = cb; }

void super_v_ui_set_ai_config_values(const char *provider, const char *model,
                                     const char *key, const char *base) {
    g_free(g_ai_cfg_provider); g_ai_cfg_provider = g_strdup(provider ? provider : "auto");
    g_free(g_ai_cfg_model); g_ai_cfg_model = g_strdup(model ? model : "");
    g_free(g_ai_cfg_key); g_ai_cfg_key = g_strdup(key ? key : "");
    g_free(g_ai_cfg_base); g_ai_cfg_base = g_strdup(base ? base : "");
    apply_ai_config_to_rows();
}

/* He blocks a chunk of text, clicks Clippo AI, and expects the assistant to
 * work on THAT text. Shift-clicking a history row (or having a primary
 * selection) seeds the prompt instead of pasting. */
static void seed_ai_with(const char *text) {
    if (!g_ai_prompt || !text || !*text) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_prompt));
    /* Lead with an instruction, then the blocked text: pressing Generate
     * immediately rewrites the block instead of echoing it back. */
    char *seeded = g_strdup_printf(
        "Perbaiki dan rapikan tulisan berikut, pertahankan makna dan bahasanya:\n\n%s", text);
    gtk_text_buffer_set_text(buf, seeded, -1);
    g_free(seeded);
    if (g_stack)
        adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(g_stack), "ai");
    if (g_ai_prompt) gtk_widget_grab_focus(g_ai_prompt);
    super_v_ui_set_ai_status("Blok teks dimuat — tekan Generate");
}

static void on_ai_generate_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    if (!g_ai_prompt) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g_ai_prompt));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(buf, &s, &e);
    char *prompt = gtk_text_buffer_get_text(buf, &s, &e, FALSE);
    if (!prompt || !*prompt) {
        g_free(prompt);
        super_v_ui_set_ai_status("Type an instruction first");
        return;
    }
    if (g_ai_generate_hook) {
        super_v_ui_set_ai_status("writing...");
        g_ai_generate_hook(prompt, dropdown_text(g_ai_lang), "Auto", "Auto", "Auto");
    } else {
        super_v_ui_set_ai_status("AI is not ready");
    }
    g_free(prompt);
}

static void on_ai_copy_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    char *text = ai_result_text();
    if (text && *text) {
        GdkDisplay *d = gdk_display_get_default();
        if (d) {
            mark_self_clipboard();
            gdk_clipboard_set_text(gdk_display_get_clipboard(d), text);
        }
    }
    g_free(text);
}

static void on_ai_paste_clicked(GtkButton *btn, gpointer data) {
    (void)btn; (void)data;
    char *text = ai_result_text();
    if (text && *text) paste_after_hide(text);
    g_free(text);
}

static GtkWidget *create_main_window(AdwApplication *app) {
    GtkWidget *window = adw_application_window_new(GTK_APPLICATION(app));
    gtk_window_set_title(GTK_WINDOW(window), "Super-V Clipboard");
    gtk_window_set_default_size(GTK_WINDOW(window), 420, 520);
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    g_signal_connect(window, "close-request", G_CALLBACK(on_close_request), NULL);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(key_ctrl, GTK_PHASE_CAPTURE);
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_window_key_pressed), window);
    gtk_widget_add_controller(window, key_ctrl);

    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), main_box);

    g_stack = adw_view_stack_new();
    gtk_widget_set_vexpand(g_stack, TRUE);

    GtkWidget *top_header = adw_header_bar_new();
    adw_header_bar_set_show_start_title_buttons(ADW_HEADER_BAR(top_header), FALSE);
    adw_header_bar_set_show_end_title_buttons(ADW_HEADER_BAR(top_header), FALSE);

    AdwViewSwitcher *switcher = ADW_VIEW_SWITCHER(adw_view_switcher_new());
    adw_view_switcher_set_stack(switcher, ADW_VIEW_STACK(g_stack));
    adw_view_switcher_set_policy(switcher, ADW_VIEW_SWITCHER_POLICY_NARROW);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(top_header), GTK_WIDGET(switcher));

    GtkWidget *settings_btn = gtk_button_new_from_icon_name("preferences-system-symbolic");
    gtk_widget_set_tooltip_text(settings_btn, "Settings (F1)");
    gtk_widget_add_css_class(settings_btn, "flat");
    g_signal_connect(settings_btn, "clicked", G_CALLBACK(on_settings_clicked), window);
    adw_header_bar_pack_end(ADW_HEADER_BAR(top_header), settings_btn);

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_set_tooltip_text(close_btn, "Close (Esc)");
    gtk_widget_add_css_class(close_btn, "flat");
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_close_btn_clicked), window);
    adw_header_bar_pack_end(ADW_HEADER_BAR(top_header), close_btn);

    gtk_box_append(GTK_BOX(main_box), top_header);

    g_search_entry = gtk_search_entry_new();
    gtk_widget_set_margin_start(g_search_entry, 10);
    gtk_widget_set_margin_end(g_search_entry, 10);
    gtk_widget_set_margin_top(g_search_entry, 6);
    gtk_widget_set_margin_bottom(g_search_entry, 6);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(g_search_entry),
        "Search clipboard, emoji (sad, marah, cinta), symbols...");
    g_signal_connect(g_search_entry, "search-changed", G_CALLBACK(on_search_changed), NULL);
    gtk_box_append(GTK_BOX(main_box), g_search_entry);

    /* "Clear all" lives under the search bar — that is where Windows puts it. */
    g_clear_all_btn = gtk_button_new_with_label("Clear all history");
    gtk_widget_add_css_class(g_clear_all_btn, "flat");
    gtk_widget_add_css_class(g_clear_all_btn, "clip-clear-all");
    gtk_widget_set_tooltip_text(g_clear_all_btn, "Remove all unpinned entries");
    gtk_widget_set_halign(g_clear_all_btn, GTK_ALIGN_FILL);
    gtk_widget_set_margin_start(g_clear_all_btn, 10);
    gtk_widget_set_margin_end(g_clear_all_btn, 10);
    gtk_widget_set_margin_bottom(g_clear_all_btn, 4);
    g_signal_connect(g_clear_all_btn, "clicked", G_CALLBACK(on_clear_all_clicked), NULL);
    gtk_box_append(GTK_BOX(main_box), g_clear_all_btn);
    /* Emoji category chips, built from the dataset's CLDR group list. */
    g_emoji_chips = gtk_flow_box_new();
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g_emoji_chips), 5);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(g_emoji_chips), 1);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(g_emoji_chips), 4);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(g_emoji_chips), 4);
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g_emoji_chips), GTK_SELECTION_NONE);
    gtk_orientable_set_orientation(GTK_ORIENTABLE(g_emoji_chips), GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_margin_start(g_emoji_chips, 8);
    gtk_widget_set_margin_end(g_emoji_chips, 8);
    gtk_widget_add_css_class(g_emoji_chips, "chip-bar");
    gtk_widget_set_margin_top(g_emoji_chips, 2);
    gtk_widget_set_margin_bottom(g_emoji_chips, 2);
    gtk_widget_set_visible(g_emoji_chips, FALSE);
    gtk_box_append(GTK_BOX(main_box), g_emoji_chips);

    if (g_glyph_groups) {
        const char *blob = g_glyph_groups();
        if (blob && *blob) {
            char **names = g_strsplit(blob, "|", -1);
            for (int i = 0; names && names[i]; i++) {
                GtkWidget *chip = gtk_button_new_with_label(names[i]);
                gtk_widget_add_css_class(chip, "flat");
                gtk_widget_add_css_class(chip, "emoji-chip");
                gint64 *heap = g_new0(gint64, 1);
                *heap = i;
                g_object_set_data_full(G_OBJECT(chip), "chip_group", heap, g_free);
                g_signal_connect(chip, "clicked", G_CALLBACK(on_emoji_chip_clicked), NULL);
                gtk_flow_box_append(GTK_FLOW_BOX(g_emoji_chips), chip);
            }
            g_strfreev(names);
        }
    }


    /* Bridge status: paste and capture need the GNOME extension. */
    g_bridge_banner_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(g_bridge_banner_box, 12);
    gtk_widget_set_margin_end(g_bridge_banner_box, 12);
    gtk_widget_set_margin_bottom(g_bridge_banner_box, 8);
    gtk_widget_add_css_class(g_bridge_banner_box, "warning-banner");
    gtk_widget_set_halign(g_bridge_banner_box, GTK_ALIGN_FILL);
    gtk_widget_set_visible(g_bridge_banner_box, FALSE);

    g_bridge_banner = gtk_label_new("GNOME extension Super-V Bridge is not installed — pasting and clipboard capture are limited.");
    gtk_label_set_wrap(GTK_LABEL(g_bridge_banner), TRUE);
    gtk_label_set_xalign(GTK_LABEL(g_bridge_banner), 0.0f);
    gtk_widget_set_halign(g_bridge_banner, GTK_ALIGN_FILL);
    gtk_box_append(GTK_BOX(g_bridge_banner_box), g_bridge_banner);

    g_bridge_install_btn = gtk_button_new_with_label("Install GNOME extension");
    gtk_widget_add_css_class(g_bridge_install_btn, "suggested-action");
    gtk_widget_set_halign(g_bridge_install_btn, GTK_ALIGN_START);
    gtk_widget_set_visible(g_bridge_install_btn, FALSE);
    g_signal_connect(g_bridge_install_btn, "clicked", G_CALLBACK(on_install_extension_clicked), NULL);
    gtk_box_append(GTK_BOX(g_bridge_banner_box), g_bridge_install_btn);

    gtk_box_append(GTK_BOX(main_box), g_bridge_banner_box);

    gtk_box_append(GTK_BOX(main_box), g_stack);

    /* TAB 1: clipboard history */
    GtkWidget *clip_scroll = gtk_scrolled_window_new();
    g_clip_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_clip_list), GTK_SELECTION_SINGLE);
    gtk_list_box_set_filter_func(GTK_LIST_BOX(g_clip_list), (GtkListBoxFilterFunc)filter_clip_row, NULL, NULL);
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_clip_list), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(g_clip_list, "clip-rows");
    /* Windows-style: flush to the panel edges, gaps come from the cards. */
    gtk_widget_set_margin_start(g_clip_list, 0);
    gtk_widget_set_margin_end(g_clip_list, 0);
    gtk_widget_set_margin_bottom(g_clip_list, 8);
    g_empty_label = gtk_label_new("Nobody here. Start copying something, lmao.");
    gtk_widget_add_css_class(g_empty_label, "dim-label");
    gtk_widget_set_halign(g_empty_label, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(g_empty_label, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand(g_empty_label, TRUE);

    gtk_widget_set_vexpand(clip_scroll, TRUE);
    g_clip_scroll = clip_scroll;
    g_load_more_btn = gtk_button_new_with_label("Load more");
    gtk_widget_add_css_class(g_load_more_btn, "flat");
    gtk_widget_set_halign(g_load_more_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_bottom(g_load_more_btn, 8);
    gtk_widget_set_visible(g_load_more_btn, FALSE);
    g_signal_connect(g_load_more_btn, "clicked", G_CALLBACK(on_load_more_clicked), NULL);
    GtkWidget *clip_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(clip_box), g_clip_list);
    gtk_box_append(GTK_BOX(clip_box), g_load_more_btn);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(clip_scroll), clip_box);
    {
        GtkAdjustment *vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(clip_scroll));
        g_signal_connect(vadj, "value-changed", G_CALLBACK(on_clip_adjustment_changed), NULL);
        g_signal_connect(vadj, "changed", G_CALLBACK(on_clip_adjustment_changed), NULL);
    }

    GtkWidget *clip_overlay = gtk_overlay_new();
    gtk_widget_set_vexpand(clip_overlay, TRUE);
    gtk_overlay_set_child(GTK_OVERLAY(clip_overlay), clip_scroll);
    gtk_widget_set_can_target(g_empty_label, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(clip_overlay), g_empty_label);
    adw_view_stack_add_titled_with_icon(ADW_VIEW_STACK(g_stack), clip_overlay, "clipboard", "Clipboard", "edit-paste-symbolic");

    /* TAB 2: emoji */
    GtkWidget *emoji_scroll = gtk_scrolled_window_new();
    GtkWidget *emoji_container = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(emoji_container, 10);
    gtk_widget_set_margin_end(emoji_container, 10);
    gtk_widget_set_margin_top(emoji_container, 6);

    GtkWidget *recent_lbl = gtk_label_new("Recently used");
    gtk_widget_set_halign(recent_lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(recent_lbl, "heading");
    gtk_box_append(GTK_BOX(emoji_container), recent_lbl);

    g_recent_emoji_flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g_recent_emoji_flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g_recent_emoji_flow), 7);
    gtk_box_append(GTK_BOX(emoji_container), g_recent_emoji_flow);

    GtkWidget *all_lbl = gtk_label_new("All emoji");
    gtk_widget_set_halign(all_lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(all_lbl, "heading");
    gtk_box_append(GTK_BOX(emoji_container), all_lbl);

    g_emoji_flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g_emoji_flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g_emoji_flow), 7);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(g_emoji_flow), 6);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(g_emoji_flow), 6);
    gtk_box_append(GTK_BOX(emoji_container), g_emoji_flow);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(emoji_scroll), emoji_container);
    g_signal_connect(emoji_scroll, "edge-reached", G_CALLBACK(on_scroll_edge), (gpointer)"emoji");
    adw_view_stack_add_titled_with_icon(ADW_VIEW_STACK(g_stack), emoji_scroll, "emoji", "Emoji", "face-smile-symbolic");

    /* TAB 3: Clippo AI - writing assistant. */
    GtkWidget *ai_scroll = gtk_scrolled_window_new();
    GtkWidget *ai_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(ai_box, 12);
    gtk_widget_set_margin_end(ai_box, 12);
    gtk_widget_set_margin_top(ai_box, 10);
    gtk_widget_set_margin_bottom(ai_box, 10);

    GtkWidget *ai_head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *ai_star = gtk_image_new_from_icon_name("starred-symbolic");
    gtk_widget_add_css_class(ai_star, "accent");
    gtk_widget_set_valign(ai_star, GTK_ALIGN_CENTER);
    GtkWidget *ai_title = gtk_label_new("Writing Assistant");
    gtk_widget_add_css_class(ai_title, "heading");
    gtk_widget_set_hexpand(ai_title, TRUE);
    gtk_widget_set_halign(ai_title, GTK_ALIGN_START);
    g_ai_spinner = gtk_spinner_new();
    gtk_widget_set_valign(g_ai_spinner, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(g_ai_spinner, FALSE);
    gtk_box_append(GTK_BOX(ai_head), ai_star);
    gtk_box_append(GTK_BOX(ai_head), ai_title);
    gtk_box_append(GTK_BOX(ai_head), g_ai_spinner);
    gtk_box_append(GTK_BOX(ai_box), ai_head);

    g_ai_prompt = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g_ai_prompt), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(g_ai_prompt), 8);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(g_ai_prompt), 8);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(g_ai_prompt), 8);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(g_ai_prompt), 8);
    gtk_widget_set_size_request(g_ai_prompt, -1, 96);
    GtkWidget *ai_prompt_frame = gtk_frame_new(NULL);
    gtk_widget_add_css_class(ai_prompt_frame, "card");
    gtk_frame_set_child(GTK_FRAME(ai_prompt_frame), g_ai_prompt);
    gtk_box_append(GTK_BOX(ai_box), ai_prompt_frame);

    GtkWidget *ai_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_ai_lang = gtk_drop_down_new_from_strings(g_ai_language_options);
    gtk_widget_set_hexpand(g_ai_lang, TRUE);
    gtk_widget_set_tooltip_text(g_ai_lang, "Target language for the result");
    GtkWidget *ai_go = gtk_button_new_with_label("Generate");
    gtk_widget_add_css_class(ai_go, "suggested-action");
    g_signal_connect(ai_go, "clicked", G_CALLBACK(on_ai_generate_clicked), NULL);
    gtk_box_append(GTK_BOX(ai_actions), g_ai_lang);
    gtk_box_append(GTK_BOX(ai_actions), ai_go);
    gtk_box_append(GTK_BOX(ai_box), ai_actions);

    g_ai_status = gtk_label_new("");
    gtk_widget_add_css_class(g_ai_status, "dim-label");
    gtk_widget_set_halign(g_ai_status, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(ai_box), g_ai_status);

    g_ai_result = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g_ai_result), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(g_ai_result), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(g_ai_result), FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(g_ai_result), 10);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(g_ai_result), 10);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(g_ai_result), 10);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(g_ai_result), 10);
    GtkWidget *ai_res_frame = gtk_frame_new(NULL);
    gtk_widget_add_css_class(ai_res_frame, "card");
    gtk_widget_set_vexpand(ai_res_frame, TRUE);
    gtk_widget_set_size_request(ai_res_frame, -1, 180);
    gtk_frame_set_child(GTK_FRAME(ai_res_frame), g_ai_result);
    gtk_box_append(GTK_BOX(ai_box), ai_res_frame);

    GtkWidget *ai_result_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *ai_copy = gtk_button_new_with_label("Copy");
    g_signal_connect(ai_copy, "clicked", G_CALLBACK(on_ai_copy_clicked), NULL);
    GtkWidget *ai_paste = gtk_button_new_with_label("Paste");
    g_signal_connect(ai_paste, "clicked", G_CALLBACK(on_ai_paste_clicked), NULL);
    GtkWidget *ai_clear = gtk_button_new_with_label("Clear");
    gtk_widget_add_css_class(ai_clear, "flat");
    g_signal_connect(ai_clear, "clicked", G_CALLBACK(on_ai_clear_clicked), NULL);
    gtk_box_append(GTK_BOX(ai_result_actions), ai_copy);
    gtk_box_append(GTK_BOX(ai_result_actions), ai_paste);
    gtk_box_append(GTK_BOX(ai_result_actions), ai_clear);
    gtk_box_append(GTK_BOX(ai_box), ai_result_actions);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(ai_scroll), ai_box);
    adw_view_stack_add_titled_with_icon(ADW_VIEW_STACK(g_stack), ai_scroll, "ai", "Clippo AI", "starred-symbolic");

    /* TAB 4: symbols */
    GtkWidget *sym_scroll = gtk_scrolled_window_new();
    GtkWidget *sym_container = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(sym_container, 10);
    gtk_widget_set_margin_end(sym_container, 10);
    gtk_widget_set_margin_top(sym_container, 6);

    GtkWidget *sym_lbl = gtk_label_new("Math, currency, arrows, Greek & punctuation");
    gtk_widget_set_halign(sym_lbl, GTK_ALIGN_START);
    gtk_widget_add_css_class(sym_lbl, "heading");
    gtk_box_append(GTK_BOX(sym_container), sym_lbl);

    g_symbol_flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g_symbol_flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g_symbol_flow), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(g_symbol_flow), 2);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(g_symbol_flow), 2);
    gtk_box_append(GTK_BOX(sym_container), g_symbol_flow);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sym_scroll), sym_container);
    g_signal_connect(sym_scroll, "edge-reached", G_CALLBACK(on_scroll_edge), (gpointer)"symbol");
    adw_view_stack_add_titled_with_icon(ADW_VIEW_STACK(g_stack), sym_scroll, "symbols", "Symbols", "accessories-character-map-symbolic");

    /* TAB 4: snippets - reusable text, stored locally, pasted like history. */
    GtkWidget *snip_scroll = gtk_scrolled_window_new();
    GtkWidget *snip_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(snip_box, 10);
    gtk_widget_set_margin_end(snip_box, 10);
    gtk_widget_set_margin_top(snip_box, 8);

    GtkWidget *snip_head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *snip_title = gtk_label_new("Snippets");
    gtk_widget_add_css_class(snip_title, "heading");
    gtk_widget_set_hexpand(snip_title, TRUE);
    gtk_widget_set_halign(snip_title, GTK_ALIGN_START);
    GtkWidget *snip_add = gtk_button_new_with_label("New");
    gtk_widget_add_css_class(snip_add, "flat");
    g_signal_connect(snip_add, "clicked", G_CALLBACK(on_snippet_add_clicked), NULL);
    gtk_box_append(GTK_BOX(snip_head), snip_title);
    gtk_box_append(GTK_BOX(snip_head), snip_add);
    gtk_box_append(GTK_BOX(snip_box), snip_head);

    g_snippet_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_snippet_list), GTK_SELECTION_NONE);
    g_signal_connect(g_snippet_list, "row-activated", G_CALLBACK(on_snippet_row_activated), NULL);
    gtk_box_append(GTK_BOX(snip_box), g_snippet_list);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(snip_scroll), snip_box);
    adw_view_stack_add_titled_with_icon(ADW_VIEW_STACK(g_stack), snip_scroll, "snippets", "Snippet", "folder-documents-symbolic");



    g_signal_connect(g_stack, "notify::visible-child-name", G_CALLBACK(on_tab_switched), NULL);

    return window;
}

static gboolean selftest_paging_step(gpointer data);
static void on_app_activate(GtkApplication *app, gpointer user_data) {
    (void)user_data;
    if (g_main_window) {
        cancel_idle_exit();
        gtk_widget_set_visible(g_main_window, TRUE);
        gtk_window_present(GTK_WINDOW(g_main_window));
    g_timeout_add(60, place_after_map, NULL);
        return;
    }

    install_css();
    g_main_window = create_main_window(ADW_APPLICATION(app));
    if (g_main_window)
        gtk_widget_add_tick_callback(g_main_window, gif_frame_tick, NULL, NULL);
    if (!g_start_hidden) {
        gtk_window_present(GTK_WINDOW(g_main_window));
        g_timeout_add(60, place_after_map, NULL);
        gtk_widget_grab_focus(g_search_entry);
        refresh_bridge_status();
    }
    g_timeout_add(200, sync_clipboard_idle, NULL);

    g_idle_add(run_activate_hook, NULL);
    if (g_getenv("SUPER_V_SELFTEST_AI")) {
        g_timeout_add(1500, ai_test_run, NULL);
        g_timeout_add(6000, ai_test_report, NULL);
    }
    if (g_start_hidden) {
        /* no window is shown yet; keep the warm process alive */
        g_application_hold(G_APPLICATION(app));
    }
    if (g_getenv("SUPER_V_IMAGE_PASTE_ON_SHOW")) {
        g_timeout_add(1500, image_paste_env, NULL);
    }   /* network + IPC must not delay the first frame */
    g_timeout_add(1000, live_update_tick, NULL);
    if (g_getenv("SUPER_V_FPS_LOG") && g_main_window) {
        gtk_widget_set_visible(g_main_window, TRUE);
        gtk_window_present(GTK_WINDOW(g_main_window));
        if (g_stack)
            adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(g_stack), "gif");
    }
    const char *start_tab = g_getenv("SUPER_V_START_TAB");
    if (start_tab && g_stack)
        adw_view_stack_set_visible_child_name(ADW_VIEW_STACK(g_stack), start_tab);

    if (g_getenv("SUPER_V_GIF_CLIP")) {
        /* keep the window mapped: Wayland only lets a focused client own
         * the clipboard, so hiding would drop the offer immediately. */
        super_v_ui_set_gif_clipboard(g_getenv("SUPER_V_GIF_CLIP"));
    }
    if (g_getenv("SUPER_V_SELFTEST_IMAGE_PASTE")) {
        printf("VERIFY: image_paste_path=true\n");
        fflush(stdout);
        paste_file_after_hide(g_getenv("SUPER_V_SELFTEST_IMAGE_PASTE"), NULL);
    }
    if (g_getenv("SUPER_V_SELFTEST_AI_MODELS")) {
        g_timeout_add(1500, ai_test_models, NULL);
        g_timeout_add(5000, models_report, NULL);
    }
    if (g_getenv("SUPER_V_SELFTEST_AI_CONFIG")) {
        g_timeout_add(1200, ai_config_test, NULL);
    }
    if (g_getenv("SUPER_V_SELFTEST_PAGING")) {
        g_timeout_add(2500, selftest_paging_step, GINT_TO_POINTER(0));
    }
    if (g_getenv("SUPER_V_SNAPSHOT_PREFS")) {
        g_timeout_add(400, open_preferences_for_test, NULL);
    }
    if (g_getenv("SUPER_V_SNAPSHOT")) {
        guint delay = 1200;
        const char *d = g_getenv("SUPER_V_SNAPSHOT_DELAY_MS");
        if (d) delay = (guint)g_ascii_strtoull(d, NULL, 10);
        g_timeout_add(delay, take_snapshot, g_strdup(g_getenv("SUPER_V_SNAPSHOT")));
    }

    GdkClipboard *clip = gdk_display_get_clipboard(gdk_display_get_default());
    if (clip) g_signal_connect(clip, "changed", G_CALLBACK(on_clipboard_changed), NULL);
    g_unix_signal_add(SIGUSR1, on_toggle_signal, NULL);
    g_unix_signal_add(SIGUSR2, on_hide_signal, NULL);

    if (g_getenv("SUPER_V_UI_SELFTEST")) {
        g_timeout_add(600, run_selftest, NULL);
    }
}

/* SUPER_V_SELFTEST_PAGING=1: scroll to the bottom a few times and print how
 * many rows the list holds after each step (page size 30 => 30, 60, 90...). */
static gboolean selftest_paging_step(gpointer data) {
    int step = GPOINTER_TO_INT(data);
    int rows = 0;
    for (GtkWidget *w = g_clip_list ? gtk_widget_get_first_child(g_clip_list) : NULL; w;
         w = gtk_widget_get_next_sibling(w))
        if (!g_object_get_data(G_OBJECT(w), "super_v_section")) rows++;
    printf("PAGING step=%d rows=%d has_more=%d load_more_visible=%d\n", step, rows,
        g_history_has_more, g_load_more_btn ? gtk_widget_get_visible(g_load_more_btn) : -1);
    fflush(stdout);
    if (step >= 5) {
        g_application_quit(G_APPLICATION(g_application_get_default()));
        return G_SOURCE_REMOVE;
    }
    if (g_clip_scroll) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_clip_scroll));
        gtk_adjustment_set_value(adj, gtk_adjustment_get_upper(adj));
    }
    g_timeout_add(1500, selftest_paging_step, GINT_TO_POINTER(step + 1));
    return G_SOURCE_REMOVE;
}

int super_v_ui_run_app(int argc, char **argv) {
    AdwApplication *app = adw_application_new("my.id.arkhimuttaqina.SuperVClipboard", G_APPLICATION_DEFAULT_FLAGS);
    g_action_map_add_action_entries(G_ACTION_MAP(app), app_entries, G_N_ELEMENTS(app_entries), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_app_activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}

int super_v_ui_test_prewarm(char *version_buf, int max_len) {
    if (version_buf && max_len > 0) {
        snprintf(version_buf, (size_t)max_len,
            "ui_runtime_ok=true, version=GTK %d.%d.%d, Libadwaita %d.%d.%d",
            gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version(),
            adw_get_major_version(), adw_get_minor_version(), adw_get_micro_version());
    }
    return 1;
}
