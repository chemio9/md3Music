#include "floating_lyric_window.h"

#include <algorithm>
#include <cmath>
#include <limits>

#if defined(MD3_HAVE_GTK_LAYER_SHELL)
#include <gtk-layer-shell/gtk-layer-shell.h>
#endif

namespace {

constexpr int kPaddingX = 28;
constexpr int kPaddingY = 14;
constexpr int kLineGap = 4;
constexpr int kMinWidth = 320;
constexpr int kMaxWidth = 960;
constexpr int kBottomMargin = 48;

struct Rgba {
  double r;
  double g;
  double b;
  double a;
};

double ClampDouble(double value, double low, double high) {
  return value < low ? low : (value > high ? high : value);
}

int ClampInt(int value, int low, int high) {
  return value < low ? low : (value > high ? high : value);
}

Rgba ColorFromArgb(std::uint32_t argb) {
  return Rgba{
      static_cast<double>((argb >> 16) & 0xFF) / 255.0,
      static_cast<double>((argb >> 8) & 0xFF) / 255.0,
      static_cast<double>(argb & 0xFF) / 255.0,
      static_cast<double>((argb >> 24) & 0xFF) / 255.0,
  };
}

std::string SingleLine(const std::string& value) {
  std::string result = value;
  for (char& c : result) {
    if (c == '\n' || c == '\r') c = ' ';
  }
  return result;
}

void SetSource(cairo_t* cr, const Rgba& color) {
  cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a);
}

PangoLayout* CreateLayout(PangoContext* context, const std::string& text,
                          double font_px, int max_width, bool ellipsize,
                          int line_height = 0) {
  PangoLayout* layout = pango_layout_new(context);
  PangoFontDescription* desc = pango_font_description_new();
  pango_font_description_set_family(desc, "Noto Sans CJK SC");
  pango_font_description_set_weight(desc, PANGO_WEIGHT_MEDIUM);
  pango_font_description_set_absolute_size(desc, font_px * PANGO_SCALE);
  pango_layout_set_font_description(layout, desc);
  pango_font_description_free(desc);
  pango_layout_set_single_paragraph_mode(layout, TRUE);
  pango_layout_set_text(layout, text.c_str(), static_cast<int>(text.size()));
  if (max_width > 0) {
    pango_layout_set_width(layout, max_width * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_CHAR);
    if (line_height > 0) {
      pango_layout_set_height(layout, line_height * PANGO_SCALE);
    }
    if (ellipsize) pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
  }
  return layout;
}

int LineHeight(PangoContext* context, double font_px) {
  PangoLayout* probe = CreateLayout(context, "Ag", font_px, -1, false);
  int width = 0;
  int height = 0;
  pango_layout_get_pixel_size(probe, &width, &height);
  g_object_unref(probe);
  if (height <= 0) {
    height = static_cast<int>(std::ceil(font_px * 1.4));
  }
  return height;
}

void AddRoundedRect(cairo_t* cr, double x, double y, double width,
                    double height, double radius) {
  if (width <= 0 || height <= 0) return;
  radius = std::min(radius, std::min(width, height) / 2.0);
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + width - radius, y + radius, radius, -M_PI / 2.0, 0);
  cairo_arc(cr, x + width - radius, y + height - radius, radius, 0,
            M_PI / 2.0);
  cairo_arc(cr, x + radius, y + height - radius, radius, M_PI / 2.0,
            M_PI);
  cairo_arc(cr, x + radius, y + radius, radius, M_PI, 3.0 * M_PI / 2.0);
  cairo_close_path(cr);
}

void DrawShadow(cairo_t* cr, PangoLayout* layout, double x, double y) {
  cairo_save(cr);
  cairo_translate(cr, x + 1.5, y + 1.5);
  cairo_set_source_rgba(cr, 0, 0, 0, 0.65);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
}

void DrawSolid(cairo_t* cr, PangoLayout* layout, double x, double y,
               const Rgba& color, bool shadow) {
  if (shadow) DrawShadow(cr, layout, x, y);
  cairo_save(cr);
  cairo_translate(cr, x, y);
  SetSource(cr, color);
  pango_cairo_show_layout(cr, layout);
  cairo_restore(cr);
}

