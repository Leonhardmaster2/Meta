/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/ui/control.hpp"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QWheelEvent>

namespace meta::qt
{

namespace
{

bool hover_focus_enabled = true;

/// A field anywhere has the focus for typing; hovering must not cut it off.
bool typing_somewhere()
{
  QWidget *focus = QApplication::focusWidget();

  if (auto *line = qobject_cast<QLineEdit *>(focus)) return !line->isReadOnly();
  if (auto *spin = qobject_cast<QAbstractSpinBox *>(focus))
    return !spin->isReadOnly();
  if (auto *text = qobject_cast<QTextEdit *>(focus)) return !text->isReadOnly();
  if (auto *plain = qobject_cast<QPlainTextEdit *>(focus))
    return !plain->isReadOnly();
  if (auto *combo = qobject_cast<QComboBox *>(focus))
    return combo->isEditable();

  return false;
}

} // namespace

ControlBase::ControlBase(const RowContext &ctx, QWidget *parent)
    : QWidget(parent),
      ctx_(ctx),
      theme_(ctx.theme ? ctx.theme : &ThemeRegistry::instance().fallback())
{
  setFocusPolicy(Qt::StrongFocus);
}

void ControlBase::set_locked(bool locked)
{
  if (locked_ == locked) return;
  locked_ = locked;
  on_state_changed();
}

void ControlBase::set_modified(bool modified)
{
  if (modified_ == modified) return;
  modified_ = modified;
  on_state_changed();
}

void ControlBase::set_focus_on_hover(bool enabled)
{
  hover_focus_enabled = enabled;
}

bool ControlBase::focus_on_hover() { return hover_focus_enabled; }

void ControlBase::begin_edit()
{
  if (editing_) return;
  editing_ = true;
  Q_EMIT edit_started();
}

void ControlBase::end_edit()
{
  if (!editing_) return;
  editing_ = false;
  Q_EMIT edit_ended();
}

void ControlBase::notify_value_changed() { Q_EMIT value_changed(); }

QString ControlBase::elide_label(const QString &text,
                                 const QFont   &font,
                                 int            width)
{
  const QFontMetrics metrics(font);
  const QString      elided = metrics.elidedText(text, Qt::ElideRight, width);

  if (elided != text && toolTip().isEmpty())
  {
    // The container sets ui.tooltip on the host row, not on the control, and it
    // does so before the first paint -- so an empty parent tooltip here really
    // does mean there is nothing to shadow.
    QWidget *host = parentWidget();
    if (!host || host->toolTip().isEmpty()) setToolTip(text);
  }

  return elided;
}

void ControlBase::handle_wheel(QWheelEvent *event) { event->ignore(); }

bool ControlBase::handle_step(int, Qt::KeyboardModifiers) { return false; }

bool ControlBase::handle_activate() { return false; }

void ControlBase::keyPressEvent(QKeyEvent *event)
{
  const int  key = event->key();
  const bool step = key == Qt::Key_Left || key == Qt::Key_Right;
  const bool activate = key == Qt::Key_Return || key == Qt::Key_Enter ||
                        key == Qt::Key_F2;

  if (!locked_ && ((step && handle_step(key == Qt::Key_Right ? 1 : -1,
                                        event->modifiers())) ||
                   (activate && handle_activate())))
  {
    event->accept();
    return;
  }

  // Not ours: leave it unaccepted so it travels on up to the host.
  QWidget::keyPressEvent(event);
}

void ControlBase::enterEvent(QEnterEvent *event)
{
  QWidget::enterEvent(event);

  if (!hover_focus_enabled || hasFocus() || locked_ || !isActiveWindow() ||
      QApplication::activePopupWidget() ||
      QApplication::mouseButtons() != Qt::NoButton || typing_somewhere())
    return;

  setFocus(Qt::MouseFocusReason);
  hover_focus_ = hasFocus();
}

bool ControlBase::event(QEvent *event)
{
  // A click, a Tab or a field handing the focus back makes it a real focus;
  // the window or a popup giving it back leaves it as it was.
  if (event->type() == QEvent::MouseButtonPress)
    hover_focus_ = false;
  else if (event->type() == QEvent::FocusIn)
  {
    const Qt::FocusReason reason = static_cast<QFocusEvent *>(event)->reason();
    if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason)
      hover_focus_ = false;
  }

  return QWidget::event(event);
}

void ControlBase::wheelEvent(QWheelEvent *event)
{
  // Unfocused controls must let the wheel through to the scroll area, or
  // scrolling the panel edits whatever value happens to be under the cursor.
  // Hovering alone gives the focus, so that does not count either.
  if (!hasFocus() || hover_focus_ || locked_)
  {
    event->ignore();
    return;
  }

  handle_wheel(event);
}

} // namespace meta::qt
