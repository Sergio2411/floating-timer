/*
 * Temporizador — aplicación nativa para Linux
 *
 * GTK3 + Cairo, sin navegador ni Electron.
 * Ventana minimalista, siempre visible, con configuración en ventana aparte.
 */

#include <gtk/gtk.h>
#include <canberra.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define APP_ID "org.local.Temporizador"
#define APP_NAME "Temporizador"
#define DEFAULT_SECONDS 300
#define DEFAULT_ALARM_SECONDS 10
#define MAX_SECONDS (99 * 3600 + 59 * 60 + 59)
#define MAX_ALARM_SECONDS 300
#define TICK_MS 100
#define ALERT_CHECK_MS 500
#define ALARM_SOUND_ID 1

typedef struct {
  GtkWidget *window;
  GtkWidget *ring;
  GtkWidget *time_label;
  GtkWidget *status_label;
  GtkWidget *start_button;
  GtkWidget *start_label;
  GtkWidget *start_icon;
  GtkWidget *reset_button;
  GtkWidget *config_button;
  GtkWidget *pin_button;
  GtkWidget *sound_button;

  GtkWidget *settings_window;
  GtkWidget *hours_spin;
  GtkWidget *min_spin;
  GtkWidget *sec_spin;
  GtkWidget *alarm_spin;

  gint64 duration_us;
  gint64 remaining_us;
  gint64 end_at_us;
  gint64 alert_end_at_us;
  gint alarm_duration_sec;

  gboolean running;
  gboolean finished;
  gboolean sound_enabled;
  gboolean always_on_top;
  gboolean has_saved_pos;
  gint window_x;
  gint window_y;
  gboolean pulse_phase;

  gboolean duration_from_cli;
  gboolean sound_from_cli;
  gboolean top_from_cli;

  guint tick_id;
  guint alert_id;
  guint pulse_id;
  ca_context *sound_context;
} App;

static const char *APP_CSS =
    ".timer-window { background-color: @theme_bg_color; }"
    ".compact-titlebar {"
    "  min-height: 24px;"
    "  padding: 2px 4px;"
    "  background-color: @theme_bg_color;"
    "  border-bottom: 1px solid alpha(@theme_fg_color, 0.1);"
    "}"
    ".titlebar-title { font-size: 11px; font-weight: 600; opacity: 0.78; }"
    "button.titlebar-button {"
    "  min-height: 20px;"
    "  min-width: 20px;"
    "  padding: 2px 4px;"
    "  border: none;"
    "  border-radius: 4px;"
    "  background-image: none;"
    "  background-color: transparent;"
    "  box-shadow: none;"
    "}"
    "button.titlebar-button:hover { background-color: alpha(@theme_fg_color, 0.12); }"
    "button.titlebar-button:active { background-color: alpha(@theme_fg_color, 0.22); }"
    ".time-label { font-size: 28px; font-weight: 300; }"
    ".status-label { font-size: 11px; opacity: 0.68; }"
    "button.start-button {"
    "  background-image: none;"
    "  background-color: #0078d7;"
    "  border: 1px solid #0067b8;"
    "  color: #ffffff;"
    "  border-radius: 6px;"
    "  min-height: 30px;"
    "  padding: 4px 12px;"
    "  font-size: 12px;"
    "  font-weight: 600;"
    "}"
    "button.start-button:hover { background-color: #106ebe; }"
    "button.start-button:active { background-color: #005a9e; }"
    "button.start-button.finished {"
    "  background-color: #e81123;"
    "  border-color: #c50f1f;"
    "}"
    "button.start-button.finished:hover { background-color: #f13b4a; }"
    "button.secondary-button {"
    "  min-height: 26px;"
    "  padding: 3px 8px;"
    "  border-radius: 5px;"
    "  font-size: 11px;"
    "}"
    ".settings-heading { font-size: 12px; font-weight: 600; }"
    ".settings-hint { font-size: 10px; opacity: 0.68; }";

static App app_state;
static gint cli_seconds = -1;
static gboolean cli_start = FALSE;
static gboolean cli_no_top = FALSE;
static gboolean cli_mute = FALSE;

static void update_ui(App *app);
static void start_timer(App *app);
static void stop_alert(App *app);
static void save_settings(App *app);
static void open_settings_window(App *app);

/* --------------------------------------------------------------------------
   Utilidades
   -------------------------------------------------------------------------- */

