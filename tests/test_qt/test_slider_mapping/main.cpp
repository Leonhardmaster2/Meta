// Regression tests for industrial slider behaviours.
//
// 1. log_scale (Meta issue #55). The mapping used to be discarded whenever the
//    minimum sat at or below the log floor, which includes the very common
//    minimum of zero, so a log attribute drew and dragged as a linear one and
//    nothing said why.
//
// 2. ui.drag_max. The rail may deliberately stop short of what the parameter
//    accepts: dragging is held to the rail, typing goes to the real maximum.
//    This used to key off a maximum of exactly 64, which caught unrelated
//    parameters whose 64 is a hard cap rather than a comfortable rail end.
//
// 3. The value over the rail. A press on the value text used to land in the
//    value field, so the rail could not be grabbed there. A press and drag
//    over it now moves the value like anywhere else on the rail; only a
//    double-click on it opens the field, without leaving the first click's
//    jump behind. A double-click elsewhere still resets.

#include <any>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

#include <QApplication>
#include <QLineEdit>
#include <QMouseEvent>

#include "meta/core/attribute_container.hpp"
#include "meta/metadata/keys.hpp"

#include "meta_qt/designs/industrial/int_slider.hpp"
#include "meta_qt/designs/industrial/param_slider.hpp"

using namespace meta::qt;

namespace
{

int failures = 0;

void check(bool ok, const char *message)
{
  if (!ok)
  {
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
  }
}

void flush()
{
  for (int i = 0; i < 8; ++i)
  {
    QApplication::sendPostedEvents();
    QApplication::processEvents();
  }
}

/// The value field a slider owns, so a typed commit can be exercised.
QLineEdit *field_of(QWidget *slider)
{
  return slider->findChild<QLineEdit *>();
}

/// Press, drag and release at `x`, which is how a rail is actually driven.
void click_rail(QWidget *slider, int x)
{
  const QPoint pos(x, slider->height() / 2);

  for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease})
  {
    QMouseEvent event(type,
                      QPointF(pos),
                      QPointF(slider->mapToGlobal(pos)),
                      Qt::LeftButton,
                      Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(slider, &event);
  }

  flush();
}

/** @brief Send a mouse event where a user's would go.
 *
 * To the child under the pointer if it takes the pointer, else the slider, so
 * a value field that swallows presses shows up here exactly as it would on
 * screen. The receiver of the press keeps the rest of the gesture, as Qt's
 * implicit grab does.
 */
class Pointer
{
public:
  Pointer(QWidget *slider, QPoint pos) : slider_(slider)
  {
    target_ = slider->childAt(pos);
    if (!target_) target_ = slider;
  }

  void send(QEvent::Type     type,
            QPoint           pos,
            Qt::MouseButton  button,
            Qt::MouseButtons buttons)
  {
    const QPoint local = target_->mapFrom(slider_, pos);
    QMouseEvent  event(type,
                      QPointF(local),
                      QPointF(target_->mapToGlobal(local)),
                      button,
                      buttons,
                      Qt::NoModifier);
    QApplication::sendEvent(target_, &event);
  }

private:
  QWidget *slider_ = nullptr;
  QWidget *target_ = nullptr;
};

/// Press at `from`, drag to `to` and let go there.
void drag(QWidget *slider, QPoint from, QPoint to)
{
  Pointer pointer(slider, from);
  pointer.send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
  pointer.send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
  pointer.send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
  flush();
}

