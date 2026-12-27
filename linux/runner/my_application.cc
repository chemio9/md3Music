#include "my_application.h"

#include <flutter_linux/flutter_linux.h>
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#endif

#include "floating_lyric_window.h"
#include "flutter/generated_plugin_registrant.h"

struct _MyApplication {
  GtkApplication parent_instance;
  GtkWindow* window;
  FlMethodChannel* external_media_channel;
  FlMethodChannel* floating_lyric_channel;
  FloatingLyricWindow* floating_lyric;
  gboolean first_frame_rendered;
  gboolean external_media_ready;
  gchar* pending_uri;
  gchar* pending_path;
};

G_DEFINE_TYPE(MyApplication, my_application, GTK_TYPE_APPLICATION)

static FlValue* lookup_arg(FlValue* args, const gchar* key) {
  if (!args || fl_value_get_type(args) != FL_VALUE_TYPE_MAP) return nullptr;
  return fl_value_lookup_string(args, key);
}

static std::string string_arg(FlValue* args, const gchar* key,
                              const gchar* fallback = "") {
  FlValue* value = lookup_arg(args, key);
  if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_STRING) {
    return fallback;
  }
  return fl_value_get_string(value);
}

static int int_arg(FlValue* args, const gchar* key, int fallback) {
  FlValue* value = lookup_arg(args, key);
  if (!value) return fallback;
  if (fl_value_get_type(value) == FL_VALUE_TYPE_INT) {
    return static_cast<int>(fl_value_get_int(value));
  }
  if (fl_value_get_type(value) == FL_VALUE_TYPE_FLOAT) {
    return static_cast<int>(fl_value_get_float(value));
  }
  return fallback;
}

static double double_arg(FlValue* args, const gchar* key, double fallback) {
  FlValue* value = lookup_arg(args, key);
  if (!value) return fallback;
  if (fl_value_get_type(value) == FL_VALUE_TYPE_FLOAT) {
    return fl_value_get_float(value);
  }
  if (fl_value_get_type(value) == FL_VALUE_TYPE_INT) {
    return static_cast<double>(fl_value_get_int(value));
  }
  return fallback;
}

static bool bool_arg(FlValue* args, const gchar* key, bool fallback) {
  FlValue* value = lookup_arg(args, key);
  if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_BOOL) {
    return fallback;
  }
  return fl_value_get_bool(value);
}

static std::uint32_t color_arg(FlValue* args, const gchar* key,
                               std::uint32_t fallback) {
  FlValue* value = lookup_arg(args, key);
  if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_INT) {
    return fallback;
  }
  return static_cast<std::uint32_t>(
      static_cast<std::uint64_t>(fl_value_get_int(value)));
}

static std::vector<FloatingLyricWord> words_arg(FlValue* args) {
  std::vector<FloatingLyricWord> words;
  FlValue* value = lookup_arg(args, "words");
  if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_LIST) return words;
  const size_t count = fl_value_get_length(value);
  words.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    FlValue* item = fl_value_get_list_value(value, i);
    if (!item || fl_value_get_type(item) != FL_VALUE_TYPE_MAP) continue;
    const std::string text = string_arg(item, "t");
    if (text.empty()) continue;
    FloatingLyricWord word;
    word.text = text;
    word.start_ms = int_arg(item, "s", 0);
    word.duration_ms = int_arg(item, "d", 0);
    words.push_back(std::move(word));
  }
  return words;
}

static void respond_bool(FlMethodCall* method_call, bool value) {
  g_autoptr(FlValue) result = fl_value_new_bool(value);
  g_autoptr(GError) error = nullptr;
  if (!fl_method_call_respond_success(method_call, result, &error)) {
    g_warning("Failed to respond to method call: %s", error->message);
  }
}

static FlValue* build_external_media_value(const gchar* uri,
                                           const gchar* path) {
  FlValue* value = fl_value_new_map();
  fl_value_set_string_take(value, "uri", fl_value_new_string(uri));
  fl_value_set_string_take(value, "path", fl_value_new_string(path));
  return value;
}