static void load_css(void) {
  static gboolean loaded = FALSE;
  if (loaded) return;
  loaded = TRUE;

  GtkCssProvider *provider = gtk_css_provider_new();
  gtk_css_provider_load_from_data(provider, APP_CSS, -1, NULL);
  gtk_style_context_add_provider_for_screen(
      gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
}

static void add_class(GtkWidget *widget, const char *name) {
  gtk_style_context_add_class(gtk_widget_get_style_context(widget), name);
}

static void remove_class(GtkWidget *widget, const char *name) {
  gtk_style_context_remove_class(gtk_widget_get_style_context(widget), name);
}

static void format_time(gint64 usec, char *buffer, size_t size) {
  gint64 total = (usec + G_USEC_PER_SEC - 1) / G_USEC_PER_SEC;
  if (total < 0) total = 0;

  gint64 hours = total / 3600;
  gint64 minutes = (total % 3600) / 60;
  gint64 seconds = total % 60;

  if (hours > 0) {
    g_snprintf(buffer, size, "%" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT,
               hours, minutes, seconds);
  } else {
    g_snprintf(buffer, size, "%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT, minutes, seconds);
  }
}

static gint64 seconds_to_us(gint seconds) {
  if (seconds < 1) seconds = 1;
  if (seconds > MAX_SECONDS) seconds = MAX_SECONDS;
  return (gint64)seconds * G_USEC_PER_SEC;
}

/* --------------------------------------------------------------------------
   Persistencia
   -------------------------------------------------------------------------- */

static void config_paths(char **directory, char **filename) {
  *directory = g_build_filename(g_get_user_config_dir(), "temporizador", NULL);
  *filename = g_build_filename(*directory, "config.ini", NULL);
}

static void load_settings(App *app) {
  char *directory = NULL;
  char *filename = NULL;
  config_paths(&directory, &filename);

  GKeyFile *key_file = g_key_file_new();
  if (g_key_file_load_from_file(key_file, filename, G_KEY_FILE_NONE, NULL)) {
    GError *error = NULL;
    gint duration = g_key_file_get_integer(key_file, "state", "duration", &error);
    if (!error && duration > 0) {
      app->duration_us = seconds_to_us(duration);
      app->remaining_us = app->duration_us;
    }
    g_clear_error(&error);

    gint alarm_sec = g_key_file_get_integer(key_file, "state", "alarm_duration", &error);
    if (!error && alarm_sec >= 0) {
      app->alarm_duration_sec = CLAMP(alarm_sec, 0, MAX_ALARM_SECONDS);
    }
    g_clear_error(&error);

    gboolean top = g_key_file_get_boolean(key_file, "state", "always_on_top", &error);
    if (!error) app->always_on_top = top;
    g_clear_error(&error);

    gboolean sound = g_key_file_get_boolean(key_file, "state", "sound", &error);
    if (!error) app->sound_enabled = sound;
    g_clear_error(&error);

    gint wx = g_key_file_get_integer(key_file, "state", "window_x", &error);
    if (!error) {
      gint wy = g_key_file_get_integer(key_file, "state", "window_y", &error);
      if (!error) {
        app->has_saved_pos = TRUE;
        app->window_x = wx;
        app->window_y = wy;
      }
    }
    g_clear_error(&error);
  }

  g_key_file_free(key_file);
  g_free(directory);
  g_free(filename);
}

static void save_settings(App *app) {
  char *directory = NULL;
  char *filename = NULL;
  config_paths(&directory, &filename);

  GKeyFile *key_file = g_key_file_new();
  g_key_file_load_from_file(key_file, filename, G_KEY_FILE_KEEP_COMMENTS, NULL);

  if (!app->duration_from_cli) {
    g_key_file_set_integer(key_file, "state", "duration",
                           (gint)(app->duration_us / G_USEC_PER_SEC));
  }
  g_key_file_set_integer(key_file, "state", "alarm_duration", app->alarm_duration_sec);
  if (!app->top_from_cli) {
    g_key_file_set_boolean(key_file, "state", "always_on_top", app->always_on_top);
  }
  if (!app->sound_from_cli) {
    g_key_file_set_boolean(key_file, "state", "sound", app->sound_enabled);
  }
  if (app->has_saved_pos) {
    g_key_file_set_integer(key_file, "state", "window_x", app->window_x);
    g_key_file_set_integer(key_file, "state", "window_y", app->window_y);
  }
  g_key_file_set_comment(key_file, NULL, NULL,
                         "Preferencias de Temporizador. Se guardan automáticamente.",
                         NULL);

  gsize length = 0;
  gchar *data = g_key_file_to_data(key_file, &length, NULL);
  g_mkdir_with_parents(directory, 0700);
  g_file_set_contents(filename, data, (gssize)length, NULL);

  g_free(data);
  g_key_file_free(key_file);
  g_free(directory);
  g_free(filename);
}

/* --------------------------------------------------------------------------
   Sonido
   -------------------------------------------------------------------------- */

static void cancel_alarm_sound(App *app) {
  if (app->sound_context) {
    ca_context_cancel(app->sound_context, ALARM_SOUND_ID);
  }
}

static void play_alarm(App *app) {
  if (!app->sound_enabled) return;

  if (app->sound_context) {
    int result = ca_context_play(
        app->sound_context, ALARM_SOUND_ID,
        CA_PROP_EVENT_ID, "alarm-clock-elapsed",
        CA_PROP_EVENT_DESCRIPTION, "Se acabó el tiempo",
        CA_PROP_APPLICATION_NAME, APP_NAME,
        NULL);
    if (result == CA_SUCCESS) return;
  }

  gdk_display_beep(gdk_display_get_default());
}

/* --------------------------------------------------------------------------
   Estado del temporizador
   -------------------------------------------------------------------------- */

static void stop_tick(App *app) {
  if (app->tick_id) {
    g_source_remove(app->tick_id);
    app->tick_id = 0;
  }
}

static gboolean pulse_callback(gpointer data) {
  App *app = data;
  if (!app->finished) {
    app->pulse_id = 0;
    app->pulse_phase = FALSE;
    return G_SOURCE_REMOVE;
  }
  app->pulse_phase = !app->pulse_phase;
  if (app->ring) gtk_widget_queue_draw(app->ring);
  return G_SOURCE_CONTINUE;
}

static void stop_alert(App *app) {
  if (app->alert_id) {
    g_source_remove(app->alert_id);
    app->alert_id = 0;
  }
  if (app->pulse_id) {
    g_source_remove(app->pulse_id);
    app->pulse_id = 0;
  }
  cancel_alarm_sound(app);
  app->alert_end_at_us = 0;
  app->pulse_phase = FALSE;
  if (app->window) gtk_window_set_urgency_hint(GTK_WINDOW(app->window), FALSE);
}

static gboolean alert_replay(gpointer data) {
  App *app = data;
  if (!app->finished) {
    app->alert_id = 0;
    return G_SOURCE_REMOVE;
  }
  if (app->alarm_duration_sec > 0 && g_get_monotonic_time() >= app->alert_end_at_us) {
    cancel_alarm_sound(app);
    app->alert_id = 0;
    return G_SOURCE_REMOVE;
  }
  if (app->sound_context) {
    int playing = 0;
    if (ca_context_playing(app->sound_context, ALARM_SOUND_ID, &playing) == CA_SUCCESS &&
        playing) {
      return G_SOURCE_CONTINUE;
    }
  }
  play_alarm(app);
  return G_SOURCE_CONTINUE;
}

static void start_alarm_loop(App *app) {
  if (!app->sound_enabled) return;

  if (app->alarm_duration_sec > 0) {
    app->alert_end_at_us =
        g_get_monotonic_time() + (gint64)app->alarm_duration_sec * G_USEC_PER_SEC;
  } else {
    app->alert_end_at_us = 0;
  }

  play_alarm(app);
  if (!app->alert_id) {
    app->alert_id = g_timeout_add(ALERT_CHECK_MS, alert_replay, app);
  }
}

static void finish_timer(App *app) {
  stop_tick(app);
  app->running = FALSE;
  app->finished = TRUE;
  app->remaining_us = 0;
  app->end_at_us = 0;
  app->pulse_phase = TRUE;

  update_ui(app);
  start_alarm_loop(app);
  app->pulse_id = g_timeout_add(500, pulse_callback, app);

  gtk_window_set_urgency_hint(GTK_WINDOW(app->window), TRUE);
  gtk_window_deiconify(GTK_WINDOW(app->window));
  gtk_window_present(GTK_WINDOW(app->window));
}

static gboolean tick_callback(gpointer data) {
  App *app = data;
  if (!app->running) {
    app->tick_id = 0;
    return G_SOURCE_REMOVE;
  }

  gint64 now = g_get_monotonic_time();
  if (now >= app->end_at_us) {
    app->tick_id = 0;
    finish_timer(app);
    return G_SOURCE_REMOVE;
  }

  app->remaining_us = app->end_at_us - now;
  update_ui(app);
  return G_SOURCE_CONTINUE;
}

static void start_timer(App *app) {
  if (app->running) return;

  if (app->finished) {
    stop_alert(app);
    app->finished = FALSE;
  }

  if (app->remaining_us <= 0) app->remaining_us = app->duration_us;
  app->end_at_us = g_get_monotonic_time() + app->remaining_us;
  app->running = TRUE;

  gtk_window_set_urgency_hint(GTK_WINDOW(app->window), FALSE);
  if (!app->tick_id) app->tick_id = g_timeout_add(TICK_MS, tick_callback, app);
  update_ui(app);
}

static void pause_timer(App *app) {
  if (!app->running) return;

  gint64 now = g_get_monotonic_time();
  app->remaining_us = app->end_at_us > now ? app->end_at_us - now : 0;
  app->running = FALSE;
  stop_tick(app);
  update_ui(app);
}

static void reset_timer(App *app) {
  stop_tick(app);
  stop_alert(app);
  app->running = FALSE;
  app->finished = FALSE;
  app->end_at_us = 0;
  app->remaining_us = app->duration_us;
  update_ui(app);
}

static void toggle_timer(App *app) {
  if (app->finished) {
    stop_alert(app);
    app->finished = FALSE;
    app->remaining_us = app->duration_us;
    update_ui(app);
    return;
  }
  if (app->running) pause_timer(app);
  else start_timer(app);
}

static void set_duration(App *app, gint seconds) {
  stop_tick(app);
  stop_alert(app);
  app->running = FALSE;
  app->finished = FALSE;
  app->end_at_us = 0;
  app->duration_us = seconds_to_us(seconds);
  app->remaining_us = app->duration_us;
  app->duration_from_cli = FALSE;
  update_ui(app);
  save_settings(app);
}

static void adjust_duration(App *app, gint64 delta_us) {
  const gint64 min_us = G_USEC_PER_SEC;
  const gint64 max_us = (gint64)MAX_SECONDS * G_USEC_PER_SEC;

  gboolean was_finished = app->finished;
  if (was_finished) stop_alert(app);

  if (app->running) {
    gint64 new_duration = CLAMP(app->duration_us + delta_us, min_us, max_us);
    gint64 now = g_get_monotonic_time();
    gint64 new_end = app->end_at_us + delta_us;
    if (new_end <= now + min_us) new_end = now + min_us;
    app->duration_us = new_duration;
    app->end_at_us = new_end;
    app->remaining_us = new_end - now;
  } else {
    gint64 new_duration = CLAMP(app->duration_us + delta_us, min_us, max_us);
    gint64 new_remaining = CLAMP(app->remaining_us + delta_us, min_us, max_us);
    if (new_duration == app->duration_us && new_remaining == app->remaining_us) {
      return;
    }
    app->duration_us = new_duration;
    app->remaining_us = was_finished ? new_duration : new_remaining;
  }

  app->finished = FALSE;
  app->duration_from_cli = FALSE;

  if (was_finished) start_timer(app);
  else update_ui(app);

  save_settings(app);
}

/* --------------------------------------------------------------------------
   Interfaz principal
   -------------------------------------------------------------------------- */

static void update_ui(App *app) {
  char time_text[32];
  format_time(app->remaining_us, time_text, sizeof time_text);
  gtk_label_set_text(GTK_LABEL(app->time_label), time_text);

  const char *status = "Listo";
  const char *button_text = "Iniciar";
  const char *icon = "media-playback-start-symbolic";

  if (app->finished) {
    status = "Tiempo cumplido";
    button_text = "Detener";
    icon = "media-playback-stop-symbolic";
  } else if (app->running) {
    status = "En marcha";
    button_text = "Pausar";
    icon = "media-playback-pause-symbolic";
  } else if (app->remaining_us < app->duration_us) {
    status = "En pausa";
    button_text = "Reanudar";
    icon = "media-playback-start-symbolic";
  }

  gtk_label_set_text(GTK_LABEL(app->status_label), status);
  gtk_label_set_text(GTK_LABEL(app->start_label), button_text);
  gtk_image_set_from_icon_name(GTK_IMAGE(app->start_icon), icon, GTK_ICON_SIZE_BUTTON);

  if (app->finished) add_class(app->start_button, "finished");
  else remove_class(app->start_button, "finished");

  gtk_widget_set_sensitive(app->reset_button,
                           app->running || app->finished ||
                               app->remaining_us < app->duration_us);

  if (app->finished) {
    gtk_window_set_title(GTK_WINDOW(app->window), "¡Tiempo cumplido! — Temporizador");
  } else if (app->running) {
    char title[64];
    g_snprintf(title, sizeof title, "%s — Temporizador", time_text);
    gtk_window_set_title(GTK_WINDOW(app->window), title);
  } else {
    gtk_window_set_title(GTK_WINDOW(app->window), "Temporizador");
  }

  gtk_widget_queue_draw(app->ring);
}

static gboolean draw_ring(GtkWidget *widget, cairo_t *cr, gpointer data) {
  App *app = data;
  GtkAllocation allocation;
  gtk_widget_get_allocation(widget, &allocation);

  double width = allocation.width;
  double height = allocation.height;
  double size = MIN(width, height);
  if (size < 24.0) return FALSE;

  double center_x = width / 2.0;
  double center_y = height / 2.0;
  double line_width = CLAMP(size * 0.05, 4.0, 8.0);
  double radius = size / 2.0 - line_width - 4.0;

  GdkRGBA foreground;
  GtkStyleContext *context = gtk_widget_get_style_context(widget);
  gtk_style_context_get_color(context, GTK_STATE_FLAG_NORMAL, &foreground);

  double luminance = 0.2126 * foreground.red + 0.7152 * foreground.green +
                     0.0722 * foreground.blue;
  gboolean dark_theme = luminance > 0.55;

  GdkRGBA track = foreground;
  track.alpha = dark_theme ? 0.15 : 0.09;

  double fraction = 0.0;
  if (app->finished) {
    fraction = 1.0;
  } else if (app->duration_us > 0) {
    fraction = (double)app->remaining_us / (double)app->duration_us;
    fraction = CLAMP(fraction, 0.0, 1.0);
  }

  GdkRGBA progress = { 0.0, 0.4706, 0.8431, 1.0 };
  if (app->finished) {
    progress.red = 0.9098;
    progress.green = 0.0667;
    progress.blue = 0.1490;
  } else if (app->running || app->remaining_us < app->duration_us) {
    if (fraction <= 0.10 || app->remaining_us <= 10 * G_USEC_PER_SEC) {
      progress.red = 0.9098;
      progress.green = 0.2588;
      progress.blue = 0.1490;
    } else if (fraction <= 0.25 || (app->duration_us > 60 * G_USEC_PER_SEC &&
                                    app->remaining_us <= 30 * G_USEC_PER_SEC)) {
      progress.red = 1.0;
      progress.green = 0.5961;
      progress.blue = 0.0;
    }
  }

  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_width(cr, line_width);
  gdk_cairo_set_source_rgba(cr, &track);
  cairo_arc(cr, center_x, center_y, radius, 0, 2 * G_PI);
  cairo_stroke(cr);

  if (fraction > 0.0005) {
    double start = -G_PI / 2.0;
    double end = start + 2 * G_PI * fraction;

    GdkRGBA glow = progress;
    glow.alpha = app->finished ? (app->pulse_phase ? 0.32 : 0.12) : 0.16;
    cairo_set_line_width(cr, line_width + (app->finished && app->pulse_phase ? 9.0 : 7.0));
    gdk_cairo_set_source_rgba(cr, &glow);
    cairo_arc(cr, center_x, center_y, radius, start, end);
    cairo_stroke(cr);

    cairo_set_line_width(cr, line_width);
    gdk_cairo_set_source_rgba(cr, &progress);
    cairo_arc(cr, center_x, center_y, radius, start, end);
    cairo_stroke(cr);
  }

  return FALSE;
}

/* --------------------------------------------------------------------------
   Ventana de configuración
   -------------------------------------------------------------------------- */

static void on_settings_preset_clicked(GtkButton *button, gpointer data) {
  App *app = data;
  gint seconds = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "seconds"));
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->hours_spin), seconds / 3600);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->min_spin), (seconds % 3600) / 60);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->sec_spin), seconds % 60);
}

