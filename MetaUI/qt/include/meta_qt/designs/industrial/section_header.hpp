/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <QToolButton>

#include "meta_qt/ui/theme.hpp"

namespace meta::qt
{
class Glide;
class StateFade;
} // namespace meta::qt

namespace meta::qt::industrial
{

/** @brief The header of an industrial Section: title, a chevron, and the top of
 * the section's card.
 *
 * Painted rather than styled, so its states can ease: the pointer over it
 * lifts the surface and the title, a press sinks it, and opening turns the
 * chevron down while the card's lower corners square off to meet the body.
 *
 * Still a checkable QToolButton, so code that finds a section's header by
 * type (keyboard navigation, the base class's toggled() wiring) keeps working.
 */
class SectionHeader : public QToolButton
{
  Q_OBJECT

public:
  SectionHeader(const QString &title,
                const Theme   &theme,
                QWidget       *parent = nullptr);

  /// Show the open (`open`) or closed look, easing unless `animate` is false.
  void set_open(bool open, bool animate);

  /// 0 closed, 1 open, in between while it moves.
  qreal openness() const { return open_t_; }

protected:
  void paintEvent(QPaintEvent *event) override;
  void enterEvent(QEnterEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;

private:
  const Theme *theme_ = nullptr;
  QString      title_;
  StateFade   *hover_ = nullptr;
  StateFade   *press_ = nullptr;
  Glide       *open_ = nullptr;
  qreal        open_t_ = 1.0;
};

} // namespace meta::qt::industrial