static void push_external_media(MyApplication* self,
                                const gchar* uri,
                                const gchar* path) {
  if (!self->external_media_channel || !self->external_media_ready) return;
  g_autoptr(FlValue) args = build_external_media_value(uri, path);
  fl_method_channel_invoke_method(self->external_media_channel,
                                  "onExternalMedia", args, nullptr, nullptr,
                                  nullptr);
}

static void queue_external_media(MyApplication* self, GFile* file) {
  g_autofree gchar* file_path = g_file_get_path(file);
  if (!file_path) return;
  g_autofree gchar* path = g_canonicalize_filename(file_path, nullptr);
  g_autofree gchar* uri = g_file_get_uri(file);

  g_free(self->pending_uri);
  g_free(self->pending_path);
  self->pending_uri = g_strdup(uri);
  self->pending_path = g_strdup(path);

  if (self->external_media_ready) {
    push_external_media(self, uri, path);
    g_clear_pointer(&self->pending_uri, g_free);
    g_clear_pointer(&self->pending_path, g_free);
  }
}

static void external_media_method_call_cb(FlMethodChannel* channel,
                                         FlMethodCall* method_call,
                                         gpointer user_data) {
  (void)channel;
  MyApplication* self = MY_APPLICATION(user_data);
  const gchar* name = fl_method_call_get_name(method_call);
  if (g_strcmp0(name, "takePendingMedia") != 0) {
    fl_method_call_respond_not_implemented(method_call, nullptr);
    return;
  }

  self->external_media_ready = TRUE;
  g_autoptr(FlValue) result = nullptr;
  if (self->pending_path) {
    result = build_external_media_value(self->pending_uri, self->pending_path);
    g_clear_pointer(&self->pending_uri, g_free);
    g_clear_pointer(&self->pending_path, g_free);
  }

  g_autoptr(GError) error = nullptr;
  if (!fl_method_call_respond_success(method_call, result, &error)) {
    g_warning("Failed to respond to takePendingMedia: %s", error->message);
  }
}

static void floating_lyric_method_call_cb(FlMethodChannel* channel,
                                          FlMethodCall* method_call,
                                          gpointer user_data) {
  (void)channel;
  MyApplication* self = MY_APPLICATION(user_data);
  FlValue* args = fl_method_call_get_args(method_call);
  const gchar* name = fl_method_call_get_name(method_call);

  if (g_strcmp0(name, "hasOverlayPermission") == 0 ||
      g_strcmp0(name, "isScreenOn") == 0) {
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "isFloatingLyricWindowRunning") == 0) {
    respond_bool(method_call,
                 self->floating_lyric && self->floating_lyric->IsRunning());
  } else if (g_strcmp0(name, "startFloatingLyric") == 0) {
    const bool started =
        self->floating_lyric &&
        self->floating_lyric->Start(string_arg(args, "lyric"),
                                    string_arg(args, "title"));
    respond_bool(method_call, started);
  } else if (g_strcmp0(name, "stopFloatingLyric") == 0) {
    if (self->floating_lyric) self->floating_lyric->Stop();
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "updateLyric") == 0) {
    if (self->floating_lyric) {
      self->floating_lyric->UpdateLyric(
          string_arg(args, "lyric"), string_arg(args, "nextLyric"),
          string_arg(args, "placeholder"), words_arg(args),
          int_arg(args, "positionMs", 0));
    }
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "updateTitle") == 0) {
    if (self->floating_lyric) {
      self->floating_lyric->UpdateTitle(string_arg(args, "title"));
    }
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "setDesktopLyricConfig") == 0) {
    if (self->floating_lyric) {
      self->floating_lyric->SetConfig(
          double_arg(args, "fontSize", 40.0),
          double_arg(args, "displayScale", 1.0),
          bool_arg(args, "doubleLine", true), int_arg(args, "opacity", 50),
          bool_arg(args, "locked", false),
          color_arg(args, "gradientStart", 0xFF00E5FF),
          color_arg(args, "gradientEnd", 0xFFFF00FF),
          color_arg(args, "unplayedColor", 0xFFFFFFFF),
          int_arg(args, "colorMode", 0),
          color_arg(args, "customStart", 0xFF00E5FF),
          color_arg(args, "customEnd", 0xFFFF00FF),
          color_arg(args, "customUnplayed", 0xFFFFFFFF),
          bool_arg(args, "allowHorizontalMove", true));
    }
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "updateProgress") == 0) {
    if (self->floating_lyric) {
      self->floating_lyric->UpdateProgress(int_arg(args, "position", 0));
    }
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "setPlaying") == 0) {
    if (self->floating_lyric) {
      self->floating_lyric->UpdatePlaying(
          bool_arg(args, "isPlaying", false));
    }
    respond_bool(method_call, TRUE);
  } else if (g_strcmp0(name, "setStatusBarLyricMode") == 0 ||
             g_strcmp0(name, "consumePendingOpenCardLyric") == 0) {
    respond_bool(method_call, FALSE);
  } else if (g_strcmp0(name, "updateBluetoothLyric") == 0 ||
             g_strcmp0(name, "setBluetoothLyricEnabled") == 0 ||
             g_strcmp0(name, "updateLyricInfo") == 0 ||
             g_strcmp0(name, "updateCarWithLyricLine") == 0 ||
             g_strcmp0(name, "updateVivoMixLists") == 0 ||
             g_strcmp0(name, "refreshVivoMixChildren") == 0 ||
             g_strcmp0(name, "updateVivoMixState") == 0) {
    respond_bool(method_call, TRUE);
  } else {
    fl_method_call_respond_not_implemented(method_call, nullptr);
  }
}