static void on_settings_save(GtkWidget *widget, gpointer data) {
  (void)widget;
  App *app = data;

  gint hours = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->hours_spin));
  gint mins = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->min_spin));
  gint secs = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->sec_spin));
  gint alarm_sec = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->alarm_spin));

  gint total = hours * 3600 + mins * 60 + secs;
  if (total < 1) total = 1;

  app->alarm_duration_sec = CLAMP(alarm_sec, 0, MAX_ALARM_SECONDS);
  set_duration(app, total);

  if (app->settings_window) {
    gtk_widget_destroy(app->settings_window);
  }
}

static void on_settings_cancel(GtkButton *button, gpointer data) {
  (void)button;
  App *app = data;
  if (app->settings_window) {
    gtk_widget_destroy(app->settings_window);
  }
}

static void on_settings_destroy(GtkWidget *widget, gpointer data) {
  (void)widget;
  App *app = data;
  app->settings_window = NULL;
}

static gboolean on_settings_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data) {
  (void)widget;
  App *app = data;
  if (event->keyval == GDK_KEY_Escape) {
    if (app->settings_window) gtk_widget_destroy(app->settings_window);
    return TRUE;
  }
  return FALSE;
}

static GtkWidget *make_spin_column(const char *caption, gint max_val,
                                   gboolean wrap, GtkWidget **out_spin, App *app) {
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  GtkWidget *label = gtk_label_new(caption);
  add_class(label, "settings-hint");
  gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);

  GtkWidget *spin = gtk_spin_button_new_with_range(0, max_val, 1);
  gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(spin), TRUE);
  gtk_spin_button_set_wrap(GTK_SPIN_BUTTON(spin), wrap);
  gtk_entry_set_width_chars(GTK_ENTRY(spin), 3);
  g_signal_connect(spin, "activate", G_CALLBACK(on_settings_save), app);
  gtk_box_pack_start(GTK_BOX(box), spin, FALSE, FALSE, 0);

  *out_spin = spin;
  return box;
}

