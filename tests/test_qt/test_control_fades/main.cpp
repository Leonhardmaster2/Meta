#include <QApplication>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QVBoxLayout>

#include <cmath>
#include <iostream>

#include "meta.hpp"
#include "meta_qt/container_widget.hpp"
#include "meta_qt/designs/industrial/check_row.hpp"
#include "meta_qt/designs/industrial/combo.hpp"
#include "meta_qt/designs/industrial/industrial.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/glide.hpp"
#include "meta_qt/ui/state_fade.hpp"

using namespace meta::qt;

namespace
{
int failures = 0;

void check(bool ok, const char *message)
{
  if (!ok)
  {
    ++failures;
    std::cerr << message << '\n';
  }
}

void settle(int ms)
{
  QElapsedTimer timer;
  timer.start();
  do
    QApplication::processEvents(QEventLoop::AllEvents, 5);
  while (timer.elapsed() < ms);
}

void enter(QWidget *w)
{
  const QPointF p(w->width() / 2.0, w->height() / 2.0);
  QEnterEvent   event(p, p, w->mapToGlobal(p));
  QApplication::sendEvent(w, &event);
}

void leave(QWidget *w)
{
  QEvent event(QEvent::Leave);
  QApplication::sendEvent(w, &event);
}

void mouse(QWidget *w, QEvent::Type type, const QPointF &p)
{
  QMouseEvent event(type,
                    p,
                    w->mapToGlobal(p),
                    type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                    type == QEvent::MouseButtonPress ? Qt::LeftButton
                                                     : Qt::NoButton,
                    Qt::NoModifier);
  QApplication::sendEvent(w, &event);
}

void click(QWidget *w, const QPointF &p)
{
  mouse(w, QEvent::MouseButtonPress, p);
  mouse(w, QEvent::MouseButtonRelease, p);
}

bool close_to(qreal value, qreal target)
{
  return std::abs(value - target) < 1e-3;
}

/// The first fade a control owns is its hover.
qreal hover_of(QWidget *w)
{
  auto *fade = w->findChild<StateFade *>();
  return fade ? fade->value() : -1.0;
}

QWidget *open_popup()
{
  for (QWidget *top : QApplication::topLevelWidgets())
    if (top->isVisible() && qobject_cast<industrial::ComboPopup *>(top))
      return top;
  return nullptr;
}

void exercise(bool motion)
{
  Glide::set_enabled(motion);
  const Theme &theme = DesignRegistry::instance().theme(
      industrial::kDesignName);
  const Metrics &m = theme.metrics;

  meta::AttributeContainer c;
  meta::presets::enum_choice(c, "mode", "Mode", {{0, "Add"}, {1, "Max"}}, 0);
  meta::presets::checkbox(c, "inverse", "Inverse", false);

  ContainerRenderOptions options;
  options.design = industrial::kDesignName;
  options.row_context.theme = &theme;

  QWidget host;
  host.setAttribute(Qt::WA_DontShowOnScreen);
  auto *layout = new QVBoxLayout(&host);
  layout->addWidget(render(c, options, &host));
  host.resize(420, 600);
  host.show();
  settle(50);

  auto *combo = host.findChild<industrial::EnumCombo *>();
  auto *row = host.findChild<industrial::CheckRow *>();
  if (!(combo && row))
  {
    check(false, "panel must hold a combo and a switch");
    return;
  }

  // --- hover: on, it eases in; off, it is there at once
  for (QWidget *w :
       {static_cast<QWidget *>(combo), static_cast<QWidget *>(row)})
  {
    enter(w);
    if (motion)
    {
      check(hover_of(w) < 1.0, "hover must ease in, not snap");
      settle(m.hover_in_ms + 100);
    }
    check(close_to(hover_of(w), 1.0), "hover must land on 1");
    leave(w);
    if (motion) settle(m.hover_out_ms + 100);
    check(close_to(hover_of(w), 0.0), "hover must land back on 0");
  }

  // --- the switch: off, a click leaves nothing moving afterwards
  if (!motion)
  {
    click(row, QPointF(row->width() - 10, row->height() / 2.0));
    const QImage at_once = row->grab().toImage();
    settle(m.switch_ms + 100);
    check(row->grab().toImage() == at_once, "a switch must flip at once");
  }

  // --- the combo list: the highlight follows the pointer
  click(combo, QPointF(combo->width() - 20, combo->height() / 2.0));
  if (motion) settle(m.section_ms + 100);
  QWidget *popup = open_popup();
  check(popup != nullptr, "the combo must open its list");
  if (popup)
  {
    mouse(popup, QEvent::MouseMove, QPointF(40, popup->height() - 10));
    const QImage at_once = popup->grab().toImage();
    if (!motion)
    {
      settle(m.highlight_move_ms + m.hover_in_ms + 100);
      check(popup->grab().toImage() == at_once,
            "the list highlight must move at once");
    }
    popup->close();
    if (motion) settle(m.popup_close_ms + 100);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
}
} // namespace

int main(int argc, char **argv)
{
  QApplication app(argc, argv);
  industrial::register_design();

  for (bool motion : {true, false})
    exercise(motion);

  std::cout << "control fades; failures=" << failures << '\n';
  return failures ? 1 : 0;
}
