// SPDX-License-Identifier: MIT
//
// sv1-setup-gtk - GNOME side settings page for SV1.
//
// It reads and writes the same KConfig ini files as the KDE KCM
// (~/.config/sv1touchpadrc, ~/.config/sv1audiorc).  Running services already
// react to those files (sv1-touchpad watches them with inotify,
// sv1-config-sync.path is triggered by the write), so there is no daemon and no
// notification layer.

#include <adwaita.h>

#include <stdlib.h>

#include "sv1-settings.h"

/* G_APPLICATION_DEFAULT_FLAGS only exists as an enum value since GLib 2.74,
 * so it cannot be probed with #ifdef. */
#if GLIB_CHECK_VERSION(2, 74, 0)
#define SV1_APPLICATION_FLAGS G_APPLICATION_DEFAULT_FLAGS
#else
#define SV1_APPLICATION_FLAGS G_APPLICATION_FLAGS_NONE
#endif

typedef struct {
    enum sv1_setting_id id;
    char *value;
} UndoChange;

typedef struct {
    AdwApplication *app;
    GtkWindow *window;
    AdwToastOverlay *toast;
    GtkWidget *status_row;
    GtkWidget *audio_status_row;
    GtkWidget *refresh_button;
    GtkWidget *defaults_button;

    GtkWidget *controls[SV1_SETTING_COUNT];
    GtkWidget *rows[SV1_SETTING_COUNT];

    gboolean loading;
    GPtrArray *undo; /* UndoChange*, last user action */
} Sv1Window;

static gboolean smoke_test;
static gboolean self_test;
static int self_test_failures;

/* Same order as the KDE pages. */
static const enum sv1_setting_id ui_settings[] = {
    SV1_SETTING_TOUCHPAD_ENABLED,
    SV1_SETTING_TOUCHPAD_TWO_FINGER_DRAG,
    SV1_SETTING_TOUCHPAD_DRAG_SPEED,
    SV1_SETTING_TOUCHPAD_SENSITIVITY,
    SV1_SETTING_TOUCHPAD_RING_INNER,
    SV1_SETTING_KEYBOARD_JP106,
    SV1_SETTING_AUDIO_ENABLED,
};

static const struct sv1_setting_def *def(enum sv1_setting_id id)
{
    return sv1_setting_by_id(id);
}

static void show_toast(Sv1Window *w, const char *text, const char *action)
{
    AdwToast *toast = adw_toast_new(text);
    if (action) {
        adw_toast_set_button_label(toast, "撤销");
        adw_toast_set_action_name(toast, action);
    }
    adw_toast_overlay_add_toast(w->toast, toast);
}

static char *read_text_file(const char *path)
{
    char *text = NULL;
    if (!path || !g_file_get_contents(path, &text, NULL, NULL))
        return NULL;
    g_strstrip(text);
    return text;
}

static char *run_capture(const char *const argv[])
{
    char *out = NULL;
    if (!g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
                      &out, NULL, NULL, NULL))
        return NULL;
    g_strstrip(out);
    return out;
}

static char *touchpad_status_path(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    if (runtime && *runtime)
        return g_strdup_printf("%s/sv1-touchpad/status", runtime);
    return g_strdup_printf("%s/.cache/sv1-touchpad/status", g_get_home_dir());
}

static void update_status(Sv1Window *w)
{
    char *path = touchpad_status_path();
    char *pad = read_text_file(path);
    g_free(path);
    char *wheel = run_capture((const char *[]){"systemctl", "--user", "is-active",
                                               "wheelpad.service", NULL});
    char *audio = run_capture((const char *[]){"systemctl", "--user", "is-active",
                                               "sv1-audio.path", NULL});
    char *text = g_strdup_printf("sv1-touchpad: %s · wheelpad: %s · 音效: %s",
                                pad ? pad : "未运行", wheel ? wheel : "未知",
                                audio ? audio : "未知");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(w->status_row), text);
    g_free(text);
    g_free(audio);
    g_free(wheel);
    g_free(pad);
}

static char *audio_status_text(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *path = runtime && *runtime ? g_strdup_printf("%s/sv1-audio/status", runtime)
                                    : g_strdup("/tmp/sv1-audio/status");
    char *text = read_text_file(path);
    g_free(path);
    return text ? text : g_strdup("尚未应用；修改后由 sv1-audio-apply 自动生效");
}

