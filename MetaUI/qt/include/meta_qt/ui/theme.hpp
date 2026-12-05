/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
   Public License. The full license is in the file LICENSE, distributed with
   this software. */
#pragma once
#include <map>
#include <string>
#include <vector>

#include <QColor>
#include <QFont>
#include <QPalette>

namespace meta::qt
{

/** @brief A monospaced font that exists on this platform.
 *
 * Naming a family directly is a portability trap: `Menlo` is macOS-only and
 * elsewhere silently degrades every numeric readout to a proportional face,
 * which looks like a layout bug rather than a missing font. The result is
 * resolved once and cached.
 */
QFont mono_font(int pixel_size);

/// The UI sans face. No family override -- the system font is correct here.
QFont ui_font(int pixel_size, bool bold = false, qreal letter_spacing = 0.0);

/** @brief Font for an attribute row's label.
 *
 * The host application's font, at the row size. Deliberately not a probed
 * family, not letter-spaced and not uppercased.
 *
 * The design originally set all three, which made a panel of parameter names
 * read as its own separate piece of UI sitting next to the rest of the
 * application rather than part of it. Attribute keys are words the user reads,
 * not chrome, and uppercasing them costs legibility for styling.
 *
 * Defined once because five row types were each setting the same two lines,
 * which is five places for them to drift apart.
 */
QFont row_label_font();

/// Blend `a` towards `b` by `t`, alpha included. `t` is clamped to 0..1.
QColor blend(const QColor &a, const QColor &b, qreal t);

/** @brief Geometry and timing constants for a design.
 *
 * Separate from the palette because a colourway swap changes colours only,
 * while a design swap may change both.
 */
struct Metrics
{
  // --- rows
  int   row_height = 32;
  int   label_min_width = 90;
  int   label_max_width = 168;
  qreal label_width_ratio = 0.3;
  int   gap = 12;
  int   narrow_threshold =
      430; ///< row width below which the narrow branch applies

  // --- value field
  int value_field_width = 92;
  int value_field_width_narrow = 80;
  int value_field_height = 22;
  int value_field_padding = 4; ///< between the value and the field's right edge
  int value_font_size = 12;    ///< px; shrinks to fit a long readout

  // --- rail and thumb. No industrial row draws these any more: the range row
  // is a slider row now. Kept so a host that sets them still builds.
  int rail_height = 6;
  int rail_radius = 3;
  int thumb_width = 10;
  int thumb_height = 18;

  // --- slider rows. The rail is the whole row: a rounded field as tall as a
  // control, with the label and the value inside it. The level is a faint tint
  // up to the value and a short mark where it ends. A range row is the same
  // field, tinted between its two ends, with a mark at each.
  int   slider_height = 28;
  int   slider_radius = 8;
  int   slider_label_inset = 12; ///< label from the left end of the field
  int   slider_value_inset = 5;  ///< value field from the right end
  int   slider_value_height = 22;
  int   slider_value_radius = 6; ///< corners of the value field while typing
  qreal level_mark_width = 2.0;
  qreal level_mark_width_drag = 3.0;
  qreal level_mark_inset = 6.0; ///< mark from the top and bottom of the field
  qreal level_mark_inset_drag = 4.5;
  qreal level_mark_margin = 3.0; ///< keeps the mark off the ends and the label

  // --- switch rows
  int check_row_height = 32;
  int switch_width = 40;
  int switch_height = 22;
  int knob_size = 16;
  int knob_inset = 3;

  // --- section
  int section_header_height = 40;
  int section_body_padding_x = 20;
  int section_body_padding_x_narrow = 12;
  int section_body_padding_y = 12;
  int section_row_spacing = 4;
  int section_card_margin = 14; ///< inset of a card from the panel edge
  int section_card_gap = 10;    ///< vertical gap between consecutive cards
  int section_card_radius = 12;
  int row_bar_height = 30; ///< the bar a value row is drawn inside

  // --- plain buttons in an editor row (a range's Full, Center, [0, 1])
  int button_height = 24;

  // --- shared
  int radius = 7;
  int glide_ms = 150;   ///< value glide; nothing snaps
  int switch_ms = 150;  ///< switch knob slide
  int section_ms = 140; ///< disclosure rotation

  // --- slider highlight, in and out. Glide::set_enabled(false) turns these,
  // like every duration above, into a jump.
  int slider_hover_in_ms = 60;
  int slider_hover_out_ms = 110;
  int slider_drag_in_ms = 50;
  int slider_drag_out_ms = 100;

  // --- hover, press and open fades of the other controls: combo fields,
  // switches, section headers and the group switch. In faster than out.
  int hover_in_ms = 60;
  int hover_out_ms = 110;
  int press_in_ms = 50;
  int press_out_ms = 100;
  int open_in_ms = 120; ///< a combo field taking on its open look
  int open_out_ms = 100;
  int popup_close_ms = 90;     ///< a combo list put away; opens in section_ms
  int highlight_move_ms = 70;  ///< a highlight moving from item to item
  int page_fade_ms = 110;      ///< group pages crossfading