static void window_destroyed(GtkWidget* widget, gpointer user_data) {
  MyApplication* self = MY_APPLICATION(user_data);
  if (self->window != GTK_WINDOW(widget)) return;
  self->window = nullptr;
  self->first_frame_rendered = FALSE;
  self->external_media_ready = FALSE;
  if (self->floating_lyric) self->floating_lyric->Stop();
  g_clear_object(&self->floating_lyric_channel);
  g_clear_object(&self->external_media_channel);
}

static void first_frame_cb(MyApplication* self, FlView* view) {
  (void)view;
  self->first_frame_rendered = TRUE;
  if (!self->window) return;
  gtk_widget_show(GTK_WIDGET(self->window));
  gtk_window_present(self->window);
}

static void present_window(MyApplication* self) {
  if (!self->window || !self->first_frame_rendered) return;
  gtk_widget_show(GTK_WIDGET(self->window));
  gtk_window_present(self->window);
}

static void create_main_window(MyApplication* self) {
  GtkWindow* window =
      GTK_WINDOW(gtk_application_window_new(GTK_APPLICATION(self)));
  self->window = window;
  g_signal_connect(window, "destroy", G_CALLBACK(window_destroyed), self);

  // Use a header bar when running in GNOME as this is the common style used
  // by applications and is the setup most people will be using (e.g. Ubuntu
  // desktop).
  // If running on X and not using GNOME then just use a traditional title bar
  // in case the window manager does more exotic layout, e.g. tiling.
  // If running on Wayland assume the header bar will work (may need changing
  // if future cases occur).
  gboolean use_header_bar = TRUE;
#ifdef GDK_WINDOWING_X11
  GdkScreen* screen = gtk_window_get_screen(window);
  if (GDK_IS_X11_SCREEN(screen)) {
    const gchar* wm_name = gdk_x11_screen_get_window_manager_name(screen);
    if (g_strcmp0(wm_name, "GNOME Shell") != 0) {
      use_header_bar = FALSE;
    }
  }
#endif
  if (use_header_bar) {
    GtkHeaderBar* header_bar = GTK_HEADER_BAR(gtk_header_bar_new());
    gtk_widget_show(GTK_WIDGET(header_bar));
    gtk_header_bar_set_title(header_bar, "MD3Music");
    gtk_header_bar_set_show_close_button(header_bar, TRUE);
    gtk_window_set_titlebar(window, GTK_WIDGET(header_bar));
  } else {
    gtk_window_set_title(window, "MD3Music");
  }

  gtk_window_set_default_size(window, 1280, 720);

  g_autoptr(FlDartProject) project = fl_dart_project_new();
  FlView* view = fl_view_new(project);
  GdkRGBA background_color;
  // Background defaults to black, override it here if necessary, e.g. #00000000
  // for transparent.
  gdk_rgba_parse(&background_color, "#000000");
  fl_view_set_background_color(view, &background_color);
  gtk_widget_show(GTK_WIDGET(view));
  gtk_container_add(GTK_CONTAINER(window), GTK_WIDGET(view));

  // Show the window when Flutter renders.
  // Requires the view to be realized so we can start rendering.
  g_signal_connect_swapped(view, "first-frame", G_CALLBACK(first_frame_cb),
                           self);
  gtk_widget_realize(GTK_WIDGET(view));

  fl_register_plugins(FL_PLUGIN_REGISTRY(view));

  g_autoptr(FlStandardMethodCodec) codec = fl_standard_method_codec_new();
  self->external_media_channel = fl_method_channel_new(
      fl_engine_get_binary_messenger(fl_view_get_engine(view)),
      "com.md3music.md3music/external_media", FL_METHOD_CODEC(codec));
  fl_method_channel_set_method_call_handler(
      self->external_media_channel, external_media_method_call_cb, self,
      nullptr);
  self->floating_lyric_channel = fl_method_channel_new(
      fl_engine_get_binary_messenger(fl_view_get_engine(view)),
      "com.md3music.md3music/floating_lyric", FL_METHOD_CODEC(codec));
  fl_method_channel_set_method_call_handler(
      self->floating_lyric_channel, floating_lyric_method_call_cb, self,
      nullptr);

  gtk_widget_grab_focus(GTK_WIDGET(view));
}