static void open_settings_window(App *app) {
  if (app->settings_window) {
    gtk_window_present(GTK_WINDOW(app->settings_window));
    return;
  }

  GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  app->settings_window = win;
  gtk_window_set_title(GTK_WINDOW(win), "Configurar temporizador");
  gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
  gtk_window_set_modal(GTK_WINDOW(win), TRUE);
  gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER_ON_PARENT);
  gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
  gtk_window_set_keep_above(GTK_WINDOW(win), TRUE);

  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_container_set_border_width(GTK_CONTAINER(root), 14);
  gtk_container_add(GTK_CONTAINER(win), root);

  GtkWidget *time_heading = gtk_label_new("Duración del temporizador");
  add_class(time_heading, "settings-heading");
  gtk_label_set_xalign(GTK_LABEL(time_heading), 0.0);
  gtk_box_pack_start(GTK_BOX(root), time_heading, FALSE, FALSE, 0);

  GtkWidget *hms_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(hms_row, GTK_ALIGN_CENTER);
  gtk_box_pack_start(GTK_BOX(root), hms_row, FALSE, FALSE, 0);

  gtk_box_pack_start(GTK_BOX(hms_row),
                     make_spin_column("Horas", 99, FALSE, &app->hours_spin, app),
                     FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(hms_row),
                     make_spin_column("Minutos", 59, TRUE, &app->min_spin, app),
                     FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(hms_row),
                     make_spin_column("Segundos", 59, TRUE, &app->sec_spin, app),
                     FALSE, FALSE, 0);

  gint total = (gint)(app->duration_us / G_USEC_PER_SEC);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->hours_spin), total / 3600);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->min_spin), (total % 3600) / 60);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->sec_spin), total % 60);

  GtkWidget *presets = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(presets), 6);
  gtk_grid_set_row_spacing(GTK_GRID(presets), 6);
  gtk_grid_set_column_homogeneous(GTK_GRID(presets), TRUE);
  gtk_box_pack_start(GTK_BOX(root), presets, FALSE, FALSE, 0);

  const struct {
    const char *label;
    gint seconds;
  } preset_data[] = {
      { "1 min", 60 },   { "5 min", 300 },  { "10 min", 600 },
      { "15 min", 900 }, { "30 min", 1800}, { "1 hora", 3600 },
  };
  for (guint i = 0; i < G_N_ELEMENTS(preset_data); i++) {
    GtkWidget *btn = gtk_button_new_with_label(preset_data[i].label);
    add_class(btn, "secondary-button");
    g_object_set_data(G_OBJECT(btn), "seconds", GINT_TO_POINTER(preset_data[i].seconds));
    g_signal_connect(btn, "clicked", G_CALLBACK(on_settings_preset_clicked), app);
    gtk_grid_attach(GTK_GRID(presets), btn, (gint)(i % 3), (gint)(i / 3), 1, 1);
  }

  gtk_box_pack_start(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL),
                     FALSE, FALSE, 2);

  GtkWidget *alarm_heading = gtk_label_new("Sonido al finalizar");
  add_class(alarm_heading, "settings-heading");
  gtk_label_set_xalign(GTK_LABEL(alarm_heading), 0.0);
  gtk_box_pack_start(GTK_BOX(root), alarm_heading, FALSE, FALSE, 0);

  GtkWidget *alarm_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start(GTK_BOX(root), alarm_row, FALSE, FALSE, 0);

  GtkWidget *alarm_lbl = gtk_label_new("Duración (segundos):");
  gtk_label_set_xalign(GTK_LABEL(alarm_lbl), 0.0);
  gtk_widget_set_hexpand(alarm_lbl, TRUE);
  gtk_box_pack_start(GTK_BOX(alarm_row), alarm_lbl, TRUE, TRUE, 0);

  app->alarm_spin = gtk_spin_button_new_with_range(0, MAX_ALARM_SECONDS, 1);
  gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(app->alarm_spin), TRUE);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->alarm_spin), app->alarm_duration_sec);
  g_signal_connect(app->alarm_spin, "activate", G_CALLBACK(on_settings_save), app);
  gtk_box_pack_start(GTK_BOX(alarm_row), app->alarm_spin, FALSE, FALSE, 0);

  GtkWidget *alarm_hint = gtk_label_new("0 = sonar continuamente hasta detener");
  add_class(alarm_hint, "settings-hint");
  gtk_label_set_xalign(GTK_LABEL(alarm_hint), 0.0);
  gtk_box_pack_start(GTK_BOX(root), alarm_hint, FALSE, FALSE, 0);

  GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_set_homogeneous(GTK_BOX(btn_row), TRUE);
  gtk_box_pack_start(GTK_BOX(root), btn_row, FALSE, FALSE, 4);

  GtkWidget *cancel_btn = gtk_button_new_with_label("Cancelar");
  add_class(cancel_btn, "secondary-button");
  g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_settings_cancel), app);
  gtk_box_pack_start(GTK_BOX(btn_row), cancel_btn, TRUE, TRUE, 0);

  GtkWidget *save_btn = gtk_button_new_with_label("Guardar");
  add_class(save_btn, "start-button");
  g_signal_connect(save_btn, "clicked", G_CALLBACK(on_settings_save), app);
  gtk_box_pack_start(GTK_BOX(btn_row), save_btn, TRUE, TRUE, 0);

  g_signal_connect(win, "destroy", G_CALLBACK(on_settings_destroy), app);
  g_signal_connect(win, "key-press-event", G_CALLBACK(on_settings_key_press), app);

  gtk_widget_show_all(win);
  gtk_widget_grab_focus(app->min_spin);
}