static void update_audio_status(Sv1Window *w)
{
    if (!w->audio_status_row)
        return;
    char *text = audio_status_text();
    adw_action_row_set_subtitle(ADW_ACTION_ROW(w->audio_status_row), text);
    g_free(text);
}

static void undo_clear(Sv1Window *w)
{
    for (guint i = 0; i < w->undo->len; i++) {
        UndoChange *change = g_ptr_array_index(w->undo, i);
        g_free(change->value);
        g_free(change);
    }
    g_ptr_array_set_size(w->undo, 0);
}

static void undo_add(Sv1Window *w, enum sv1_setting_id id, const char *value)
{
    UndoChange *change = g_new0(UndoChange, 1);
    change->id = id;
    change->value = g_strdup(value);
    g_ptr_array_add(w->undo, change);
}

static void update_row(Sv1Window *w, enum sv1_setting_id id)
{
    const struct sv1_setting_def *s = def(id);
    char *value = NULL;
    if (sv1_setting_get(id, &value, NULL) < 0)
        return;
    char *subtitle = NULL;
    if (s->type == SV1_SETTING_BOOL) {
        subtitle = g_strdup(!g_strcmp0(value, "true") ? "已启用" : "已禁用");
    } else if (s->type == SV1_SETTING_INT) {
        char *hint = sv1_setting_hint(s, value);
        char *clamped = sv1_setting_clamp(s, value);
        if (g_strcmp0(value, clamped))
            subtitle = g_strdup_printf(
                "%s · 范围 %d–%d · 配置文件值 %s 超出范围，已按 %s 显示",
                hint ? hint : "", s->min, s->max, value, clamped);
        else
            subtitle = g_strdup_printf("%s · 范围 %d–%d", hint ? hint : "", s->min, s->max);
        g_free(clamped);
        g_free(hint);
    } else {
        subtitle = g_strdup(value);
    }
    adw_action_row_set_subtitle(ADW_ACTION_ROW(w->rows[id]), subtitle);
    g_free(subtitle);
    g_free(value);
}

static void reload_control(Sv1Window *w, enum sv1_setting_id id)
{
    const struct sv1_setting_def *s = def(id);
    char *value = NULL;
    if (sv1_setting_get(id, &value, NULL) < 0)
        return;
    gboolean was_loading = w->loading;
    w->loading = TRUE;
    if (s->type == SV1_SETTING_BOOL && GTK_IS_SWITCH(w->controls[id]))
        gtk_switch_set_active(GTK_SWITCH(w->controls[id]), !g_strcmp0(value, "true"));
    else if (s->type == SV1_SETTING_INT && GTK_IS_SPIN_BUTTON(w->controls[id]))
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->controls[id]), g_ascii_strtod(value, NULL));
    w->loading = was_loading;
    update_row(w, id);
    g_free(value);
}

static void apply_value(Sv1Window *w, enum sv1_setting_id id, const char *value)
{
    const struct sv1_setting_def *s = def(id);
    char *old = NULL;
    sv1_setting_get(id, &old, NULL);
    char *normalized = NULL, *error = NULL;
    if (sv1_setting_set(id, value, &normalized, &error) < 0) {
        show_toast(w, error ? error : "保存失败", NULL);
        reload_control(w, id);
    } else {
        if (g_strcmp0(old, normalized)) {
            undo_clear(w);
            /* old may come from a hand edited, out of range file; undo must
             * restore a value the validator accepts. */
            char *previous = sv1_setting_clamp(s, old ? old : s->def);
            undo_add(w, id, previous);
            g_free(previous);
            char *message = g_strdup_printf("已保存：%s = %s", s->label, normalized);
            show_toast(w, message, "app.undo");
            g_free(message);
        }
        update_row(w, id);
        if (id == SV1_SETTING_AUDIO_ENABLED)
            update_audio_status(w);
    }
    g_free(error);
    g_free(normalized);
    g_free(old);
}

