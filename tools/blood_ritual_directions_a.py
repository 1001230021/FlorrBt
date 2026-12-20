"""Sparse, flat, abstract variations around the shared red pentagram."""

import math


TAU = math.tau
RED = "#ef5559"
SOFT = "#d94b51"
DIRECTION_INFO = [
    (1, "留白", "五枚短刻线，轻轻托住星尖。"),
    (2, "错位", "一层纤细的偏转重影，缓慢交错。"),
    (3, "断章", "断开的五边框，留下五个呼吸的缺口。"),
    (4, "回折", "五组轻巧折角，随节拍微微开合。"),
    (5, "浅印", "一枚淡色星形衬底，配五处悬浮短线。"),
]


def axis(radius, tangent, heading):
    c, s = math.cos(heading), math.sin(heading)
    return 500 + radius * c - tangent * s, 500 + radius * s + tangent * c


def segment(r, draw, points, width=4, color=RED):
    r.line(draw, points, color, width)


def between(a, b, fraction):
    return a[0] + (b[0] - a[0]) * fraction, a[1] + (b[1] - a[1]) * fraction


def draw_direction(r, draw, t, angle, reveal, pulse):
    if reveal <= .01:
        return
    phase = t * TAU / 6
    if r.direction == 1:
        # One small transverse mark and one tiny radial notch at each tip.
        for i in range(5):
            heading = angle + i * TAU / 5
            radius = 330 + 4 * math.sin(phase + i * TAU / 5)
            segment(r, draw, [axis(radius, -15 * reveal, heading), axis(radius, 15 * reveal, heading)], 5)
            segment(r, draw, [axis(radius + 18, 0, heading), axis(radius + 24, 0, heading)], 3, SOFT)
    elif r.direction == 2:
        # A single thin counter-rotating outline gives ornament through spacing.
        other_angle = angle + .13 + .055 * math.sin(phase)
        vertices = [r.polar(318, other_angle + i * TAU / 5) for i in (0, 2, 4, 1, 3, 0)]
        for a, b in zip(vertices, vertices[1:]):
            segment(r, draw, [a, between(a, b, reveal)], 3, "#d94b51")
        for i in range(5):
            heading = other_angle + i * TAU / 5
            segment(r, draw, [axis(338, 0, heading), axis(346, 0, heading)], 4)
    elif r.direction == 3:
        # Gaps and five tiny rhombi are the whole outer frame.
        vertices = [r.polar(356, angle + i * TAU / 5) for i in range(5)]
        gap = .19 + .025 * math.sin(phase)
        for i in range(5):
            a, b = vertices[i], vertices[(i + 1) % 5]
            segment(r, draw, [between(a, b, gap), between(a, b, gap + (1 - 2 * gap) * reveal)], 4)
            heading = angle + i * TAU / 5
            diamond = [axis(352, 0, heading), axis(359, 4, heading), axis(366, 0, heading), axis(359, -4, heading)]
            draw.polygon(r.coordinates(diamond), fill=RED)
    elif r.direction == 4:
        # Two open chevrons per direction; no closed triangles or solid blades.
        spread = 32 + 3 * math.sin(phase)
        for i in range(5):
            heading = angle + i * TAU / 5
            for radius, width, size in ((330, 4, spread), (375, 3, spread * .7)):
                points = [axis(radius - 12, -size * reveal, heading), axis(radius + 8, 0, heading),
                          axis(radius - 12, size * reveal, heading)]
                segment(r, draw, points, width, RED if radius == 330 else SOFT)
    elif r.direction == 5:
        # One flat translucent star print and five restrained floating strokes.
        silhouette = [r.polar(315 if i % 2 == 0 else 124, angle + i * math.pi / 5) for i in range(10)]
        draw.polygon(r.coordinates(silhouette), fill=(218, 64, 76, round((52 + 7 * math.sin(phase)) * reveal)))
        for i in range(5):
            heading = angle + i * TAU / 5
            radius = 349 + 4 * math.sin(phase + i * TAU / 5)
            segment(r, draw, [axis(radius - 12, -5, heading), axis(radius + 12, 5, heading)], 5)
