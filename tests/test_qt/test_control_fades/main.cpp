#include <QApplication>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <cmath>
#include <iostream>

#include "meta.hpp"
#include "meta_qt/container_group_widget.hpp"
#include "meta_qt/container_widget.hpp"
#include "meta_qt/designs/industrial/check_row.hpp"
#include "meta_qt/designs/industrial/combo.hpp"
#include "meta_qt/designs/industrial/industrial.hpp"
#include "meta_qt/designs/industrial/section.hpp"
#include "meta_qt/designs/industrial/section_header.hpp"
#include "meta_qt/ui/design_registry.hpp"
#include "meta_qt/ui/glide.hpp"
#include "meta_qt/ui/state_fade.hpp"
#include "meta_qt/widgets/page_crossfade.hpp"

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

/// Group switch: the child of the group widget that is not the page stack.
QWidget *group_switch(QWidget *group)
{
  for (QWidget *child :
       group->findChildren<QWidget *>(Qt::FindDirectChildrenOnly))
    if (!qobject_cast<QStackedWidget *>(child)) return child;
  return nullptr;
}

void exercise(bool motion)
{
  Glide::set_enabled(motion);
  const Theme &theme = DesignRegistry::instance().theme(
      industrial::kDesignName);
  const Metrics &m = theme.metrics;

  // A category puts the rows in a section.
  meta::AttributeContainer c;
  meta::presets::enum_choice(c, "mode", "Mode", {{0, "Add"}, {1, "Max"}}, 0)
      .metadata()
      .add(meta::keys::ui::category, std::string("Shape"));
  meta::presets::checkbox(c, "inverse", "Inverse", false)
      .metadata()
      .add(meta::keys::ui::category, std::string("Shape"));

  meta::ContainerGroup group;
  meta::presets::checkbox(group.add("First"), "a", "A", false);
  meta::presets::checkbox(group.add("Second"), "b", "B", true);

  ContainerRenderOptions options;
  options.design = industrial::kDesignName;
  options.row_context.theme = &theme;

  QWidget host;
  host.setAttribute(Qt::WA_DontShowOnScreen);
  auto *layout = new QVBoxLayout(&host);
  layout->addWidget(render(c, options, &host));
  auto *group_widget = render(group, options, &host, false);
  layout->addWidget(group_widget);
  host.resize(420, 600);
  host.show();
  settle(50);

  auto *combo = host.findChild<industrial::EnumCombo *>();
  auto *row = host.findChild<industrial::CheckRow *>();
  auto *section = host.findChild<industrial::Section *>();
  auto *header = section ? section->findChild<industrial::SectionHeader *>()
                         : nullptr;
  auto *stack = group_widget->findChild<QStackedWidget *>();
  auto *tabs = group_switch(group_widget);
  if (!(combo && row && section && header && stack && tabs))
  {
    check(false, "panel must hold a combo, a switch, a section and a group");
    return;
  }

  // --- hover: on, it eases in; off, it is there at once
  for (QWidget *w : {static_cast<QWidget *>(combo),
                     static_cast<QWidget *>(row),
                     static_cast<QWidget *>(header)})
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

  // --- the section header turns with its body. The first call only seats the
  // persisted state.
  section->set_expanded(true);
  section->set_expanded(false);
  if (motion)
  {
    settle(m.section_ms / 3);
    check(header->openness() > 0.0 && header->openness() < 1.0,
          "a closing header must be part way");
    settle(m.section_ms + 100);
  }
  check(close_to(header->openness(), 0.0), "a closed header must look closed");
  section->set_expanded(true);
  if (motion) settle(m.section_ms + 100);
  check(close_to(header->openness(), 1.0), "an open header must look open");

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

  // --- group pages: crossfade with motion, cut without
  click(tabs, QPointF(tabs->width() * 0.75, tabs->height() / 2.0));
  check(stack->currentIndex() == 1, "the group switch must change the page");
  const bool fading = stack->findChild<PageCrossfade *>() != nullptr;
  check(fading == motion, "pages must crossfade with motion, cut without");
  if (motion)
  {
    settle(m.page_fade_ms + 100);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(stack->findChild<PageCrossfade *>() == nullptr,
          "a crossfade must remove itself");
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
