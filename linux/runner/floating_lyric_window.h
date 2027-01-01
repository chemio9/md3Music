#ifndef RUNNER_FLOATING_LYRIC_WINDOW_H_
#define RUNNER_FLOATING_LYRIC_WINDOW_H_

#include <gtk/gtk.h>

#include <cstdint>
#include <string>
#include <vector>

struct FloatingLyricWord {
  std::string text;
  int start_ms = 0;
  int duration_ms = 0;
};

class FloatingLyricWindow {
 public:
  FloatingLyricWindow() = default;
  ~FloatingLyricWindow();
  FloatingLyricWindow(const FloatingLyricWindow&) = delete;
  FloatingLyricWindow& operator=(const FloatingLyricWindow&) = delete;

  bool Start(const std::string& lyric, const std::string& title);
  void Stop();
  void UpdateLyric(const std::string& lyric, const std::string& next,
                   const std::string& placeholder,
                   const std::vector<FloatingLyricWord>& words,
                   int position_ms);
  void UpdateTitle(const std::string& title);
  void UpdateProgress(int position_ms);
  void UpdatePlaying(bool playing);
  void SetConfig(double font_size, double display_scale, bool double_line,
                 int opacity, bool locked, std::uint32_t gradient_start,
                 std::uint32_t gradient_end, std::uint32_t unplayed_color,
                 int color_mode, std::uint32_t custom_start,
                 std::uint32_t custom_end, std::uint32_t custom_unplayed,
                 bool allow_horizontal_move);

  bool IsRunning() const { return window_ != nullptr; }

 private:
  static gboolean OnDraw(GtkWidget* widget, cairo_t* cr, gpointer data);
  static void OnDestroy(GtkWidget* widget, gpointer data);
  static gboolean OnAnimationTick(gpointer data);

  void EnsureWindow();
  void UpdateWindowSize();
  void UpdateAnimation();
  void QueueDraw();
  std::string DisplayText() const;
  double FontPx() const;
  int CurrentPositionMs() const;
  double RevealWidth(const std::string& shown, int position_ms,
                     double font_px, double line_width);
  void Draw(cairo_t* cr, int width, int height);

  GtkWindow* window_ = nullptr;
  GtkWidget* area_ = nullptr;
  guint animation_source_ = 0;

  std::string lyric_;
  std::string next_;
  std::string placeholder_;
  std::string title_;
  std::vector<FloatingLyricWord> words_;
  int position_ms_ = 0;
  gint64 position_tick_us_ = 0;
  bool playing_ = false;
  bool has_lyric_update_ = false;

  double font_size_ = 40.0;
  double display_scale_ = 1.0;
  bool double_line_ = true;
  int opacity_ = 50;
  bool locked_ = false;
  bool allow_horizontal_move_ = true;
  std::uint32_t gradient_start_ = 0xFF00E5FF;
  std::uint32_t gradient_end_ = 0xFFFF00FF;
  std::uint32_t unplayed_color_ = 0xFFFFFFFF;
  int color_mode_ = 0;
  std::uint32_t custom_start_ = 0xFF00E5FF;
  std::uint32_t custom_end_ = 0xFFFF00FF;
  std::uint32_t custom_unplayed_ = 0xFFFFFFFF;
};

#endif