static void on_switch_notify(GObject *object, GParamSpec *pspec, gpointer data)
{
    (void)pspec;
    Sv1Window *w = data;
    if (w->loading)
        return;
    enum sv1_setting_id id =
        (enum sv1_setting_id)GPOINTER_TO_INT(g_object_get_data(object, "sv1-id"));
    apply_value(w, id, gtk_switch_get_active(GTK_SWITCH(object)) ? "true" : "false");
}

static void on_spin_changed(GtkSpinButton *spin, gpointer data)
{
    Sv1Window *w = data;
    if (w->loading)
        return;
    enum sv1_setting_id id =
        (enum sv1_setting_id)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(spin), "sv1-id"));
    char text[32];
    g_snprintf(text, sizeof(text), "%d", gtk_spin_button_get_value_as_int(spin));
    apply_value(w, id, text);
}

static gboolean on_spin_input(GtkSpinButton *spin, gdouble *new_value, gpointer data)
{
    (void)new_value;
    Sv1Window *w = data;
    enum sv1_setting_id id =
        (enum sv1_setting_id)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(spin), "sv1-id"));
    const struct sv1_setting_def *s = def(id);
    const char *text = gtk_editable_get_text(GTK_EDITABLE(spin));
    char *end = NULL;
    long value = strtol(text, &end, 10);
    if (end != text && (value < s->min || value > s->max)) {
        int shown = value < s->min ? s->min : s->max;
        char *message = g_strdup_printf("%s 范围 %d–%d，已调整为 %d", s->label, s->min, s->max, shown);
        show_toast(w, message, NULL);
        g_free(message);
    }
    return FALSE; /* let GtkSpinButton clamp */
}

static void on_undo(GSimpleAction *action, GVariant *parameter, gpointer data)
{
    (void)action;
    (void)parameter;
    Sv1Window *w = data;
    w->loading = TRUE;
    for (guint i = w->undo->len; i > 0; i--) {
        UndoChange *change = g_ptr_array_index(w->undo, i - 1);
        sv1_setting_set(change->id, change->value, NULL, NULL);
    }
    w->loading = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(ui_settings); i++)
        reload_control(w, ui_settings[i]);
    update_audio_status(w);
    undo_clear(w);
    show_toast(w, "已撤销", NULL);
}

static void on_defaults(GtkButton *button, gpointer data)
{
    (void)button;
    Sv1Window *w = data;
    w->loading = TRUE;
    undo_clear(w);
    for (guint i = 0; i < G_N_ELEMENTS(ui_settings); i++) {
        const struct sv1_setting_def *s = def(ui_settings[i]);
        char *current = NULL;
        sv1_setting_get(ui_settings[i], &current, NULL);
        if (g_strcmp0(current, s->def)) {
            char *previous = sv1_setting_clamp(s, current);
            undo_add(w, ui_settings[i], previous);
            g_free(previous);
            sv1_setting_set(ui_settings[i], s->def, NULL, NULL);
        }
        g_free(current);
    }
    w->loading = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(ui_settings); i++)
        reload_control(w, ui_settings[i]);
    update_audio_status(w);
    if (w->undo->len)
        show_toast(w, "已恢复默认值", "app.undo");
    else
        show_toast(w, "已经是默认值", NULL);
}

static void on_refresh(GtkButton *button, gpointer data)
{
    (void)button;
    update_status(data);
}

static void on_open_face(GtkButton *button, gpointer data)
{
    (void)button;
    if (!g_spawn_command_line_async("face-auth-gtk", NULL))
        show_toast(data, "未找到 face-auth-gtk", NULL);
}

static GtkWidget *new_group(AdwPreferencesPage *page, const char *title, const char *description)
{
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(group, title);
    if (description)
        adw_preferences_group_set_description(group, description);
    adw_preferences_page_add(page, group);
    return GTK_WIDGET(group);
}

static GtkWidget *make_switch_row(Sv1Window *w, AdwPreferencesGroup *group,
                                  enum sv1_setting_id id)
{
    const struct sv1_setting_def *s = def(id);
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), s->label);
    GtkWidget *toggle = gtk_switch_new();
    gtk_widget_set_valign(toggle, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), toggle);
    adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row), toggle);
    g_object_set_data(G_OBJECT(toggle), "sv1-id", GINT_TO_POINTER((int)id));
    g_signal_connect(toggle, "notify::active", G_CALLBACK(on_switch_notify), w);
    w->controls[id] = toggle;
    w->rows[id] = row;
    adw_preferences_group_add(group, row);
    return row;
}

