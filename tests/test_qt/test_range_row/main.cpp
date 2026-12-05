// The industrial range row, drawn and driven like a slider row.
//
// 1. Geometry. The row is a slider row's field: as tall as a slider row, with
//    the same corners, outline and surface, and nothing held free above it.
//    Built through the design, the label sits inside the field and the
//    buttons under it are the design's button height. Each end's mark is the
//    slider row's level mark, as wide, as tall and as strong, and the high
//    one stays that strong where it runs under the numbers.
//
// 2. Driving it. A press moves the nearer end and a drag carries it on; low
//    stays at or below high, an end dragged past the other one becomes the
//    other one. A double-click on a number opens it for typing without
//    leaving the first click's jump behind; elsewhere it resets to the
//    default. Every edit still raises value_changed and drag_ended.
//
// 3. Motion. Under the pointer a mark eases in with motion on and is there at
//    once with Glide::set_enabled(false).
//
// Run with QT_QPA_PLATFORM=offscreen.

#include <algorithm>
#include <any>
#include <cmath>
#include <iostream>
#include <string>

#include <QApplication>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

#include "meta.hpp"
#include "meta/presets/glm.hpp"

#include "meta_qt/designs/industrial/industrial.hpp"
#include "meta_qt/designs/industrial/param_slider.hpp"
#include "meta_qt/designs/industrial/slider_chrome.hpp"
#include "meta_qt/meta_widget.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/glide.hpp"
#include "meta_qt/widgets/range_bar.hpp"

using namespace meta::qt;

namespace
{

int failures = 0;

void check(bool ok, const std::string &message)
{
  if (!ok)
  {
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
  }
}

bool near(float a, float b, float tolerance = 1e-4f)
{
  return std::fabs(a - b) < tolerance;
}

void flush()
{
  for (int i = 0; i < 8; ++i)
  {
    QApplication::sendPostedEvents();
    QApplication::processEvents();
  }
}

void settle(int ms)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms)
    QApplication::processEvents(QEventLoop::AllEvents, 5);
}

void mouse(QWidget              *w,
           QEvent::Type          type,
           QPoint                pos,
           Qt::MouseButton       button,
           Qt::MouseButtons      buttons,
           Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
  QMouseEvent event(type,
                    QPointF(pos),
                    QPointF(w->mapToGlobal(pos)),
                    button,
                    buttons,
                    modifiers);
  QApplication::sendEvent(w, &event);
}

