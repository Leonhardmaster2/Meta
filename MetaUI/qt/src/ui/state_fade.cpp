/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#include "meta_qt/ui/state_fade.hpp"

#include <QWidget>

#include "meta_qt/ui/glide.hpp"

namespace meta::qt
{

StateFade::StateFade(QWidget &owner, int in_ms, int out_ms)
    : QObject(&owner), owner_(&owner), in_ms_(in_ms), out_ms_(out_ms)
{
  glide_ = new Glide(in_ms, this);
  connect(glide_,
          &Glide::tick,
          this,
          [this](qreal t)
          {
            value_ = t;
            if (owner_) owner_->update();
          });
}

void StateFade::set(bool on)
{
  if (on)
    glide_->to(1.0, in_ms_, enter_curve());
  else
    glide_->to(0.0, out_ms_, change_curve());
}

void StateFade::jump(bool on) { glide_->jump(on ? 1.0 : 0.0); }

} // namespace meta::qt