static GtkWidget *make_spin_row(Sv1Window *w, AdwPreferencesGroup *group,
                                enum sv1_setting_id id)
{
    const struct sv1_setting_def *s = def(id);
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), s->label);
    GtkAdjustment *adjustment = gtk_adjustment_new(g_ascii_strtod(s->def, NULL), s->min, s->max,
                                                  s->step, s->step * 2, 0);
    GtkWidget *spin = gtk_spin_button_new(adjustment, 1, 0);
    gtk_widget_set_valign(spin, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), spin);
    g_object_set_data(G_OBJECT(spin), "sv1-id", GINT_TO_POINTER((int)id));
    g_signal_connect(spin, "value-changed", G_CALLBACK(on_spin_changed), w);
    g_signal_connect(spin, "input", G_CALLBACK(on_spin_input), w);
    w->controls[id] = spin;
    w->rows[id] = row;
    adw_preferences_group_add(group, row);
    return row;
}

static void build_ui(Sv1Window *w)
{
    AdwPreferencesPage *page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());

    AdwPreferencesGroup *status_group =
        ADW_PREFERENCES_GROUP(new_group(page, "生效状态",
                                        "修改会写入配置文件，运行中的服务会自动重载（无需重启）。"));
    w->status_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(w->status_row), "当前状态");
    GtkWidget *refresh = gtk_button_new_from_icon_name("view-refresh-symbolic");
    w->refresh_button = refresh;
    gtk_widget_set_valign(refresh, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(refresh, "刷新状态");
    adw_action_row_add_suffix(ADW_ACTION_ROW(w->status_row), refresh);
    adw_preferences_group_add(status_group, w->status_row);
    g_signal_connect(refresh, "clicked", G_CALLBACK(on_refresh), w);

    AdwPreferencesGroup *touchpad =
        ADW_PREFERENCES_GROUP(new_group(page, "触摸板", NULL));
    make_switch_row(w, touchpad, SV1_SETTING_TOUCHPAD_ENABLED);
    make_switch_row(w, touchpad, SV1_SETTING_TOUCHPAD_TWO_FINGER_DRAG);
    make_spin_row(w, touchpad, SV1_SETTING_TOUCHPAD_DRAG_SPEED);
    make_spin_row(w, touchpad, SV1_SETTING_TOUCHPAD_SENSITIVITY);
    make_spin_row(w, touchpad, SV1_SETTING_TOUCHPAD_RING_INNER);

    AdwPreferencesGroup *keyboard =
        ADW_PREFERENCES_GROUP(new_group(page, "内置键盘", NULL));
    make_switch_row(w, keyboard, SV1_SETTING_KEYBOARD_JP106);

    AdwPreferencesGroup *audio =
        ADW_PREFERENCES_GROUP(new_group(page, "内置扬声器", NULL));
    make_switch_row(w, audio, SV1_SETTING_AUDIO_ENABLED);
    w->audio_status_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(w->audio_status_row), "当前状态");
    adw_preferences_group_add(audio, w->audio_status_row);
    update_audio_status(w);

    AdwPreferencesGroup *face =
        ADW_PREFERENCES_GROUP(new_group(page, "人脸解锁",
                                        "PAM 已接入 sudo 与锁屏；首次使用请先录入人脸。"));
    GtkWidget *face_row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(face_row), "人脸设置");
    GtkWidget *face_button = gtk_button_new_with_label("打开");
    gtk_widget_set_valign(face_button, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(ADW_ACTION_ROW(face_row), face_button);
    adw_preferences_group_add(face, face_row);
    g_signal_connect(face_button, "clicked", G_CALLBACK(on_open_face), w);

    for (guint i = 0; i < G_N_ELEMENTS(ui_settings); i++)
        reload_control(w, ui_settings[i]);
    update_status(w);

    w->toast = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    adw_toast_overlay_set_child(w->toast, GTK_WIDGET(page));
}

static gboolean quit_smoke(gpointer data)
{
    g_application_quit(G_APPLICATION(data));
    return G_SOURCE_REMOVE;
}

