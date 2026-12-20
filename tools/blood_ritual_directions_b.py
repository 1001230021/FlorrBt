"""Sparse, flat geometric accents for blood-ritual directions six to ten."""

from __future__ import annotations

import math


DIRECTION_INFO = [
    (6, "切面", "五枚细长切面错开星尖，留下干净的间隙。"),
    (7, "双拍", "两组短折角交替轻动，形成克制的双重节拍。"),
    (8, "偏航", "五道偏转直线围出松散的扭转轮廓。"),
    (9, "折光", "细线横过星尖外侧，小菱形点出转折。"),
    (10, "归一", "五路短虚线缓慢向内流动，在小端点处收束。"),
]

TAU = math.tau


def _color(reveal, opacity=1.0, muted=False):
    rgb = (217, 75, 81) if muted else (239, 85, 89)
    return rgb + (round(255 * max(0.0, min(1.0, reveal * opacity))),)


def _point(radius, offset, heading):
    c, s = math.cos(heading), math.sin(heading)
    return 500 + radius * c - offset * s, 500 + radius * s + offset * c


def _line(r, draw, points, heading, reveal, width=3.5, opacity=1.0, muted=False):
    r.line(draw, [_point(u, v, heading) for u, v in points],
           _color(reveal, opacity, muted), width)


def _shape(r, draw, points, heading, reveal, opacity=1.0, muted=False):
    draw.polygon(r.coordinates([_point(u, v, heading) for u, v in points]),
                 fill=_color(reveal, opacity, muted))


def draw_direction(r, draw, t, angle, reveal, pulse):
    """Draw one or two quiet accent layers behind the common red pentagram."""
    if reveal <= 0:
        return
    phase = TAU * (t % 6.0) / 6.0
    for index in range(5):
        heading = angle + index * TAU / 5

        if r.direction == 6:
            # Five narrow facets, deliberately detached from the large star.
            drift = 3 * math.sin(phase + index * TAU / 5)
            _shape(r, draw,
                   [(314 + drift, -12), (392 + drift, -6),
                    (366 + drift, 8), (322 + drift, 7)],
                   heading + .075, reveal)

        elif r.direction == 7:
            # Two sets of five open angles trade emphasis very gently.
            for layer, radius in enumerate((330, 375)):
                beat = .5 + .5 * math.sin(phase + layer * math.pi)
                opening = (29 if layer == 0 else 20) + beat * 3
                _line(r, draw, [(radius + 12, -opening), (radius - 7, 0),
                                (radius + 12, opening)],
                      heading, reveal, 4, .82 + beat * .18, layer == 1)

        elif r.direction == 8:
            # A single skewed stroke per side makes an incomplete twisted frame.
            offset = (.14, .19, .13, .2, .16)[index]
            sway = .014 * math.sin(phase)
            _line(r, draw, [(325, -65), (325, 65)],
                  heading + offset + sway, reveal, 5)

        elif r.direction == 9:
            # Tangential cuts and tiny flat rhombi retain generous whitespace.
            shift = 2 * math.sin(phase + index * TAU / 5)
            _line(r, draw, [(340 + shift, -60), (340 + shift, 60)],
                  heading + .025, reveal, 4)
            _line(r, draw, [(329 + shift, 0), (351 + shift, 0)],
                  heading + .025, reveal, 3.5)
            radius = 374 + shift
            _shape(r, draw, [(radius - 7, 0), (radius, -4),
                            (radius + 7, 0), (radius, 4)],
                   heading - .045, reveal)

        elif r.direction == 10:
            # Three dashes in each lane move inward, with soft handoffs at ends.
            for dash in range(3):
                travel = (dash * 72 + phase / TAU * 216) % 216
                radius = 334 - travel
                visibility = min(1.0, travel / 14, (216 - travel) / 14)
                _line(r, draw, [(radius + 12, 0), (radius - 12, 0)],
                      heading, reveal, 4, visibility)
            _shape(r, draw, [(343, 0), (350, -4), (357, 0), (350, 4)],
                   heading, reveal)