/* --------------------------------------------------------------------------
   Eventos de entrada
   -------------------------------------------------------------------------- */

static gboolean on_ring_button(GtkWidget *widget, GdkEventButton *event, gpointer data) {
  (void)widget;
  if (event->type == GDK_BUTTON_PRESS && event->button == 1) {
    toggle_timer(data);
    return TRUE;
  }
  if (event->type == GDK_BUTTON_PRESS && event->button == 3) {
    open_settings_window(data);
    return TRUE;
  }
  return FALSE;
}

static gboolean on_ring_scroll(GtkWidget *widget, GdkEventScroll *event, gpointer data) {
  (void)widget;
  App *app = data;
  gint64 step = (event->state & GDK_SHIFT_MASK) ? 10 * G_USEC_PER_SEC
                                                : 60 * G_USEC_PER_SEC;
  if (event->direction == GDK_SCROLL_UP) {
    adjust_duration(app, step);
    return TRUE;
  }
  if (event->direction == GDK_SCROLL_DOWN) {
    adjust_duration(app, -step);
    return TRUE;
  }
  if (event->direction == GDK_SCROLL_SMOOTH) {
    gdouble dx = 0.0, dy = 0.0;
    if (gdk_event_get_scroll_deltas((GdkEvent *)event, &dx, &dy) && dy != 0.0) {
      adjust_duration(app, dy < 0.0 ? step : -step);
      return TRUE;
    }
  }
  return FALSE;
}