static void check(gboolean ok, const char *what)
{
    if (!ok) {
        g_printerr("FAIL: %s\n", what);
        self_test_failures++;
    }
}

static void seed(const char *name, const char *text)
{
    const char *dir = g_getenv("XDG_CONFIG_HOME");
    g_mkdir_with_parents(dir, 0700);
    char *path = g_build_filename(dir, name, NULL);
    g_file_set_contents(path, text, -1, NULL);
    g_free(path);
}

static char *read_file(const char *path)
{
    char *text = NULL;
    g_file_get_contents(path, &text, NULL, NULL);
    return text;
}

/* Exercises the real widgets: they must show the file, write it back and be
 * undoable.  Requires XDG_CONFIG_HOME to point at a throw away directory. */
static void run_self_test(Sv1Window *w)
{
    const struct sv1_setting_def *sens = def(SV1_SETTING_TOUCHPAD_SENSITIVITY);
    char *path = sv1_config_path(sens->file);
    char *text = NULL;

    check(gtk_switch_get_active(GTK_SWITCH(w->controls[SV1_SETTING_TOUCHPAD_ENABLED])),
          "enabled switch shows the file value");
    check(gtk_spin_button_get_value_as_int(
              GTK_SPIN_BUTTON(w->controls[SV1_SETTING_TOUCHPAD_SENSITIVITY])) == 40,
          "sensitivity spin shows the file value");

    gtk_switch_set_active(GTK_SWITCH(w->controls[SV1_SETTING_TOUCHPAD_ENABLED]), FALSE);
    text = read_file(path);
    check(text && strstr(text, "Enabled=false"), "switch writes Enabled=false");
    g_free(text);

    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->controls[SV1_SETTING_TOUCHPAD_SENSITIVITY]), 70);
    text = read_file(path);
    check(text && strstr(text, "Sensitivity=70"), "spin writes Sensitivity=70");
    g_free(text);

    g_action_group_activate_action(G_ACTION_GROUP(w->app), "undo", NULL);
    text = read_file(path);
    check(text && strstr(text, "Sensitivity=40"), "undo restores Sensitivity=40");
    g_free(text);

    char *bad = g_strdup_printf("[General]\nSensitivity=%d\n", sens->max + 50);
    g_file_set_contents(path, bad, -1, NULL);
    g_free(bad);
    reload_control(w, SV1_SETTING_TOUCHPAD_SENSITIVITY);
    const char *subtitle = adw_action_row_get_subtitle(
        ADW_ACTION_ROW(w->rows[SV1_SETTING_TOUCHPAD_SENSITIVITY]));
    check(subtitle && strstr(subtitle, "超出范围"), "out of range value is flagged");
    check(gtk_spin_button_get_value_as_int(
              GTK_SPIN_BUTTON(w->controls[SV1_SETTING_TOUCHPAD_SENSITIVITY])) == sens->max,
          "out of range value is clamped in the UI");
    char *expected = g_strdup_printf("Sensitivity=%d", sens->max + 50);
    text = read_file(path);
    check(text && strstr(text, expected), "loading does not rewrite the file");
    g_free(expected);
    g_free(text);

    /* the keyboard switch shares the same file */
    gtk_switch_set_active(GTK_SWITCH(w->controls[SV1_SETTING_KEYBOARD_JP106]), TRUE);
    text = read_file(path);
    check(text && strstr(text, "Jp106Keyboard=true"), "keyboard switch writes Jp106Keyboard=true");
    g_free(text);

    /* the audio switch writes the other shared file */
    gtk_switch_set_active(GTK_SWITCH(w->controls[SV1_SETTING_AUDIO_ENABLED]), FALSE);
    char *audio_path = sv1_config_path(def(SV1_SETTING_AUDIO_ENABLED)->file);
    text = read_file(audio_path);
    check(text && strstr(text, "Enabled=false"), "audio switch writes Enabled=false");
    g_free(text);
    g_free(audio_path);

    /* defaults rewrites every page value and is undoable */
    g_signal_emit_by_name(w->defaults_button, "clicked");
    text = read_file(path);
    expected = g_strdup_printf("Sensitivity=%s", sens->def);
    check(text && strstr(text, expected), "defaults writes the schema default");
    g_free(expected);
    g_free(text);
    check(gtk_spin_button_get_value_as_int(
              GTK_SPIN_BUTTON(w->controls[SV1_SETTING_TOUCHPAD_SENSITIVITY])) == atoi(sens->def),
          "defaults updates the widget");
    g_action_group_activate_action(G_ACTION_GROUP(w->app), "undo", NULL);
    text = read_file(path);
    expected = g_strdup_printf("Sensitivity=%d", sens->max);
    check(text && strstr(text, expected), "undo restores the clamped pre-defaults value");
    g_free(expected);
    check(text && strstr(text, "Jp106Keyboard=true"), "undo restores the keyboard value");
    g_free(text);

    g_signal_emit_by_name(w->refresh_button, "clicked");
    const char *status = adw_action_row_get_subtitle(ADW_ACTION_ROW(w->status_row));
    check(status && strstr(status, "sv1-touchpad:"), "status line is refreshed");

    const char *const *accels =
        gtk_application_get_accels_for_action(GTK_APPLICATION(w->app), "app.undo");
    check(accels && accels[0] && !g_strcmp0(accels[0], "<Control>z"), "undo is bound to Ctrl+Z");

    g_print("self test: %s\n", self_test_failures ? "FAILED" : "ok");
    g_free(path);
    g_application_quit(G_APPLICATION(w->app));
}