  // --- chevrons, on combo fields and section headers
  qreal chevron_width = 8.0;
  qreal chevron_height = 4.0;
  qreal chevron_stroke = 1.5;
  int   combo_chevron_inset = 12; ///< chevron center from the field's right

  // --- combo list
  int popup_highlight_inset = 5; ///< highlight from the sides of the list
  int popup_highlight_radius = 3;

  // --- switch knob: a little longer in flight and while pressed, round again
  // at either end
  qreal knob_stretch = 4.0;
  qreal knob_press_stretch = 2.5;

  // --- section header
  int section_header_padding = 12; ///< chevron from the header's left edge
  int section_chevron_gap = 8;     ///< between the chevron and the title

  // --- group switch
  int group_switch_height = 34;
  int group_switch_radius = 9;
  int group_switch_inset = 3; ///< highlight from the edge of the track
  int group_switch_margin_top = 4;
  int group_switch_ms = 100; ///< highlight travel
};

/** @brief A complete colourway plus geometry.
 *
 * A value type, deliberately: two panels may hold different themes, a theme is
 * trivially testable, and swapping one is an assignment rather than a mutation
 * of process-wide state. Controls receive a `const Theme &` that outlives them
 * (owned by the ThemeRegistry) and read it at paint time.
 *
 * Derived colours are exposed as *functions* rather than baked swatches,
 * because the formula is the thing that must survive an accent change.
 *
 * The member initialisers below are the reference colourway, kept so a
 * default-constructed Theme paints something sane and so the sampled values
 * stay documented. They are not the intended source of colour: see
 * from_palette(), which is what lets the design sit on top of somebody else's
 * palette.
 */
struct Theme
{
  std::string name = "industrial-dark";

  /** @brief Derive a whole theme from a QPalette.
   *
   * The base theme has to follow the host application's palette, otherwise the
   * design only works against the one colour scheme it was sampled from.
   *
   * Surfaces blend towards black or white rather than using darker()/lighter()
   * on the palette role, because a recessed well is darker and a top bevel is
   * lighter in *both* light and dark schemes, whereas darker() on a near-black
   * window barely moves. Dimmed ink instead blends towards the window colour,
   * so "less prominent text" automatically means darker on a light scheme and
   * lighter on a dark one without branching on which we are in.
   *
   * Accent comes from QPalette::Highlight, so the design picks up the host's
   * accent rather than imposing one. Assign over `accent` afterwards to pin it.
   *
   * Geometry (Metrics) is untouched: it is not a palette concern.
   */
  static Theme from_palette(const QPalette    &palette,
                            const std::string &name = "palette");

  // --- surfaces
  QColor page{"#2b2b2b"};
  QColor bar{"#262626"};
  QColor section_surface{
      "#4a4a4a"}; ///< card behind a whole section, header + body
  QColor section_header{"#4a4a4a"}; ///< always equal to section_surface
  QColor section_header_hover{"#545454"};
  QColor section_header_press{"#444444"};
  QColor rail_well{"#1c1c1c"};
  QColor field{"#1f1f1f"};
  QColor field_hover{"#262626"};
  QColor field_editing{"#161616"};
  QColor switch_track_off{"#1f1f1f"};

  // --- hairlines and bevels
  QColor bevel_top{"#3d3d3d"};
  QColor bevel_bottom{"#232323"};
  QColor hairline{"#1a1a1a"};
  QColor rail_well_border{"#161616"};
  QColor field_border{"#4a4a4a"};
  QColor field_border_hover{"#5a5a5a"};
  QColor slider_field_border{"#1a1a1a"}; ///< around a slider row's field

  // --- ink. Only text encodes state; see state_ink().
  //
  // Every step here sits closer to white than the first pass did. The design
  // was sampled at a contrast that looked right in isolation but reads as
  // washed out next to the host's own panels, and the row label is the text a
  // user spends the most time on.
  QColor ink_primary{"#ececec"};
  QColor ink_section_title{"#e0e0e0"};
  QColor ink_secondary{"#b9b9b9"}; ///< value at default
  QColor ink_dim{"#a4a4a4"};
  QColor ink_locked{"#6c6c6c"};
  QColor ink_modified{"#ffffff"};
  QColor ink_icon{"#d6d6d6"};

  // --- metal
  QColor thumb_top{"#d6d6d6"};
  QColor thumb_bottom{"#a8a8a8"};
  QColor thumb_border{"#1a1a1a"};
  QColor thumb_grip{"#5f5f5f"};
  QColor knob_on_top{"#e8e8e8"};
  QColor knob_on_bottom{"#b8b8b8"};
  QColor knob_off_top{"#8a8a8a"};
  QColor knob_off_bottom{"#6a6a6a"};