static gboolean on_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data) {
  (void)widget;
  App *app = data;

  if (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;

  switch (event->keyval) {
    case GDK_KEY_space:
      toggle_timer(app);
      return TRUE;
    case GDK_KEY_r:
    case GDK_KEY_R:
      reset_timer(app);
      return TRUE;
    case GDK_KEY_plus:
    case GDK_KEY_equal:
    case GDK_KEY_KP_Add:
      adjust_duration(app, 60 * G_USEC_PER_SEC);
      return TRUE;
    case GDK_KEY_minus:
    case GDK_KEY_underscore:
    case GDK_KEY_KP_Subtract:
      adjust_duration(app, -60 * G_USEC_PER_SEC);
      return TRUE;
    case GDK_KEY_e:
    case GDK_KEY_E:
    case GDK_KEY_c:
    case GDK_KEY_C:
      open_settings_window(app);
      return TRUE;
    case GDK_KEY_m:
    case GDK_KEY_M:
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->sound_button),
                                   !app->sound_enabled);
      return TRUE;
    case GDK_KEY_p:
    case GDK_KEY_P:
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->pin_button),
                                   !app->always_on_top);
      return TRUE;
    case GDK_KEY_Escape:
      gtk_window_iconify(GTK_WINDOW(app->window));
      return TRUE;
    default:
      return FALSE;
  }
}

static void on_start_clicked(GtkButton *button, gpointer data) {
  (void)button;
  toggle_timer(data);
}

static void on_reset_clicked(GtkButton *button, gpointer data) {
  (void)button;
  reset_timer(data);
}

static void on_config_clicked(GtkButton *button, gpointer data) {
  (void)button;
  open_settings_window(data);
}

static void update_sound_button(App *app) {
  GtkWidget *image = gtk_button_get_image(GTK_BUTTON(app->sound_button));
  gtk_image_set_from_icon_name(
      GTK_IMAGE(image),
      app->sound_enabled ? "audio-volume-high-symbolic" : "audio-volume-muted-symbolic",
      GTK_ICON_SIZE_MENU);
  gtk_image_set_pixel_size(GTK_IMAGE(image), 12);
  gtk_widget_set_tooltip_text(app->sound_button,
                              app->sound_enabled ? "Silenciar aviso (M)" : "Activar sonido (M)");
}

static void on_sound_toggled(GtkToggleButton *button, gpointer data) {
  App *app = data;
  app->sound_enabled = gtk_toggle_button_get_active(button);
  app->sound_from_cli = FALSE;
  update_sound_button(app);
  if (!app->sound_enabled) {
    cancel_alarm_sound(app);
    if (app->alert_id) {
      g_source_remove(app->alert_id);
      app->alert_id = 0;
    }
  } else if (app->finished) {
    start_alarm_loop(app);
  }
  save_settings(app);
}

static void on_pin_toggled(GtkToggleButton *button, gpointer data) {
  App *app = data;
  app->always_on_top = gtk_toggle_button_get_active(button);
  app->top_from_cli = FALSE;
  gtk_window_set_keep_above(GTK_WINDOW(app->window), app->always_on_top);
  gtk_widget_set_tooltip_text(app->pin_button, app->always_on_top
                                                   ? "Dejar de mantener siempre visible (P)"
                                                   : "Mantener siempre visible (P)");
  save_settings(app);
}

static gboolean on_window_configure(GtkWidget *widget, GdkEventConfigure *event,
                                    gpointer data) {
  (void)widget;
  App *app = data;
  if (gtk_widget_get_visible(app->window)) {
    app->has_saved_pos = TRUE;
    app->window_x = event->x;
    app->window_y = event->y;
  }
  return FALSE;
}

static void on_window_destroy(GtkWidget *widget, gpointer data) {
  (void)widget;
  App *app = data;
  save_settings(app);
  stop_tick(app);
  stop_alert(app);
  app->window = NULL;
}

static GtkWidget *make_icon(const char *name, gint size) {
  GtkWidget *image = gtk_image_new_from_icon_name(name, GTK_ICON_SIZE_MENU);
  gtk_image_set_pixel_size(GTK_IMAGE(image), size);
  return image;
}

static void on_minimize_clicked(GtkButton *button, gpointer data) {
  (void)button;
  gtk_window_iconify(GTK_WINDOW(data));
}

static void on_close_clicked(GtkButton *button, gpointer data) {
  (void)button;
  gtk_window_close(GTK_WINDOW(data));
}

static gboolean on_titlebar_press(GtkWidget *widget, GdkEventButton *event, gpointer data) {
  (void)widget;
  if (event->type == GDK_BUTTON_PRESS && event->button == 1) {
    gtk_window_begin_move_drag(GTK_WINDOW(data), event->button,
                               (gint)event->x_root, (gint)event->y_root, event->time);
    return TRUE;
  }
  return FALSE;
}

