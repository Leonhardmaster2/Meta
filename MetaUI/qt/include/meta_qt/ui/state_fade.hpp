/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <QObject>
#include <QPointer>

class QWidget;

namespace meta::qt
{

class Glide;

/** @brief A 0..1 value that eases in when a state begins and out when it ends:
 * the pointer over a control, a press on it, a list open.
 *
 * Both ways along enter_curve(), so the change shows on the first frame, each
 * with its own duration: a control wakes up at once and settles back a little
 * slower. Repaints
 * `owner` on every frame. Glide::set_enabled(false) makes both directions land
 * at once.
 */
class StateFade : public QObject
{
  Q_OBJECT

public:
  StateFade(QWidget &owner, int in_ms, int out_ms);

  /// Ease towards 1 when `on`, towards 0 otherwise.
  void set(bool on);

  /// Move to 1 or 0 at once.
  void jump(bool on);

  qreal value() const { return value_; }

private:
  QPointer<QWidget> owner_;
  Glide            *glide_ = nullptr;
  int               in_ms_ = 0;
  int               out_ms_ = 0;
  qreal             value_ = 0.0;
};

} // namespace meta::qt