/// Press at `from`, drag to `to` and let go there.
void drag(QWidget *w, QPoint from, QPoint to)
{
  mouse(w, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
  mouse(w, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
  mouse(w, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
  flush();
}

/// The events of a double-click at `pos`, in the order Qt delivers them.
void double_click(QWidget *w, QPoint pos)
{
  mouse(w, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
  mouse(w, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
  mouse(w, QEvent::MouseButtonDblClick, pos, Qt::LeftButton, Qt::LeftButton);
  mouse(w, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
  flush();
}

void hover(QWidget *w, QPoint pos)
{
  QEnterEvent enter(QPointF(pos), QPointF(pos), QPointF(w->mapToGlobal(pos)));
  QApplication::sendEvent(w, &enter);
  mouse(w, QEvent::MouseMove, pos, Qt::NoButton, Qt::NoButton);
}

void leave(QWidget *w)
{
  QEvent event(QEvent::Leave);
  QApplication::sendEvent(w, &event);
}

/// Where a press lands for `value` in [0, 1] on a row of this width: the
/// slider row's mapping, so the press puts an end exactly there.
QPoint at(const Theme &theme, QWidget *w, float value)
{
  const auto g = industrial::SliderGeometry::compute(theme,
                                                     w->width(),
                                                     w->height(),
                                                     value);
  return QPoint(g.thumb.center().x(), w->height() / 2);
}

QImage picture(QWidget *w)
{
  QImage image(w->size(), QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::black);
  w->render(&image);
  return image;
}

/** @brief How much of the accent is laid over pixel (x, y): 0 none, 1 solid.
 *
 * Read against the same column at `clear_y`, a row of the field the level
 * mark does not reach, so the field and any tint under the mark cancel out.
 * Measured in the channel where the accent stands furthest from them.
 */
double accent_alpha(const QImage &image,
                    int           x,
                    int           y,
                    int           clear_y,
                    const QColor &accent)
{
  const QColor p = image.pixelColor(x, y);
  const QColor b = image.pixelColor(x, clear_y);
  const int    pc[] = {p.red(), p.green(), p.blue()};
  const int    bc[] = {b.red(), b.green(), b.blue()};
  const int    ac[] = {accent.red(), accent.green(), accent.blue()};

  int span = 0;
  int i = 0;
  for (int c = 0; c < 3; ++c)
    if (std::abs(ac[c] - bc[c]) > std::abs(span))
    {
      span = ac[c] - bc[c];
      i = c;
    }
  return span ? double(pc[i] - bc[i]) / double(span) : 0.0;
}

/// The value field is open for typing: it takes the pointer.
bool is_open(QLineEdit *editor)
{
  return !editor->testAttribute(Qt::WA_TransparentForMouseEvents);
}

/// Counts what a RangeBar announces.
struct Signals
{
  int changed = 0;
  int ended = 0;

  explicit Signals(RangeBar &bar)
  {
    QObject::connect(&bar,
                     &RangeBar::value_changed,
                     [this](glm::vec2) { ++changed; });
    QObject::connect(&bar,
                     &RangeBar::drag_ended,
                     [this](glm::vec2) { ++ended; });
  }
};

// --- 1. geometry

void check_geometry(const Theme &theme)
{
  RowContext ctx;
  ctx.theme = &theme;

  meta::Attribute<float> level("level", 0.f);
  level.metadata().add(meta::keys::constraints::min, 0.f);
  level.metadata().add(meta::keys::constraints::max, 1.f);
  industrial::ParamSlider slider(level, ctx);

  glm::vec2 value(0.f, 0.5f);
  RangeBar  bar(value, 0.f, 1.f, 2);
  bar.set_theme(theme);

  check(bar.height() == slider.height(),
        "the range row is as tall as a slider row");
  check(bar.height() == theme.metrics.row_height,
        "no room is held free above the field");

  // The same field: at the top right, clear of the value, the tint and the
  // marks, the two rows must be the same pixels, corner, outline and all.
  slider.resize(320, slider.height());
  bar.resize(320, bar.height());
  const QImage a = picture(&slider);
  const QImage b = picture(&bar);

  const auto g = industrial::SliderGeometry::compute(theme,
                                                     320,
                                                     bar.height(),
                                                     0.0);
  const int  corner = theme.metrics.slider_radius + 4;
  bool       same = true;
  for (int y = 0; y < g.rail.top() + int(theme.metrics.level_mark_inset); ++y)
    for (int x = 320 - corner; x < 320; ++x)
      same = same && a.pixel(x, y) == b.pixel(x, y);
  check(same, "the field's corner and outline are a slider row's");

  // ... and its bottom left, past the tint's reach on both
  same = true;
  for (int y = g.rail.bottom() - 2; y < bar.height(); ++y)
    for (int x = 320 - corner; x < 320; ++x)
      same = same && a.pixel(x, y) == b.pixel(x, y);
  check(same, "the field's lower corner is a slider row's");

  // A histogram goes inside the field.
  bar.set_histogram({0.25f, 0.75f}, {1.f, 2.f});
  check(bar.height() == theme.metrics.row_height,
        "a histogram does not make the row taller");
}

/** @brief Each end of the range row is the slider row's level mark.
 *
 * A slider row with its level at v and a range row with an end at v put the
 * mark in the same place, so around it the accent laid over the field must be
 * the same, pixel for pixel: the same width, height, color and strength.
 */
void check_marks(const Theme &theme)
{
  const Metrics &m = theme.metrics;
  const int      width = 360;
  const QColor   accent = theme.group_accent("");

  meta::Attribute<float> level("level", 0.f);
  level.metadata().add(meta::keys::constraints::min, 0.f);
  level.metadata().add(meta::keys::constraints::max, 1.f);
  RowContext ctx;
  ctx.theme = &theme;

  glm::vec2 value(0.35f, 0.55f);
  RangeBar  bar(value, 0.f, 1.f, 2);
  bar.set_theme(theme);
  bar.set_label("Remap");
  bar.resize(width, bar.height());

  const auto  g = industrial::SliderGeometry::compute(theme,
                                                     width,
                                                     bar.height(),
                                                     0.0);
  const int   clear_y = g.rail.top() + 2; // inside the field, above the mark
  const qreal mark_top = g.rail.top() + m.level_mark_inset;
  const qreal mark_bottom = g.rail.bottom() + 1 - m.level_mark_inset;
  const int   reach = int(std::ceil(m.level_mark_width_drag)) + 2;

  /// The column the mark for `norm` is centered on.
  auto column = [&](float norm)
  {
    return industrial::SliderGeometry::compute(theme, width, bar.height(), norm)
        .thumb.center()
        .x();
  };

  /// The strongest accent in row y around the mark at `cx`.
  auto peak = [&](const QImage &image, int cx, int y)
  {
    double a = 0.0;
    for (int x = cx - reach; x <= cx + reach; ++x)
      a = std::max(a, accent_alpha(image, x, y, clear_y, accent));
    return a;
  };

  const QImage range = picture(&bar);
  double       slider_alpha = 0.0;
  for (const float v : {value.x, value.y})
  {
    level.set_value(v);
    industrial::ParamSlider slider(level, ctx);
    slider.resize(width, slider.height());
    const QImage one = picture(&slider);

    const int cx = column(v);
    bool      same = true;
    double    worst = 0.0;
    for (int y = g.rail.top() + 1; y < g.rail.bottom(); ++y)
      for (int x = cx - reach; x <= cx + reach; ++x)
      {
        const double d = std::abs(accent_alpha(one, x, y, clear_y, accent) -
                                  accent_alpha(range, x, y, clear_y, accent));
        worst = std::max(worst, d);
        same = same && d < 0.03;
      }
    const char *end = v == value.x ? "low" : "high";
    if (!same)
      std::cerr << "  " << end << " mark differs by " << worst << " alpha\n";
    check(same,
          std::string("the ") + end +
              " mark is the slider's: width, height, color and strength");

    slider_alpha = peak(one, cx, int(0.5 * (mark_top + mark_bottom)));
  }
  check(std::abs(slider_alpha - theme.level_mark_alpha) < 0.03,
        "the slider's mark is measured at its resting strength");

  // Under the numbers. The value field is drawn over the row, so where a
  // digit covers the mark it hides it, as a slider's value hides its mark;
  // in the rows of the value area clear of the digits the mark is as strong
  // as anywhere else.
  bar.set_value({0.2f, 0.9f});
  const QImage over = picture(&bar);
  const auto  *editor = bar.findChild<QLineEdit *>();
  check(editor != nullptr, "the range row has a value field");
  if (!editor) return;

  const QRect zone = industrial::value_zone(theme,
                                            g,
                                            editor->font(),
                                            editor->text());
  const int   cx = column(0.9f);
  check(zone.left() < cx - reach && cx + reach < zone.right(),
        "the high mark is inside the value");

  int    rows = 0;
  double weakest = 1.0;
  for (int y = int(std::ceil(mark_top)) + 1; y < int(mark_bottom) - 1; ++y)
  {
    // a row the digits do not reach: off the mark, the value area is the
    // field and the tint alone
    bool clear = true;
    for (int x = zone.left(); x <= zone.right() && clear; ++x)
      if (std::abs(x - cx) > reach)
        clear = over.pixel(x, y) == over.pixel(x, clear_y);
    if (!clear) continue;

    ++rows;
    weakest = std::min(weakest, peak(over, cx, y));
  }
  check(rows > 0, "some rows of the value area are clear of the digits");
  if (rows > 0 && std::abs(weakest - slider_alpha) >= 0.03)
    std::cerr << "  over the value the mark is at " << weakest << " alpha, the "
              << "slider's at " << slider_alpha << '\n';
  check(rows > 0 && std::abs(weakest - slider_alpha) < 0.03,
        "over the value the high mark is as strong as the slider's");
}

void check_design(const Theme &theme)
{
  meta::AttributeContainer attr_container;
  auto                    &attr = meta::presets::range(attr_container,
                                    "remap",
                                    "Remap",
                                                       {0.2f, 0.8f},
                                    0.f,
                                    1.f,
                                    true);

  RowContext ctx;
  ctx.theme = &theme;
  ctx.default_value = [](const std::string &key) -> std::any
  {
    if (key == "remap") return glm::vec2(0.f, 1.f);
    return {};
  };

  industrial::register_design();
  MetaWidget *row = DesignRegistry::instance().render(&attr,
                                                      industrial::kDesignName,
                                                      ctx,
                                                      nullptr);
  check(row != nullptr, "the design renders a range row");
  if (!row) return;

  row->resize(360, row->sizeHint().height());
  row->show();
  flush();

  auto *bar = row->findChild<RangeBar *>();
  check(bar != nullptr, "the row has a range bar");
  if (!bar) return;

  check(bar->height() == theme.metrics.row_height,
        "through the design the bar is a slider row's height");

  for (auto *label : row->findChildren<QLabel *>())
    if (label->text() == "Remap")
      check(!label->isVisible(), "the label is inside the field, not above");

  for (auto *button : row->findChildren<QPushButton *>())
    check(button->height() == theme.metrics.button_height,
          "the buttons are the design's button height");

  int edits = 0;
  int ended = 0;
  QObject::connect(row, &MetaWidget::value_changed, [&]() { ++edits; });
  QObject::connect(row, &MetaWidget::edit_ended, [&]() { ++ended; });

  drag(bar, at(theme, bar, 0.3f), at(theme, bar, 0.4f));
  check(near(attr.value().x, 0.4f, 0.01f) && near(attr.value().y, 0.8f),
        "a drag reaches the attribute");
  check(edits > 0 && ended == 1, "the row announces the drag as one edit");

  // the default comes from the host
  double_click(bar, QPoint(bar->width() / 2, bar->height() / 2));
  check(near(attr.value().x, 0.f) && near(attr.value().y, 1.f),
        "a double-click resets to the host's default");

  delete row;
}

// --- 2. driving it

void check_driving(const Theme &theme)
{
  glm::vec2 value(0.2f, 0.8f);
  RangeBar  bar(value, 0.f, 1.f, 2);
  bar.set_theme(theme);
  bar.set_label("Remap");
  bar.set_default_value({0.1f, 0.9f});
  bar.resize(360, bar.height());
  bar.show();
  flush();

  Signals count(bar);

  // A press near low moves low, and a drag carries it on.
  drag(&bar, at(theme, &bar, 0.3f), at(theme, &bar, 0.4f));
  check(near(value.x, 0.4f, 0.01f), "a drag near low moves low");
  check(near(value.y, 0.8f), "the other end holds");
  check(count.changed >= 2 && count.ended == 1,
        "a drag raises value_changed as it goes and drag_ended once");

  // A press near high moves high, straight to the press.
  drag(&bar, at(theme, &bar, 0.7f), at(theme, &bar, 0.7f));
  check(near(value.y, 0.7f, 0.01f) && near(value.x, 0.4f, 0.01f),
        "a press near high moves high there");

  // Dragged past the other end, low becomes high: low <= high holds.
  drag(&bar, at(theme, &bar, 0.4f), at(theme, &bar, 0.9f));
  check(value.x <= value.y, "low stays at or below high");
  check(near(value.x, 0.7f, 0.01f) && near(value.y, 0.9f, 0.01f),
        "an end dragged past the other becomes the other");

  // and back
  drag(&bar, at(theme, &bar, 0.9f), at(theme, &bar, 0.1f));
  check(value.x <= value.y && near(value.x, 0.1f, 0.01f) &&
            near(value.y, 0.7f, 0.01f),
        "dragged back past it, high becomes low");

  // Ctrl holds the end and drags ten times finer.
  {
    const glm::vec2 before = value;
    const QPoint    from = at(theme, &bar, 0.7f);
    const QPoint    to = from + QPoint(40, 0);
    mouse(&bar,
          QEvent::MouseButtonPress,
          from,
          Qt::LeftButton,
          Qt::LeftButton,
          Qt::ControlModifier);
    mouse(&bar,
          QEvent::MouseMove,
          to,
          Qt::NoButton,
          Qt::LeftButton,
          Qt::ControlModifier);
    mouse(&bar,
          QEvent::MouseButtonRelease,
          to,
          Qt::LeftButton,
          Qt::NoButton,
          Qt::ControlModifier);
    flush();
    const auto  g = industrial::SliderGeometry::compute(theme,
                                                       bar.width(),
                                                       bar.height(),
                                                       0.0);
    const float travel = float(g.rail.width() - g.thumb.width());
    check(near(value.y - before.y,
               40.f / travel / RangeBar::PPU_MULT_FINE,
               1e-3f),
          "Ctrl drags ten times finer");
    check(near(value.x, before.x), "a fine drag moves one end only");
  }

  // Double-click away from the value: the default.
  bar.set_value({0.3f, 0.6f});
  count.changed = count.ended = 0;
  double_click(&bar, at(theme, &bar, 0.45f));
  check(near(value.x, 0.1f) && near(value.y, 0.9f),
        "a double-click off the value resets to the default");
  check(count.changed > 0 && count.ended > 0,
        "the reset raises value_changed and drag_ended");

  // Double-click on the high number: the field opens over it, and the first
  // click's jump is put back.
  bar.set_value({0.3f, 0.6f});
  {
    QLineEdit    *editor = bar.findChild<QLineEdit *>();
    const QString both = QString("0.30 ") + QChar(0x2013) + " 0.60";
    check(editor != nullptr && editor->text() == both,
          "at rest the value field shows both numbers");
    check(editor && !is_open(editor),
          "at rest the value field lets the pointer through");

    const auto   g = industrial::SliderGeometry::compute(theme,
                                                       bar.width(),
                                                       bar.height(),
                                                       0.0);
    const QPoint high_number(g.field.right() - 1 -
                                 theme.metrics.value_field_padding - 4,
                             bar.height() / 2);
    double_click(&bar, high_number);

    check(near(value.x, 0.3f) && near(value.y, 0.6f),
          "the double-click on a number leaves the value where it was");
    check(editor && is_open(editor), "the field opens on the number");
    if (editor)
    {
      check(editor->text() == "0.60", "the field holds the high number");
      editor->setText("0.65");
      Q_EMIT editor->editingFinished();
      flush();
      check(near(value.y, 0.65f) && near(value.x, 0.3f),
            "a typed number sets that end");
      check(!is_open(editor), "the field closes after typing");
      check(editor->text() == QString("0.30 ") + QChar(0x2013) + " 0.65",
            "and shows both numbers again");
    }
  }

  // The low number, found where the text puts it.
  {
    bar.set_value({0.3f, 0.6f});
    const auto         g = industrial::SliderGeometry::compute(theme,
                                                       bar.width(),
                                                       bar.height(),
                                                       0.0);
    const QString      text = QString("0.30 ") + QChar(0x2013) + " 0.60";
    const QFontMetrics fm(industrial::fitted_field_font(
        text,
        g.field.right() - g.label.left() - theme.metrics.label_min_width));
    const int right = g.field.right() - 1 - theme.metrics.value_field_padding;
    const QPoint low_number(right - fm.horizontalAdvance(text) +
                                fm.horizontalAdvance("0") + 1,
                            bar.height() / 2);
    double_click(&bar, low_number);
    QLineEdit *editor = bar.findChild<QLineEdit *>();
    check(editor && is_open(editor) && editor->text() == "0.30",
          "a double-click on the low number opens it");
    if (editor)
    {
      editor->setText("0.9");
      Q_EMIT editor->editingFinished();
      flush();
      check(near(value.x, 0.6f) && near(value.y, 0.6f),
            "a typed low past high stops at high");
    }
  }

  // Disabled, the row neither moves nor announces anything.
  bar.set_value({0.3f, 0.6f});
  count.changed = count.ended = 0;
  bar.setEnabled(false);
  drag(&bar, at(theme, &bar, 0.3f), at(theme, &bar, 0.5f));
  check(near(value.x, 0.3f) && count.changed == 0,
        "a switched-off row does not move");
  bar.setEnabled(true);
}

// --- 3. motion

void check_motion(const Theme &theme, bool motion)
{
  Glide::set_enabled(motion);
  const Metrics &m = theme.metrics;
  const char    *tag = motion ? "motion on: " : "motion off: ";

  glm::vec2 value(0.2f, 0.8f);
  RangeBar  bar(value, 0.f, 1.f, 2);
  bar.set_theme(theme);
  bar.set_label("Remap");
  bar.resize(360, bar.height());
  bar.show();
  flush();

  // A window shown under the pointer is entered at once; start from rest.
  leave(&bar);
  settle(m.slider_hover_out_ms + 100);

  const QImage rest = picture(&bar);
  hover(&bar, at(theme, &bar, 0.8f));
  QApplication::processEvents();
  const QImage first = picture(&bar);
  settle(m.slider_hover_in_ms + 100);
  const QImage settled = picture(&bar);

  check(settled != rest, std::string(tag) + "a hovered mark lights");
  if (motion)
    check(first != settled, std::string(tag) + "the mark eases in");
  else
    check(first == settled, std::string(tag) + "the mark is lit at once");

  // a press lights it further, and lands at once without motion
  mouse(&bar,
        QEvent::MouseButtonPress,
        at(theme, &bar, 0.8f),
        Qt::LeftButton,
        Qt::LeftButton);
  QApplication::processEvents();
  const QImage pressed = picture(&bar);
  settle(m.slider_drag_in_ms + 100);
  if (!motion)
    check(pressed == picture(&bar),
          std::string(tag) + "a dragged mark is there at once");
  mouse(&bar,
        QEvent::MouseButtonRelease,
        at(theme, &bar, 0.8f),
        Qt::LeftButton,
        Qt::NoButton);
  bar.set_value({0.2f, 0.8f}); // the press may have moved it by a hair

  leave(&bar);
  QApplication::processEvents();
  if (!motion)
    check(picture(&bar) == rest, std::string(tag) + "it goes out at once");
  settle(m.slider_hover_out_ms + m.slider_drag_out_ms + 100);
  check(picture(&bar) == rest, std::string(tag) + "and back to rest");
}

} // namespace

int main(int argc, char **argv)
{
  QApplication app(argc, argv);

  ThemeRegistry::instance().update_palette_theme(app.palette());
  const Theme &theme = ThemeRegistry::instance().get(
      ThemeRegistry::kPaletteTheme);

  check_geometry(theme);
  check_marks(theme);
  check_design(theme);
  check_driving(theme);
  check_motion(theme, true);
  check_motion(theme, false);
  Glide::set_enabled(true);

  if (failures)
  {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }

  std::cout << "test_range_row: all checks passed\n";
  return 0;
}