/// The events of a double-click at `pos`, in the order Qt delivers them.
void double_click(QWidget *slider, QPoint pos)
{
  Pointer pointer(slider, pos);
  pointer.send(QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
  pointer.send(QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
  pointer.send(QEvent::MouseButtonDblClick,
               pos,
               Qt::LeftButton,
               Qt::LeftButton);
  pointer.send(QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
  flush();
}

/// Where the value's digits sit in `slider` right now.
QPoint value_point(const Theme &theme, QWidget *slider, qreal norm)
{
  const auto geometry = industrial::SliderGeometry::compute(theme,
                                                            slider->width(),
                                                            slider->height(),
                                                            norm);
  QLineEdit *field = field_of(slider);
  if (!field) return geometry.field.center();

  return industrial::value_zone(theme, geometry, field->font(), field->text())
      .center();
}

/** @brief Drive the value over the rail on a float or int slider.
 *
 * `at_rest` is a value well left of the value text, `fallback` the default a
 * double-click off the value resets to. Both sliders must answer the same way,
 * because they share the chrome.
 */
template <typename Slider, typename T>
void check_value_over_rail(const Theme &theme,
                           Slider      &slider,
                           T            at_rest,
                           T            fallback,
                           T            span,
                           const char  *name)
{
  const auto tag = [name](const char *what)
  { return std::string(name) + ": " + what; };

  slider.resize(400, 36);
  slider.show();
  slider.activateWindow();
  flush();

  QLineEdit *field = field_of(&slider);
  check(field != nullptr, tag("has a value field").c_str());
  if (!field) return;

  // A window being activated hands its focus to the first child that takes
  // it, which here is the field. In a panel the row is at rest.
  slider.setFocus(Qt::OtherFocusReason);
  flush();
  check(field->testAttribute(Qt::WA_TransparentForMouseEvents),
        tag("at rest the field lets the pointer through").c_str());

  const auto   geometry = industrial::SliderGeometry::compute(theme,
                                                            slider.width(),
                                                            slider.height(),
                                                            0.5);
  const QPoint middle(geometry.rail.center().x(), slider.height() / 2);

  // --- press and drag over the value moves the value
  slider.set(at_rest);
  flush();
  drag(&slider, value_point(theme, &slider, 0.5), middle);
  std::cout << name << " dragged from the value to the middle: " << slider.get()
            << '\n';
  check(std::abs(double(slider.get()) - double(span) / 2.0) <
            double(span) * 0.02,
        tag("a drag that starts on the value moves the value").c_str());
  check(QApplication::focusWidget() != field,
        tag("a press on the value does not open the field").c_str());

  // --- double-click on the value types, and leaves the value alone
  slider.set(at_rest);
  flush();
  double_click(&slider, value_point(theme, &slider, 0.5));
  check(slider.get() == at_rest,
        tag("a double-click on the value leaves the value unchanged").c_str());
  check(QApplication::focusWidget() == field,
        tag("a double-click on the value opens the field").c_str());
  check(!field->testAttribute(Qt::WA_TransparentForMouseEvents),
        tag("the open field takes the pointer").c_str());

  // closing the field hands the value back to the rail
  slider.setFocus(Qt::OtherFocusReason);
  flush();
  check(slider.get() == at_rest,
        tag("closing the untouched field keeps the value").c_str());
  check(field->testAttribute(Qt::WA_TransparentForMouseEvents),
        tag("the closed field lets the pointer through again").c_str());

  drag(&slider, value_point(theme, &slider, 0.5), middle);
  check(std::abs(double(slider.get()) - double(span) / 2.0) <
            double(span) * 0.02,
        tag("after typing, a drag on the value moves it again").c_str());

  // --- double-click elsewhere on the row resets
  const QPoint quarter(geometry.rail.left() + geometry.rail.width() / 4,
                       slider.height() / 2);
  double_click(&slider, quarter);
  check(slider.get() == fallback,
        tag("a double-click off the value resets it").c_str());
  check(QApplication::focusWidget() != field,
        tag("a double-click off the value does not open the field").c_str());

  slider.hide();
}

meta::Attribute<float> *make_attr(meta::AttributeContainer &container,
                                  const std::string        &name,
                                  float                     value,
                                  float                     min,
                                  float                     max)
{
  auto *attr = container.add(name, value);
  auto &m = attr->metadata();
  m.add(meta::keys::ui::widget_type, std::string("SliderFloat"));
  m.add(meta::keys::ui::label, std::string(name));
  m.add(meta::keys::constraints::min, min);
  m.add(meta::keys::constraints::max, max);
  return attr;
}

} // namespace

int main(int argc, char **argv)
{
  QApplication app(argc, argv);

  const Theme theme;
  RowContext  ctx;
  ctx.theme = &theme;

  meta::AttributeContainer container;

  // --- an absent drag maximum must not cap a signed range at zero ---------
  // FloodingFromBoundaries.elevation and HydraulicBlur.vmax both use -1..2.
  for (const auto &[min, max] : {std::pair{-1.f, 2.f},
                                 std::pair{-1.f, 1.f},
                                 std::pair{-2.f, -1.f},
                                 std::pair{0.f, 2.f}})
  {
    const auto name = "range_" + std::to_string(min) + "_" +
                      std::to_string(max);
    auto *attr = make_attr(container, name, (min + max) / 2.f, min, max);
    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    const auto geometry = industrial::SliderGeometry::compute(theme,
                                                              slider.width(),
                                                              slider.height(),
                                                              0.5);
    click_rail(&slider, geometry.rail.left());
    check(std::abs(slider.get() - min) < 1e-6f,
          "without drag_max the left rail endpoint reaches the minimum");

    click_rail(&slider, geometry.rail.right());
    std::cout << "range [" << min << ", " << max
              << "] right endpoint=" << slider.get() << '\n';
    check(std::abs(slider.get() - max) < 1e-6f,
          "without drag_max the right rail endpoint reaches the maximum");

    click_rail(&slider, geometry.rail.center().x());
    check(std::abs(slider.get() - (min + max) / 2.f) < (max - min) * 0.02f,
          "without drag_max the middle of the rail reaches the range midpoint");
  }

  // Zero remains a valid cap when explicitly declared on a signed range.
  {
    auto *attr = make_attr(container, "zero_drag_max", 0.2f, -1.f, 2.f);
    attr->metadata().add(meta::keys::ui::drag_max, 0.f);
    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    const auto geometry = industrial::SliderGeometry::compute(theme,
                                                              slider.width(),
                                                              slider.height(),
                                                              0.5);
    click_rail(&slider, geometry.rail.right());
    check(std::abs(slider.get()) < 1e-6f,
          "an explicit zero drag_max caps the rail at zero");

    QLineEdit *field = field_of(&slider);
    check(field != nullptr, "the signed slider has a value field");
    if (field)
    {
      field->setText("0.5");
      Q_EMIT field->editingFinished();
      flush();
      check(std::abs(slider.get() - 0.5f) < 1e-6f,
            "typing can exceed an explicit zero drag_max");
    }
  }

  // The integer slider uses the same optional drag maximum.
  for (bool capped : {false, true})
  {
    auto *attr = container.add(capped ? "int_capped" : "int_signed", 1);
    attr->metadata().add(meta::keys::constraints::min, -10);
    attr->metadata().add(meta::keys::constraints::max, 20);
    if (capped) attr->metadata().add(meta::keys::ui::drag_max, 0);

    industrial::IntSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    const auto geometry = industrial::SliderGeometry::compute(theme,
                                                              slider.width(),
                                                              slider.height(),
                                                              0.5);
    click_rail(&slider, geometry.rail.left());
    check(slider.get() == -10, "a signed integer rail reaches its minimum");
    click_rail(&slider, geometry.rail.right());
    check(slider.get() == (capped ? 0 : 20),
          "a signed integer rail is capped at zero only when declared");
  }

  // --- a log rail must not behave like a linear one, even from zero --------
  //
  // Driven by clicking rather than by inspecting the mapping, because the
  // mapping is private and clicking is what a user does. Both rails span
  // 0..100 at the same width, so the same press lands at the same fraction of
  // each, and a log rail must return a far smaller value there.
  {
    auto *linear = make_attr(container, "linear", 1.f, 0.f, 100.f);
    auto *logged = make_attr(container, "logged", 1.f, 0.f, 100.f);
    logged->metadata().add(meta::keys::ui::log_scale, true);

    industrial::ParamSlider linear_slider(*linear, ctx);
    industrial::ParamSlider log_slider(*logged, ctx);
    linear_slider.resize(400, 36);
    log_slider.resize(400, 36);
    flush();

    const int x = 240; // somewhere along the rail, the same on both

    click_rail(&linear_slider, x);
    click_rail(&log_slider, x);

    const float linear_value = linear_slider.get();
    const float log_value = log_slider.get();

    std::cout << "same press: linear=" << linear_value << " log=" << log_value
              << '\n';

    check(linear_value > 0.f, "the linear rail responded to a press");
    check(log_value < linear_value,
          "a log rail returns a smaller value than a linear one at the same "
          "point, i.e. log_scale is actually applied");
  }

  // --- log scale is declined only when the range has no span --------------
  {
    auto *attr = make_attr(container,
                           "log_unbounded",
                           1.f,
                           0.f,
                           std::numeric_limits<float>::max());
    attr->metadata().add(meta::keys::ui::log_scale, true);

    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    slider.set(42.f);
    check(std::abs(slider.get() - 42.f) < 1e-3f,
          "an unbounded log slider still holds the value it was given");
  }

  // --- ui.drag_max: the rail stops short, typing does not ------------------
  {
    auto *attr = make_attr(container, "soft_max", 2.f, 0.f, 512.f);
    attr->metadata().add(meta::keys::ui::drag_max, 64.f);

    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    QLineEdit *field = field_of(&slider);
    check(field != nullptr, "the soft max slider has a value field");

    if (field)
    {
      field->setText("512");
      Q_EMIT field->editingFinished();
      flush();

      check(slider.get() > 64.f,
            "a typed value above the rail maximum is accepted");
      check(std::abs(slider.get() - 512.f) < 1e-2f,
            "a typed value is held to the real maximum, not to the rail");
    }

    // Dragging is still held to the rail, which is the whole point of the key.
    // Pressed near the right hand end of the rail rather than past the widget,
    // because a press outside the rail is correctly ignored and would prove
    // nothing.
    click_rail(&slider, slider.width() - 100);
    check(slider.get() <= 64.f + 1e-3f,
          "dragging stops at the rail maximum even though typing did not");
  }

  // --- no ui.drag_max: the real maximum is the rail maximum ---------------
  //
  // The case the old max == 64 rule broke. Islands is 1..64 and that 64 is a
  // hard cap, so a typed 999 must come back clamped.
  {
    auto *attr = make_attr(container, "islands", 5.f, 1.f, 64.f);

    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    QLineEdit *field = field_of(&slider);
    if (field)
    {
      field->setText("999");
      Q_EMIT field->editingFinished();
      flush();

      check(slider.get() <= 64.f,
            "a hard maximum of 64 still clamps a typed value");
    }
  }

  // --- the readout honours the declared presentation type -----------------
  //
  // HydraulicParticle declares its rates as "{:.2e}" over [1e-6, 1e-1].
  // Rendered fixed, 1e-3 comes out as 0.00100000 and overruns the value field;
  // Otto saw it clipped to a run of zeroes with no decimal point in sight.
  {
    auto *attr = make_attr(container, "drag_rate", 1e-3f, 1e-6f, 1e-1f);
    attr->metadata().add(meta::keys::ui::format, std::string("{:.2e}"));
    attr->metadata().add(meta::keys::ui::log_scale, true);

    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    QLineEdit *field = field_of(&slider);
    check(field != nullptr, "the rate slider has a value field");

    if (field)
    {
      std::cout << "scientific readout: " << field->text().toStdString()
                << '\n';
      check(field->text().contains('e') || field->text().contains('E'),
            "a {:.2e} attribute renders with an exponent");
      check(field->text().size() <= 10,
            "the scientific readout is short enough for the value field");
    }
  }

  // --- a fixed spec honours the format without blowing up precision ---
  {
    auto *attr = make_attr(container, "fixed_small", 0.001f, 0.f, 1.f);
    attr->metadata().add(meta::keys::ui::format, std::string("{:.2f}"));

    industrial::ParamSlider slider(*attr, ctx);
    slider.resize(400, 36);
    flush();

    QLineEdit *field = field_of(&slider);
    if (field)
    {
      std::cout << "fixed readout: " << field->text().toStdString() << '\n';
      check(field->text() == "0.00",
            "a small value under a {:.2f} spec formats strictly as 0.00");
    }
  }

  // --- the value over the rail: drag through it, double-click to type -----
  {
    RowContext reset_ctx = ctx;
    reset_ctx.default_value = [](const std::string &key) -> std::any
    {
      if (key == "over_value_float") return 0.75f;
      if (key == "over_value_int") return 75;
      return {};
    };

    auto *float_attr = make_attr(container,
                                 "over_value_float",
                                 0.25f,
                                 0.f,
                                 1.f);

    industrial::ParamSlider float_slider(*float_attr, reset_ctx);
    check_value_over_rail(theme, float_slider, 0.25f, 0.75f, 1.f, "float");

    auto *int_attr = container.add("over_value_int", 25);
    int_attr->metadata().add(meta::keys::constraints::min, 0);
    int_attr->metadata().add(meta::keys::constraints::max, 100);
    industrial::IntSlider int_slider(*int_attr, reset_ctx);
    check_value_over_rail(theme, int_slider, 25, 75, 100, "int");
  }

  std::cout << "slider mapping checks: failures=" << failures << '\n';
  return failures == 0 ? 0 : 1;
}