void DrawGradient(cairo_t* cr, PangoLayout* layout, double x, double y,
                  double width, const Rgba& start, const Rgba& end,
                  bool shadow) {
  if (shadow) DrawShadow(cr, layout, x, y);
  cairo_save(cr);
  cairo_translate(cr, x, y);
  cairo_pattern_t* pattern =
      cairo_pattern_create_linear(0, 0, std::max(1.0, width), 0);
  cairo_pattern_add_color_stop_rgba(pattern, 0, start.r, start.g, start.b,
                                    start.a);
  cairo_pattern_add_color_stop_rgba(pattern, 1, end.r, end.g, end.b, end.a);
  cairo_set_source(cr, pattern);
  pango_cairo_layout_path(cr, layout);
  cairo_fill(cr);
  cairo_pattern_destroy(pattern);
  cairo_restore(cr);
}

bool WordsMatch(const std::string& shown,
                const std::vector<FloatingLyricWord>& words) {
  std::string joined;
  for (const auto& word : words) joined += word.text;
  return joined == shown;
}

}  // namespace

FloatingLyricWindow::~FloatingLyricWindow() { Stop(); }

bool FloatingLyricWindow::Start(const std::string& lyric,
                                const std::string& title) {
  lyric_ = SingleLine(lyric);
  title_ = SingleLine(title);
  next_.clear();
  placeholder_.clear();
  words_.clear();
  position_ms_ = 0;
  position_tick_us_ = g_get_monotonic_time();
  playing_ = false;
  has_lyric_update_ = false;
  EnsureWindow();
  UpdateWindowSize();
  UpdateAnimation();
  gtk_widget_show_all(GTK_WIDGET(window_));
  QueueDraw();
  return window_ != nullptr;
}

void FloatingLyricWindow::Stop() {
  if (animation_source_ != 0) {
    g_source_remove(animation_source_);
    animation_source_ = 0;
  }
  GtkWindow* window = window_;
  window_ = nullptr;
  area_ = nullptr;
  if (window != nullptr) gtk_widget_destroy(GTK_WIDGET(window));
  words_.clear();
  next_.clear();
  placeholder_.clear();
  lyric_.clear();
  title_.clear();
  position_ms_ = 0;
  position_tick_us_ = 0;
  playing_ = false;
  has_lyric_update_ = false;
}

void FloatingLyricWindow::UpdateLyric(
    const std::string& lyric, const std::string& next,
    const std::string& placeholder,
    const std::vector<FloatingLyricWord>& words, int position_ms) {
  lyric_ = SingleLine(lyric);
  next_ = SingleLine(next);
  placeholder_ = SingleLine(placeholder);
  words_ = words;
  position_ms_ = position_ms < 0 ? 0 : position_ms;
  position_tick_us_ = g_get_monotonic_time();
  has_lyric_update_ = true;
  if (window_ == nullptr) return;
  UpdateWindowSize();
  UpdateAnimation();
  QueueDraw();
}

void FloatingLyricWindow::UpdateTitle(const std::string& title) {
  title_ = SingleLine(title);
  if (window_ == nullptr) return;
  UpdateWindowSize();
  QueueDraw();
}

void FloatingLyricWindow::UpdateProgress(int position_ms) {
  position_ms_ = position_ms < 0 ? 0 : position_ms;
  position_tick_us_ = g_get_monotonic_time();
  QueueDraw();
}

void FloatingLyricWindow::UpdatePlaying(bool playing) {
  if (playing_ && !playing) {
    position_ms_ = CurrentPositionMs();
  }
  playing_ = playing;
  position_tick_us_ = g_get_monotonic_time();
  UpdateAnimation();
  QueueDraw();
}

void FloatingLyricWindow::SetConfig(
    double font_size, double display_scale, bool double_line, int opacity,
    bool locked, std::uint32_t gradient_start,
    std::uint32_t gradient_end, std::uint32_t unplayed_color, int color_mode,
    std::uint32_t custom_start, std::uint32_t custom_end,
    std::uint32_t custom_unplayed, bool allow_horizontal_move) {
  font_size_ = ClampDouble(font_size, 10.0, 100.0);
  display_scale_ = ClampDouble(display_scale, 0.85, 1.6);
  double_line_ = double_line;
  opacity_ = ClampInt(opacity, 0, 100);
  locked_ = locked;
  allow_horizontal_move_ = allow_horizontal_move;
  gradient_start_ = gradient_start;
  gradient_end_ = gradient_end;
  unplayed_color_ = unplayed_color;
  color_mode_ = color_mode == 1 ? 1 : 0;
  custom_start_ = custom_start;
  custom_end_ = custom_end;
  custom_unplayed_ = custom_unplayed;
  if (window_ == nullptr) return;
  UpdateWindowSize();
  UpdateAnimation();
  QueueDraw();
}