  // --- accent
  QColor accent{"#e08a2e"};

  /** @brief Per-group accents, keyed by attribute category. Falls back to
   * `accent`.
   *
   * Deliberately not palette-derived: these encode *meaning* (which family of
   * operation a parameter belongs to), so they have to stay distinguishable
   * from each other rather than track a host accent. from_palette() leaves them
   * alone.
   */
  std::map<std::string, QColor> group_accents = {
      {"Erosion", QColor("#cfa143")},
      {"Downcutting", QColor("#3aa899")},
      {"Scale", QColor("#7d9cc0")},
      {"Flow", QColor("#c06478")},
      {"Selective", QColor("#a08bb8")},
      {"Other", QColor("#9a9a9a")}};

  // --- derived-colour opacities. Port the formula, not the swatch.
  qreal rail_fill_alpha = 0.9;
  qreal locked_rail_fill_alpha = 0.3;
  qreal locked_thumb_alpha = 0.4;
  qreal switch_track_on_darker = 1.7;

  // --- slider rows. Mixes are 0..1 of the way to the second color.
  qreal level_tint = 0.15;       ///< accent in the field up to the value
  qreal level_tint_hover = 0.05; ///< more accent under the pointer
  qreal level_tint_drag = 0.08;  ///< and while dragged
  qreal level_mark_alpha = 0.55;
  qreal level_mark_alpha_label = 0.16; ///< at rest, where it crosses the label
  qreal level_mark_alpha_hover = 0.9;
  qreal locked_level_mark_alpha = 0.25;
  qreal locked_slider_alpha = 0.55; ///< opacity of a locked row, label aside
  qreal slider_field_hover = 0.25;  ///< field towards field_hover
  qreal slider_border_hover = 0.55; ///< border towards field_border_hover
  qreal slider_border_drag = 0.35;  ///< border towards the accent

  // --- range rows: a histogram, if the host gives one, faint in the field
  qreal histogram_alpha = 0.08;          ///< ink, outside the range
  qreal histogram_alpha_selected = 0.22; ///< accent, inside the range

  // --- plain buttons in an editor row: plates of ink over the card, no
  // outline. Mixes of section_surface towards ink_primary.
  qreal button_plate = 0.06;
  qreal button_plate_hover = 0.11; ///< also a checked button
  qreal button_plate_press = 0.035;

  // --- switches and the group switch, under the pointer
  qreal switch_knob_hover = 0.25;        ///< off knob towards ink_primary
  qreal group_switch_hover_alpha = 0.35; ///< opacity of the hovered segment

  Metrics metrics;

  // --- derived colours

  /// Accent for an attribute category, falling back to the chrome accent.
  QColor group_accent(const std::string &category) const;

  /// Rail fill: always the group accent, never a state colour.
  QColor rail_fill(const std::string &category, bool locked = false) const;

  /// A slider row's field up to its value: the group accent, thinned.
  QColor level_tint_color(const std::string &category) const;

  /// Switch track when on.
  QColor switch_track_on() const;

  /** @brief The one colour state is allowed to change.
   *
   * @param modified `|value - default| > 1e-4`, not "changed since opened".
   */
  QColor state_ink(bool modified, bool locked) const;
};

/** @brief Owns the built-in themes and any registered by a host.
 *
 * Themes are resolved once, when a panel is built. Switching requires a
 * restart: controls cache brushes and pixmaps derived from the theme, and
 * invalidating those on every change would cost more than the feature is worth.
 *
 * The default is "palette", derived from the application palette via
 * Theme::from_palette(). It is built lazily because the registry is a static
 * singleton and may well be constructed before QApplication exists, and cached
 * afterwards, so a palette change mid-session is not picked up (again:
 * restart).
 */
class ThemeRegistry
{
public:
  /// Derived from the application palette. The default.
  static constexpr char kPaletteTheme[] = "palette";

  static ThemeRegistry &instance();

  /// Register a theme under `theme.name`, replacing any existing entry.
  void add(Theme theme);

  /// Force-update or populate the "palette" theme from the given palette (or
  /// QApplication::palette())
  void update_palette_theme(const QPalette &palette);

  /** @brief Look up a theme by name.
   *
   * Returns the default theme when `name` is unknown, so a stale settings file
   * degrades to something usable rather than to an unpainted panel.
   */
  const Theme &get(const std::string &name) const;

  /// Names of every registered theme, for a settings UI.
  std::vector<std::string> names() const;

  /// The theme returned when a lookup misses.
  const Theme &fallback() const;

private:
  ThemeRegistry();

  /// Build and cache the palette-derived theme on first use.
  void ensure_palette_theme() const;

  mutable std::map<std::string, Theme> themes_;
  std::string                          fallback_name_;
};

} // namespace meta::qt