static void build_ui(App *app, GtkApplication *gtk_app) {
  app->window = gtk_application_window_new(gtk_app);
  GtkWindow *window = GTK_WINDOW(app->window);
  gtk_window_set_title(window, "Temporizador");
  gtk_window_set_default_size(window, 224, 268);
  gtk_widget_set_size_request(app->window, 224, 268);
  if (app->has_saved_pos) {
    gtk_window_move(window, app->window_x, app->window_y);
  } else {
    gtk_window_set_position(window, GTK_WIN_POS_CENTER);
  }
  gtk_window_set_keep_above(window, app->always_on_top);
  gtk_window_set_role(window, "temporizador");
  gtk_window_set_resizable(window, FALSE);
  add_class(app->window, "timer-window");

#ifdef ICON_FILE
  {
    GError *error = NULL;
    gtk_window_set_icon_from_file(window, ICON_FILE, &error);
    g_clear_error(&error);
  }
#else
  gtk_window_set_default_icon_name("temporizador");
#endif

  GtkWidget *titlebar_events = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(titlebar_events), FALSE);
  gtk_widget_add_events(titlebar_events, GDK_BUTTON_PRESS_MASK);
  g_signal_connect(titlebar_events, "button-press-event",
                   G_CALLBACK(on_titlebar_press), window);

  GtkWidget *titlebar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  add_class(titlebar, "compact-titlebar");
  gtk_widget_set_size_request(titlebar, -1, 26);
  gtk_container_add(GTK_CONTAINER(titlebar_events), titlebar);

  GtkWidget *title_label = gtk_label_new("Temporizador");
  add_class(title_label, "titlebar-title");
  gtk_label_set_xalign(GTK_LABEL(title_label), 0.0);
  gtk_widget_set_hexpand(title_label, TRUE);
  gtk_box_pack_start(GTK_BOX(titlebar), title_label, TRUE, TRUE, 4);

  GtkWidget *close_button = gtk_button_new();
  gtk_button_set_image(GTK_BUTTON(close_button), make_icon("window-close-symbolic", 12));
  gtk_widget_set_tooltip_text(close_button, "Cerrar");
  add_class(close_button, "titlebar-button");
  gtk_box_pack_end(GTK_BOX(titlebar), close_button, FALSE, FALSE, 0);
  g_signal_connect(close_button, "clicked", G_CALLBACK(on_close_clicked), window);

  GtkWidget *min_button = gtk_button_new();
  gtk_button_set_image(GTK_BUTTON(min_button), make_icon("window-minimize-symbolic", 12));
  gtk_widget_set_tooltip_text(min_button, "Minimizar (Esc)");
  add_class(min_button, "titlebar-button");
  gtk_box_pack_end(GTK_BOX(titlebar), min_button, FALSE, FALSE, 0);
  g_signal_connect(min_button, "clicked", G_CALLBACK(on_minimize_clicked), window);

  app->sound_button = gtk_toggle_button_new();
  gtk_button_set_image(GTK_BUTTON(app->sound_button), make_icon("audio-volume-high-symbolic", 12));
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->sound_button), app->sound_enabled);
  add_class(app->sound_button, "titlebar-button");
  gtk_box_pack_end(GTK_BOX(titlebar), app->sound_button, FALSE, FALSE, 0);
  g_signal_connect(app->sound_button, "toggled", G_CALLBACK(on_sound_toggled), app);
  update_sound_button(app);

  app->pin_button = gtk_toggle_button_new();
  gtk_button_set_image(GTK_BUTTON(app->pin_button), make_icon("view-pin-symbolic", 12));
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->pin_button), app->always_on_top);
  gtk_widget_set_tooltip_text(app->pin_button, app->always_on_top
                                                   ? "Dejar de mantener siempre visible (P)"
                                                   : "Mantener siempre visible (P)");
  add_class(app->pin_button, "titlebar-button");
  gtk_box_pack_end(GTK_BOX(titlebar), app->pin_button, FALSE, FALSE, 0);
  g_signal_connect(app->pin_button, "toggled", G_CALLBACK(on_pin_toggled), app);

  gtk_window_set_titlebar(window, titlebar_events);

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_container_set_border_width(GTK_CONTAINER(outer), 10);
  gtk_container_add(GTK_CONTAINER(window), outer);

  GtkWidget *overlay = gtk_overlay_new();
  gtk_widget_set_hexpand(overlay, TRUE);
  gtk_widget_set_vexpand(overlay, TRUE);
  gtk_widget_set_size_request(overlay, -1, 142);
  gtk_box_pack_start(GTK_BOX(outer), overlay, TRUE, TRUE, 0);

  app->ring = gtk_drawing_area_new();
  gtk_widget_set_size_request(app->ring, 142, 142);
  gtk_widget_set_hexpand(app->ring, TRUE);
  gtk_widget_set_vexpand(app->ring, TRUE);
  gtk_widget_add_events(app->ring,
                        GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_widget_set_tooltip_text(app->ring,
                              "Clic: iniciar/pausar · Clic der.: configurar · Rueda: ±1 min");
  g_signal_connect(app->ring, "draw", G_CALLBACK(draw_ring), app);
  g_signal_connect(app->ring, "button-press-event", G_CALLBACK(on_ring_button), app);
  g_signal_connect(app->ring, "scroll-event", G_CALLBACK(on_ring_scroll), app);
  gtk_container_add(GTK_CONTAINER(overlay), app->ring);

  GtkWidget *center = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_halign(center, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(center, GTK_ALIGN_CENTER);

  app->time_label = gtk_label_new("05:00");
  add_class(app->time_label, "time-label");
  gtk_label_set_xalign(GTK_LABEL(app->time_label), 0.5);
  gtk_box_pack_start(GTK_BOX(center), app->time_label, FALSE, FALSE, 0);

  app->status_label = gtk_label_new("Listo");
  add_class(app->status_label, "status-label");
  gtk_label_set_xalign(GTK_LABEL(app->status_label), 0.5);
  gtk_box_pack_start(GTK_BOX(center), app->status_label, FALSE, FALSE, 0);

  GtkWidget *center_events = gtk_event_box_new();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(center_events), FALSE);
  gtk_widget_add_events(center_events,
                        GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
  gtk_container_add(GTK_CONTAINER(center_events), center);
  g_signal_connect(center_events, "button-press-event", G_CALLBACK(on_ring_button), app);
  g_signal_connect(center_events, "scroll-event", G_CALLBACK(on_ring_scroll), app);
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay), center_events);

  app->start_button = gtk_button_new();
  add_class(app->start_button, "start-button");
  gtk_widget_set_hexpand(app->start_button, TRUE);
  GtkWidget *start_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_halign(start_box, GTK_ALIGN_CENTER);
  app->start_icon = gtk_image_new_from_icon_name("media-playback-start-symbolic",
                                                 GTK_ICON_SIZE_BUTTON);
  app->start_label = gtk_label_new("Iniciar");
  gtk_box_pack_start(GTK_BOX(start_box), app->start_icon, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(start_box), app->start_label, FALSE, FALSE, 0);
  gtk_container_add(GTK_CONTAINER(app->start_button), start_box);
  gtk_box_pack_start(GTK_BOX(outer), app->start_button, FALSE, FALSE, 0);
  g_signal_connect(app->start_button, "clicked", G_CALLBACK(on_start_clicked), app);

  GtkWidget *actions = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(actions), 6);
  gtk_grid_set_column_homogeneous(GTK_GRID(actions), TRUE);
  gtk_box_pack_start(GTK_BOX(outer), actions, FALSE, FALSE, 0);

  app->reset_button = gtk_button_new_with_label("Restablecer");
  gtk_widget_set_tooltip_text(app->reset_button, "Restablecer (R)");
  add_class(app->reset_button, "secondary-button");
  gtk_widget_set_hexpand(app->reset_button, TRUE);
  gtk_grid_attach(GTK_GRID(actions), app->reset_button, 0, 0, 1, 1);
  g_signal_connect(app->reset_button, "clicked", G_CALLBACK(on_reset_clicked), app);

  app->config_button = gtk_button_new_with_label("Configurar");
  gtk_widget_set_tooltip_text(app->config_button, "Configurar tiempo y sonido (E)");
  add_class(app->config_button, "secondary-button");
  gtk_widget_set_hexpand(app->config_button, TRUE);
  gtk_grid_attach(GTK_GRID(actions), app->config_button, 1, 0, 1, 1);
  g_signal_connect(app->config_button, "clicked", G_CALLBACK(on_config_clicked), app);

  g_signal_connect(window, "configure-event", G_CALLBACK(on_window_configure), app);
  g_signal_connect(window, "destroy", G_CALLBACK(on_window_destroy), app);
  g_signal_connect(window, "key-press-event", G_CALLBACK(on_key_press), app);

  update_ui(app);
  gtk_widget_show_all(app->window);
}

