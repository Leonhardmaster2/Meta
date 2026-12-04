/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <QEasingCurve>
#include <QObject>
#include <QVariantAnimation>

namespace meta::qt
{

/** @brief A retargetable eased value, used wherever a control must not snap.
 *
 * Exists as a type rather than as a loose QVariantAnimation because two
 * mistakes around animated values are easy to make and hard to spot:
 *
 * - A running QVariantAnimation ignores a new end value. Retargeting without
 *   stopping first silently does nothing, which reads as "the reset button is
 *   broken". to() always stops first.
 * - Committing a value immediately after starting an animation commits the
 *   *old* value, because the animation has not produced the new one yet. The
 *   commit belongs on finished(), which is why that signal carries the value.
 */
class Glide : public QObject
{
  Q_OBJECT

public:
  explicit Glide(int duration_ms, QObject *parent = nullptr);

  /// Animate towards `target`. Safe to call while already running.
  void to(qreal target);

  /// Animate towards `target` over `duration_ms`, along `curve`. For a value
  /// that comes in and goes out at different speeds, like a hover.
  void to(qreal target, int duration_ms, const QEasingCurve &curve);

  /// Move immediately, cancelling any running animation. Emits tick(), not
  /// finished().
  void jump(qreal value);

  qreal current() const { return current_; }

  bool running() const;

  void set_duration(int ms);

  /// How the value travels. The default decelerates into place.
  void set_curve(const QEasingCurve &curve);

  /** @brief Switch the motion of every control off or on, for a host's
   * "no animations" setting. On by default.
   *
   * Off, to() lands on its target at once, still emitting tick() and
   * finished(), so nothing that waits on them is left hanging. The controls'
   * other animations (combo popup, section disclosure, group switch) take
   * their durations from duration() and so stop moving too.
   */
  static void set_enabled(bool enabled);
  static bool enabled();

  /// `duration_ms` while motion is on, 0 while it is off.
  static int duration(int duration_ms);

signals:
  /// Emitted on every animation frame and on jump().
  void tick(qreal value);

  /// Emitted once the animation settles. Carry commits on this, never earlier.
  void finished(qreal value);

private:
  QVariantAnimation animation_;
  qreal             current_ = 0.0;
};

/// Decelerate into place: for what arrives (the pointer over a row, a value
/// gliding to where it was set).
QEasingCurve enter_curve();

/// Ease out of one resting state and into another (the pointer leaving, a
/// drag let go).
QEasingCurve change_curve();

/// A damped spring's step response: from rest to about 5 % past the target,
/// then settled. For what is thrown rather than placed, like a switch's knob.
QEasingCurve spring_curve();

} // namespace meta::qt