void FloatingLyricWindow::EnsureWindow() {
  if (window_ != nullptr) return;

  window_ = GTK_WINDOW(gtk_window_new(GTK_WINDOW_TOPLEVEL));
  gtk_window_set_title(window_, "MD3Music 桌面歌词");
  gtk_window_set_decorated(window_, FALSE);
  gtk_window_set_resizable(window_, FALSE);
  gtk_window_set_accept_focus(window_, FALSE);
  gtk_window_set_focus_on_map(window_, FALSE);
  gtk_window_set_skip_taskbar_hint(window_, TRUE);
  gtk_window_set_skip_pager_hint(window_, TRUE);
  gtk_window_set_type_hint(window_, GDK_WINDOW_TYPE_HINT_UTILITY);
  gtk_widget_set_name(GTK_WIDGET(window_), "md3music-floating-lyric");
  gtk_widget_set_app_paintable(GTK_WIDGET(window_), TRUE);

  GdkScreen* screen = gtk_widget_get_screen(GTK_WIDGET(window_));
  GdkVisual* visual =
      screen != nullptr ? gdk_screen_get_rgba_visual(screen) : nullptr;
  if (visual != nullptr) {
    gtk_widget_set_visual(GTK_WIDGET(window_), visual);
  }

  GtkCssProvider* css = gtk_css_provider_new();
  gtk_css_provider_load_from_data(
      css,
      "#md3music-floating-lyric {"
      " background-color: rgba(0,0,0,0);"
      " background-image: none;"
      " border: none;"
      " box-shadow: none;"
      "}",
      -1, nullptr);
  GtkStyleContext* style = gtk_widget_get_style_context(GTK_WIDGET(window_));
  gtk_style_context_add_provider(style, GTK_STYLE_PROVIDER(css),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(css);

  bool layer_shell = false;
#if defined(MD3_HAVE_GTK_LAYER_SHELL)
  if (gtk_layer_is_supported()) {
    gtk_layer_init_for_window(window_);
    gtk_layer_set_namespace(window_, "md3music-lyrics");
    gtk_layer_set_layer(window_, GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_anchor(window_, GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_margin(window_, GTK_LAYER_SHELL_EDGE_BOTTOM, kBottomMargin);
    gtk_layer_set_exclusive_zone(window_, 0);
    gtk_layer_set_keyboard_mode(window_, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    layer_shell = true;
  }
#endif
  if (!layer_shell) {
    gtk_window_set_keep_above(window_, TRUE);
  }

  area_ = gtk_drawing_area_new();
  gtk_widget_set_can_focus(area_, FALSE);
  gtk_widget_set_size_request(area_, kMinWidth, 64);
  g_signal_connect(area_, "draw", G_CALLBACK(OnDraw), this);
  gtk_container_add(GTK_CONTAINER(window_), area_);
  g_signal_connect(window_, "destroy", G_CALLBACK(OnDestroy), this);
  gtk_widget_realize(GTK_WIDGET(window_));

  cairo_region_t* empty = cairo_region_create();
  gtk_widget_input_shape_combine_region(GTK_WIDGET(window_), empty);
  cairo_region_destroy(empty);
}

void FloatingLyricWindow::UpdateWindowSize() {
  if (window_ == nullptr || area_ == nullptr) return;

  const double font_px = FontPx();
  PangoContext* context = gtk_widget_get_pango_context(area_);
  const std::string shown = DisplayText();
  int max_text_width = 0;

  auto measure = [&](const std::string& text) {
    if (text.empty()) return;
    PangoLayout* layout = CreateLayout(context, text, font_px, -1, false);
    int width = 0;
    int height = 0;
    pango_layout_get_pixel_size(layout, &width, &height);
    g_object_unref(layout);
    max_text_width = std::max(max_text_width, width);
  };
  measure(shown);
  if (double_line_) measure(next_);

  int monitor_width = 1280;
  GdkDisplay* display = gdk_display_get_default();
  if (display != nullptr) {
    GdkMonitor* monitor = gdk_display_get_primary_monitor(display);
    if (monitor == nullptr) monitor = gdk_display_get_monitor(display, 0);
    if (monitor != nullptr) {
      GdkRectangle geometry{};
      gdk_monitor_get_geometry(monitor, &geometry);
      if (geometry.width > 0) monitor_width = geometry.width;
    }
  }
  int max_width = ClampInt(monitor_width - 96, kMinWidth, kMaxWidth);
  int width = ClampInt(max_text_width + 2 * kPaddingX, kMinWidth, max_width);

  const int line_height = LineHeight(context, font_px);
  int line_count = shown.empty() ? 0 : 1;
  if (double_line_ && !next_.empty()) ++line_count;
  int height = 2 * kPaddingY + line_count * line_height;
  if (line_count > 1) height += kLineGap;
  height = std::max(height, 64);

  gtk_widget_set_size_request(area_, width, height);
  gtk_window_resize(window_, width, height);
}

void FloatingLyricWindow::UpdateAnimation() {
  const bool should_animate =
      window_ != nullptr && playing_ && !words_.empty();
  if (!should_animate) {
    if (animation_source_ != 0) {
      g_source_remove(animation_source_);
      animation_source_ = 0;
    }
    return;
  }
  if (animation_source_ == 0) {
    animation_source_ = g_timeout_add(33, OnAnimationTick, this);
  }
}

void FloatingLyricWindow::QueueDraw() {
  if (area_ != nullptr) gtk_widget_queue_draw(area_);
}

std::string FloatingLyricWindow::DisplayText() const {
  if (!lyric_.empty()) return lyric_;
  if (!placeholder_.empty()) return placeholder_;
  if (!has_lyric_update_) return title_;
  return "";
}

double FloatingLyricWindow::FontPx() const {
  return ClampDouble(font_size_ * display_scale_, 10.0, 160.0);
}

int FloatingLyricWindow::CurrentPositionMs() const {
  gint64 elapsed_us = 0;
  if (playing_ && position_tick_us_ > 0) {
    elapsed_us = g_get_monotonic_time() - position_tick_us_;
    if (elapsed_us < 0) elapsed_us = 0;
  }
  gint64 value = static_cast<gint64>(position_ms_) + elapsed_us / 1000;
  if (value < 0) return 0;
  if (value > std::numeric_limits<int>::max()) {
    return std::numeric_limits<int>::max();
  }
  return static_cast<int>(value);
}

double FloatingLyricWindow::RevealWidth(const std::string& shown,
                                        int position_ms, double font_px,
                                        double line_width) {
  if (words_.empty() || !WordsMatch(shown, words_)) return 0;

  PangoContext* context = gtk_widget_get_pango_context(area_);
  PangoLayout* natural = CreateLayout(context, shown, font_px, -1, false);
  size_t byte_offset = 0;
  double revealed = 0;
  for (const auto& word : words_) {
    const size_t word_start = byte_offset;
    byte_offset += word.text.size();
    if (position_ms <= word.start_ms) break;

    double fraction = 1.0;
    if (word.duration_ms > 0 &&
        position_ms < word.start_ms + word.duration_ms) {
      fraction = static_cast<double>(position_ms - word.start_ms) /
                 static_cast<double>(word.duration_ms);
      fraction = ClampDouble(fraction, 0.0, 1.0);
    }

    PangoRectangle start_rect{};
    PangoRectangle end_rect{};
    pango_layout_index_to_pos(natural, static_cast<int>(word_start),
                              &start_rect);
    pango_layout_index_to_pos(natural, static_cast<int>(byte_offset),
                              &end_rect);
    double start_x = static_cast<double>(start_rect.x) / PANGO_SCALE;
    double end_x = static_cast<double>(end_rect.x) / PANGO_SCALE;
    if (end_x < start_x) std::swap(start_x, end_x);
    revealed = start_x + (end_x - start_x) * fraction;
    if (fraction < 1.0) break;
  }
  g_object_unref(natural);
  return ClampDouble(revealed, 0.0, line_width);
}

void FloatingLyricWindow::Draw(cairo_t* cr, int width, int height) {
  cairo_save(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cr, 0, 0, 0, 0);
  cairo_paint(cr);
  cairo_restore(cr);
  if (width <= 0 || height <= 0) return;

  if (opacity_ > 0) {
    AddRoundedRect(cr, 6, 6, width - 12, height - 12, 18);
    cairo_set_source_rgba(cr, 0, 0, 0,
                          static_cast<double>(opacity_) / 100.0);
    cairo_fill(cr);
  }

  const std::string shown = DisplayText();
  if (shown.empty() && (!double_line_ || next_.empty())) return;

  PangoContext* context = gtk_widget_get_pango_context(area_);
  const double font_px = FontPx();
  const int line_height = LineHeight(context, font_px);
  const int inner_width = std::max(1, width - 2 * kPaddingX);

  const std::uint32_t start_argb =
      color_mode_ == 1 ? custom_start_ : gradient_start_;
  const std::uint32_t end_argb =
      color_mode_ == 1 ? custom_end_ : gradient_end_;
  const std::uint32_t unplayed_argb =
      color_mode_ == 1 ? custom_unplayed_ : unplayed_color_;
  const Rgba gradient_start = ColorFromArgb(start_argb);
  const Rgba gradient_end = ColorFromArgb(end_argb);
  const Rgba unplayed = ColorFromArgb(unplayed_argb);
  const Rgba white{1, 1, 1, 1};

  double y = kPaddingY;
  if (!shown.empty()) {
    PangoLayout* layout =
        CreateLayout(context, shown, font_px, inner_width, true, line_height);
    int text_width = 0;
    int text_height = 0;
    pango_layout_get_pixel_size(layout, &text_width, &text_height);
    const double x = (width - text_width) / 2.0;

    if (!words_.empty() && WordsMatch(shown, words_)) {
      DrawSolid(cr, layout, x, y, unplayed, true);
      const double reveal =
          RevealWidth(shown, CurrentPositionMs(), font_px, text_width);
      if (reveal > 0) {
        cairo_save(cr);
        cairo_rectangle(cr, x, y, reveal, line_height);
        cairo_clip(cr);
        DrawGradient(cr, layout, x, y, text_width, gradient_start,
                     gradient_end, false);
        cairo_restore(cr);
      }
    } else if (words_.empty()) {
      DrawGradient(cr, layout, x, y, text_width, gradient_start, gradient_end,
                   true);
    } else {
      DrawSolid(cr, layout, x, y, unplayed, true);
    }
    g_object_unref(layout);
    y += line_height + kLineGap;
  }

  if (double_line_ && !next_.empty()) {
    PangoLayout* next_layout =
        CreateLayout(context, next_, font_px, inner_width, true, line_height);
    int next_width = 0;
    int next_height = 0;
    pango_layout_get_pixel_size(next_layout, &next_width, &next_height);
    const double x = (width - next_width) / 2.0;
    DrawSolid(cr, next_layout, x, y, white, true);
    g_object_unref(next_layout);
  }
}

gboolean FloatingLyricWindow::OnDraw(GtkWidget* widget, cairo_t* cr,
                                     gpointer data) {
  auto* self = static_cast<FloatingLyricWindow*>(data);
  if (self == nullptr || self->window_ == nullptr) return FALSE;
  const int width = gtk_widget_get_allocated_width(widget);
  const int height = gtk_widget_get_allocated_height(widget);
  self->Draw(cr, width, height);
  return TRUE;
}

void FloatingLyricWindow::OnDestroy(GtkWidget* widget, gpointer data) {
  auto* self = static_cast<FloatingLyricWindow*>(data);
  if (self == nullptr) return;
  if (self->window_ != GTK_WINDOW(widget)) return;
  if (self->animation_source_ != 0) {
    g_source_remove(self->animation_source_);
    self->animation_source_ = 0;
  }
  self->window_ = nullptr;
  self->area_ = nullptr;
}

gboolean FloatingLyricWindow::OnAnimationTick(gpointer data) {
  auto* self = static_cast<FloatingLyricWindow*>(data);
  if (self == nullptr) return G_SOURCE_REMOVE;
  self->animation_source_ = 0;
  if (self->window_ == nullptr || !self->playing_ ||
      self->words_.empty()) {
    return G_SOURCE_REMOVE;
  }
  self->QueueDraw();
  self->animation_source_ = g_timeout_add(33, OnAnimationTick, self);
  return G_SOURCE_REMOVE;
}