static void activate(GtkApplication *app, gpointer data)
{
    Sv1Window *w = data;
    if (self_test) {
        if (!g_getenv("XDG_CONFIG_HOME")) {
            g_printerr("--self-test needs XDG_CONFIG_HOME\n");
            self_test_failures++;
            g_application_quit(G_APPLICATION(app));
            return;
        }
        seed("sv1touchpadrc",
             "[General]\nEnabled=true\nSensitivity=40\nRingInner=55\n"
             "TwoFingerDrag=true\nDragSpeed=50\nJp106Keyboard=false\n");
    }
    w->window = GTK_WINDOW(adw_application_window_new(app));
    gtk_window_set_title(w->window, "SV1 设置");
    gtk_window_set_default_size(w->window, 640, 760);

    GtkWidget *header = adw_header_bar_new();
    gtk_application_set_accels_for_action(GTK_APPLICATION(app), "app.undo",
                                          (const char *[]){"<Control>z", NULL});
    GtkWidget *defaults = gtk_button_new_with_label("恢复默认");
    w->defaults_button = defaults;
    gtk_widget_set_tooltip_text(defaults, "所有页面恢复默认值，可撤销");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), defaults);
    g_signal_connect(defaults, "clicked", G_CALLBACK(on_defaults), w);

    build_ui(w);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(box), header);
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(w->toast));
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w->window), box);
    gtk_window_present(w->window);
    if (self_test) {
        run_self_test(w);
        return;
    }
    if (smoke_test || g_getenv("SV1_SMOKE_TEST"))
        g_timeout_add(800, quit_smoke, app);
}

int main(int argc, char **argv)
{
    Sv1Window *w = g_new0(Sv1Window, 1);
    w->undo = g_ptr_array_new();
    w->app = ADW_APPLICATION(adw_application_new("io.github.sv1setup.Sv1Setup",
                                                SV1_APPLICATION_FLAGS));

    const GOptionEntry options[] = {
        {"smoke-test", 0, 0, G_OPTION_ARG_NONE, &smoke_test,
         "Build the window, pump the loop once and exit", NULL},
        {"self-test", 0, 0, G_OPTION_ARG_NONE, &self_test,
         "Exercise the widgets against a throw away XDG_CONFIG_HOME and exit", NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    g_application_add_main_option_entries(G_APPLICATION(w->app), options);

    const GActionEntry actions[] = {
        {"undo", on_undo, NULL, NULL, NULL, {0}},
    };
    g_action_map_add_action_entries(G_ACTION_MAP(w->app), actions, G_N_ELEMENTS(actions), w);

    g_signal_connect(w->app, "activate", G_CALLBACK(activate), w);

    int status = g_application_run(G_APPLICATION(w->app), argc, argv);
    if (self_test && self_test_failures)
        status = 1;

    undo_clear(w);
    g_ptr_array_unref(w->undo);
    g_object_unref(w->app);
    g_free(w);
    return status;
}
