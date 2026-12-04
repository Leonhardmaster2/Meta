/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/ui/glide.hpp"

#include <cmath>

#include <QEasingCurve>
#include <QPointF>

namespace meta::qt
{

namespace
{

bool motion_enabled = true;

QEasingCurve bezier(qreal x1, qreal y1, qreal x2, qreal y2)
{
  QEasingCurve curve(QEasingCurve::BezierSpline);
  curve.addCubicBezierSegment(QPointF(x1, y1),
                              QPointF(x2, y2),
                              QPointF(1.0, 1.0));
  return curve;
}

/// Underdamped spring, normalized to settle by the end of the curve. Decay
/// and frequency together give the overshoot: exp(-pi * decay / frequency),
/// about 5 %.
qreal spring_response(qreal x)
{
  constexpr qreal decay = 7.5;
  constexpr qreal frequency = 8.0;
  if (x >= 1.0) return 1.0;
  return 1.0 -
         std::exp(-decay * x) * (std::cos(frequency * x) +
                                 (decay / frequency) * std::sin(frequency * x));
}

} // namespace

QEasingCurve enter_curve() { return bezier(0.22, 1.0, 0.36, 1.0); }

QEasingCurve change_curve() { return bezier(0.45, 0.0, 0.15, 1.0); }

QEasingCurve spring_curve()
{
  QEasingCurve curve;
  curve.setCustomType(spring_response);
  return curve;
}

void Glide::set_enabled(bool enabled) { motion_enabled = enabled; }

bool Glide::enabled() { return motion_enabled; }

int Glide::duration(int duration_ms)
{
  return motion_enabled ? duration_ms : 0;
}

Glide::Glide(int duration_ms, QObject *parent) : QObject(parent)
{
  animation_.setDuration(duration_ms);
  animation_.setEasingCurve(QEasingCurve::OutCubic);

  connect(&animation_,
          &QVariantAnimation::valueChanged,
          this,
          [this](const QVariant &v)
          {
            current_ = v.toReal();
            Q_EMIT tick(current_);
          });

  connect(&animation_,
          &QVariantAnimation::finished,
          this,
          [this]() { Q_EMIT finished(current_); });
}

void Glide::to(qreal target)
{
  // qFuzzyCompare() is relative and never matches 0 against a tiny value, so
  // compare with one added: the values here are mostly in [0, 1].
  if (qFuzzyCompare(target + 1.0, current_ + 1.0) && !running())
  {
    Q_EMIT finished(current_);
    return;
  }

  // Already on its way there: restarting would only slow it down.
  if (running() &&
      qFuzzyCompare(animation_.endValue().toReal() + 1.0, target + 1.0))
    return;

  if (!motion_enabled || animation_.duration() <= 0)
  {
    animation_.stop();
    current_ = target;
    Q_EMIT tick(current_);
    Q_EMIT finished(current_);
    return;
  }

  // A running animation ignores a retargeted end value -- stop before
  // retargeting or this call silently does nothing.
  animation_.stop();
  animation_.setStartValue(current_);
  animation_.setEndValue(target);
  animation_.start();
}

void Glide::to(qreal target, int duration_ms, const QEasingCurve &curve)
{
  animation_.setDuration(duration_ms);
  animation_.setEasingCurve(curve);
  to(target);
}

void Glide::jump(qreal value)
{
  animation_.stop();
  current_ = value;
  Q_EMIT tick(current_);
}

bool Glide::running() const
{
  return animation_.state() == QAbstractAnimation::Running;
}

void Glide::set_duration(int ms) { animation_.setDuration(ms); }

void Glide::set_curve(const QEasingCurve &curve)
{
  animation_.setEasingCurve(curve);
}

} // namespace meta::qt