/* --------------------------------------------------------------------------
   Aplicación
   -------------------------------------------------------------------------- */

static void on_activate(GtkApplication *gtk_app, gpointer data) {
  (void)data;
  App *app = &app_state;

  if (app->window) {
    gtk_window_deiconify(GTK_WINDOW(app->window));
    gtk_window_present(GTK_WINDOW(app->window));
    return;
  }

  app->duration_us = DEFAULT_SECONDS * G_USEC_PER_SEC;
  app->remaining_us = app->duration_us;
  app->alarm_duration_sec = DEFAULT_ALARM_SECONDS;
  app->sound_enabled = TRUE;
  app->always_on_top = TRUE;
  app->tick_id = 0;
  app->alert_id = 0;
  app->pulse_id = 0;
  app->pulse_phase = FALSE;
  app->has_saved_pos = FALSE;
  app->settings_window = NULL;

  load_settings(app);

  if (cli_seconds > 0) {
    app->duration_us = seconds_to_us(cli_seconds);
    app->remaining_us = app->duration_us;
  }
  if (cli_no_top) app->always_on_top = FALSE;
  if (cli_mute) app->sound_enabled = FALSE;

  app->duration_from_cli = cli_seconds > 0;
  app->sound_from_cli = cli_mute;
  app->top_from_cli = cli_no_top;

  if (ca_context_create(&app->sound_context) == CA_SUCCESS) {
    ca_context_change_props(app->sound_context,
                            CA_PROP_APPLICATION_NAME, APP_NAME,
                            CA_PROP_APPLICATION_ID, APP_ID,
                            NULL);
  } else {
    app->sound_context = NULL;
  }

  load_css();
  build_ui(app, gtk_app);

  if (cli_start) start_timer(app);
}

int main(int argc, char **argv) {
  GOptionEntry entries[] = {
      { "segundos", 's', 0, G_OPTION_ARG_INT, &cli_seconds,
        "Duración inicial en segundos", "N" },
      { "iniciar", 'i', 0, G_OPTION_ARG_NONE, &cli_start,
        "Inicia la cuenta atrás al abrir", NULL },
      { "sin-siempre-visible", 0, 0, G_OPTION_ARG_NONE, &cli_no_top,
        "No mantiene la ventana encima de las demás", NULL },
      { "silenciar", 0, 0, G_OPTION_ARG_NONE, &cli_mute,
        "Desactiva el sonido en esta sesión", NULL },
      { NULL, 0, 0, 0, NULL, NULL, NULL },
  };

  GtkApplication *gtk_app =
      gtk_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);
  g_application_add_main_option_entries(G_APPLICATION(gtk_app), entries);
  g_signal_connect(gtk_app, "activate", G_CALLBACK(on_activate), NULL);

  gint status = g_application_run(G_APPLICATION(gtk_app), argc, argv);
  if (app_state.sound_context) ca_context_destroy(app_state.sound_context);
  g_object_unref(gtk_app);

  return status;
}