// Implements GApplication::activate.
static void my_application_activate(GApplication* application) {
  MyApplication* self = MY_APPLICATION(application);
  if (!self->window) {
    create_main_window(self);
    return;
  }
  present_window(self);
}

// Implements GApplication::open.
static void my_application_open(GApplication* application,
                                GFile** files,
                                gint n_files,
                                const gchar* hint) {
  (void)hint;
  MyApplication* self = MY_APPLICATION(application);
  if (!self->window) create_main_window(self);
  for (gint i = 0; i < n_files; ++i) {
    queue_external_media(self, files[i]);
  }
  present_window(self);
}

// Implements GApplication::startup.
static void my_application_startup(GApplication* application) {
  G_APPLICATION_CLASS(my_application_parent_class)->startup(application);
}

// Implements GApplication::shutdown.
static void my_application_shutdown(GApplication* application) {
  MyApplication* self = MY_APPLICATION(application);
  if (self->floating_lyric) self->floating_lyric->Stop();
  G_APPLICATION_CLASS(my_application_parent_class)->shutdown(application);
}

// Implements GObject::dispose.
static void my_application_dispose(GObject* object) {
  MyApplication* self = MY_APPLICATION(object);
  if (self->floating_lyric) {
    self->floating_lyric->Stop();
    delete self->floating_lyric;
    self->floating_lyric = nullptr;
  }
  g_clear_object(&self->floating_lyric_channel);
  g_clear_object(&self->external_media_channel);
  g_clear_pointer(&self->pending_uri, g_free);
  g_clear_pointer(&self->pending_path, g_free);
  G_OBJECT_CLASS(my_application_parent_class)->dispose(object);
}

static void my_application_class_init(MyApplicationClass* klass) {
  G_APPLICATION_CLASS(klass)->activate = my_application_activate;
  G_APPLICATION_CLASS(klass)->open = my_application_open;
  G_APPLICATION_CLASS(klass)->startup = my_application_startup;
  G_APPLICATION_CLASS(klass)->shutdown = my_application_shutdown;
  G_OBJECT_CLASS(klass)->dispose = my_application_dispose;
}

static void my_application_init(MyApplication* self) {
  self->floating_lyric = new FloatingLyricWindow();
}

MyApplication* my_application_new() {
  // Set the program name to the application ID, which helps various systems
  // like GTK and desktop environments map this running application to its
  // corresponding .desktop file. This ensures better integration by allowing
  // the application to be recognized beyond the binary name.
  g_set_prgname(APPLICATION_ID);

  return MY_APPLICATION(g_object_new(my_application_get_type(),
                                     "application-id", APPLICATION_ID, "flags",
                                     G_APPLICATION_HANDLES_OPEN, nullptr));
}
