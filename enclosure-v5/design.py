"""DUALBOOT V5. Guided key, captive board, split USB collar. TFT and Pico mounted on one backplate, 5.5 mm tactile switch.

Front is XY, +Y up, depths measured into the housing (Z = -depth).
Hardware is only a clearance reference. Exported parts contain no electronics.
"""
from itertools import combinations
from math import cos, sin, pi
from pathlib import Path

import cadquery as cq
import numpy as np
import trimesh
from shapely import affinity
from shapely.geometry import Point, Polygon, LineString, box
from shapely.ops import unary_union

from pack_3mf import write_3mf

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "print"
STL = OUT / "STL"
CAD = ROOT / "cad"
for folder in (OUT, STL, CAD):
    folder.mkdir(exist_ok=True, parents=True)


# Principal dimensions, in mm. Positive X is right when looking at the screen.
W, H, DEPTH = 74., 76., 8.2
SIDE, FACE, BACK_SKIN, CORNER = 1.8, 1.0, 1.0, 6.4
BACK_BOSS = 3.4                     # 2.2 counterbore and 1.2 bearing web
DECK, SEAM = DEPTH - BACK_SKIN, DEPTH - BACK_BOSS

# Mounting datum is the back of the bare TFT PCB, excluding local components.
SCREEN_W, SCREEN_H, SCREEN_PCB = 36.3, 55.2, 35.1
SCREEN_X, SCREEN_Y = -14.6, 0.
SCREEN_STACK = 4.2
SCREEN_TAPE, PAD_HEIGHT = .15, 1.4
SCREEN_BACK = DECK - PAD_HEIGHT - SCREEN_TAPE
SCREEN_FRONT = SCREEN_BACK - SCREEN_STACK
VIEW_W, VIEW_H, VIEW_OFFSET_Y = 31.4, 38.6, -2.
WIN_Y = SCREEN_Y + VIEW_OFFSET_Y
LCD_X, LCD_Y = SCREEN_PCB / 2 + .40, SCREEN_H / 2 + .45
LAND_X, LAND_W = 13.4, 2.8
GUIDE_HEIGHT = 2.4
PICO_X, PICO_W, PICO_H = 17.4, 21., 51.
USB_OVERHANG, USB_PROUD = 1.30, .20
PICO_PLAY, PICO_FROM_END = .45, USB_OVERHANG - USB_PROUD
RIB_HEIGHT, BOARD_TAPE = .4, .15
BOARD_BACK = DECK - RIB_HEIGHT - BOARD_TAPE
BOARD_Y0 = -H / 2 + PICO_FROM_END
BOARD_TOP = BOARD_Y0 + PICO_H
PCB_T = 1.60
BOARD_FACE = BOARD_BACK - PCB_T
HOLD_D = BOARD_FACE - .05
BOARD_LANDS = (12., 31.)                 # 10 x 14 tape, twice
# Hold-down tips land on the margins inside the pin rows. Both distances
# are relative to the nearest end of the board, with USB at the bottom.
HOLD_POINTS = [(6.90, BOARD_Y0+.88, 1.45, .94),
               (6.95, BOARD_TOP-7.35, 1.35, 2.15)]
USB_X, USB_W = PICO_X, 11.2
USB_FRONT, USB_REAR = DECK - 6., DECK - 1.6
END_GAP = .20
# USB geometry is defined on the board edge, independently of the case rim.
MOUTH_Y = BOARD_Y0 - USB_OVERHANG
BARRIER_Y = BOARD_Y0 - END_GAP
STOP_T = BARRIER_Y + H/2
USB_SPLIT = DECK - 3.0
# Key top stays 0.8 above the face. Two sliding plungers bottom on shoulders.
SWITCH_W, SWITCH_HEIGHT, SWITCH_GAP = 6., 5.5, .25
FREE_PLAY, KEY_LIFT = .10, .8
KEY_X, KEY_Y = PICO_X, 25.2
KEY_W, KEY_H, KEY_R, KEY_GAP = 16., 9.6, 4.4, .25
KEY_BEVEL, KEY_OVERHANG = .45, 1.10
GUIDE_X, GUIDE_W, GUIDE_H = 6.55, 4.20, 3.60
GUIDE_BORE_W, GUIDE_BORE_H = 2.60, 2.00
PIN_W, PIN_H = 2.10, 1.50
PIN_END_GAP, KEY_STOP = 1.20, .80
SEAT = DECK
KEY_BACK = SEAT - SWITCH_HEIGHT - FREE_PLAY
KEY_LIMIT = KEY_BACK + KEY_STOP
SEAT_W = SWITCH_W + 2 * SWITCH_GAP
POST_R, PAD_R = 3.6, 3.
SIDES = (-1, 1)
REAR_POSTS = [(i * (W/2 - 5.5), j * (H/2 - 5.5)) for i in SIDES for j in SIDES]
INSERT_OD, INSERT_LEN = 3.0, 4.0
INSERT_BORE, BORE_DEPTH = 3.00, 4.20  # tune bore with the separate coupon
BORE_TRIALS = (2.80, 2.90, 3.00)
ENTRY_D, ENTRY_H = 3.60, .30
SCREW_D, SCREW_LEN = 2.0, 5.0         # length below head
HEAD_D, HEAD_H = 3.6, 2.0
CLEAR_D, RECESS_D, RECESS_H = 2.4, 4.4, 2.2
COLORS = ["#282E39", "#F4F4EC", "#FF6327", "#229DFA"]


assert SEAM - BORE_DEPTH >= .6 - 1e-6
assert SCREEN_FRONT - FACE >= .19, 'TFT contacts the window lip'
assert SCREEN_TAPE + PAD_HEIGHT >= 1.3
assert BOARD_BACK - 5.0 > FACE + .35
assert PICO_X - PICO_W / 2 > SCREEN_X + LCD_X + 1.5
assert KEY_Y - (KEY_H / 2 + KEY_OVERHANG) > BOARD_Y0 + PICO_H + 1.8
assert SCREW_D < CLEAR_D < INSERT_OD < HEAD_D < RECESS_D
assert SCREW_D < INSERT_BORE <= INSERT_OD and BORE_DEPTH >= INSERT_LEN + .19
assert RECESS_H - HEAD_H >= .19 and BACK_BOSS - RECESS_H >= 1.19
assert 2.8 <= SCREW_LEN - (BACK_BOSS - RECESS_H) <= INSERT_LEN - .19
assert PICO_X + USB_W / 2 < W/2 - 5.5 - POST_R
assert USB_FRONT < BOARD_BACK - 5.0 and USB_REAR > BOARD_FACE
assert MOUTH_Y < -H/2 < BARRIER_Y < BOARD_Y0 and STOP_T >= .85
assert min(POST_R-ENTRY_D/2, POST_R-INSERT_BORE/2) >= 1.75
assert PIN_END_GAP > KEY_STOP and KEY_STOP >= FREE_PLAY + .2 + .35
assert KEY_LIFT > FREE_PLAY + .35
assert FACE > KEY_BEVEL + KEY_GAP and KEY_OVERHANG > KEY_BEVEL + KEY_GAP
assert KEY_OVERHANG < KEY_BEVEL + KEY_GAP + KEY_BACK - FACE - .15


def rect(x, y, w, h, a, b, r=0):
    """Rounded XY rectangle occupying depths a to b."""
    s = cq.Workplane("XY", origin=(x, y, -b)).rect(w, h).extrude(b - a)
    return s.edges("|Z").fillet(r) if r else s


def post(x, y, r, a, b):
    return cq.Workplane("XY", origin=(x, y, -b)).circle(r).extrude(b - a)


def insert_pocket(body, x, y, start, diameter=INSERT_BORE):
    # Shallow guide at the mouth, with extra depth for displaced plastic.
    hole = post(x, y, diameter / 2, start - BORE_DEPTH, start + 0.1)
    lead = cq.Solid.makeCone(ENTRY_D / 2, diameter / 2, ENTRY_H,
                             (x, y, -start), (0, 0, 1))
    return body.cut(hole).cut(lead)


def cap_seat(body, x, y):
    # Outside face on the bed. Two 0.20 mm bridge layers transition from
    # a flat-bottomed counterbore to a through hole without a floating ring.
    floor = DEPTH - RECESS_H
    recess = post(x, y, RECESS_D / 2, floor, DEPTH + .1)
    ledge = post(x, y, RECESS_D / 2, floor - .2, floor + .1).intersect(
        rect(x, y, CLEAR_D, RECESS_D + .2, floor - .3, floor + .2))
    square = rect(x, y, CLEAR_D, CLEAR_D, floor - .4, floor)
    bore = post(x, y, CLEAR_D / 2, SEAM - .1, floor)
    return body.cut(recess).cut(ledge).cut(square).cut(bore)


def usb_bezel(body):
    # Seat the measured socket 0.20 mm proud. The grip of the cable stays
    # wholly outside. A step leaves room for the rear board-edge stops.
    body = body.cut(rect(USB_X, BARRIER_Y+1., PICO_W+1.4, 2., FACE, DECK+.1))
    body = body.cut(rect(USB_X, -H/2, PICO_W+.6, 2*SIDE+.4, USB_SPLIT, DECK+.1))
    return body.cut(rect(USB_X, -H/2, USB_W, 2*SIDE+.4, USB_FRONT, DECK+.1))


def usb_stops(back):
    y = -H/2 + STOP_T/2
    # The U on the rear plate closes the aperture below the metal socket.
    # Its two raised shoulders bear directly against the lower PCB edge.
    span = PICO_W - .2
    back = back.union(rect(USB_X, y, span, STOP_T, USB_REAR, DECK+.4))
    for side in SIDES:
        back = back.union(rect(USB_X+side*(span+USB_W)/4, y, (span-USB_W)/2,
                               STOP_T, USB_SPLIT+.2, USB_REAR+.1))
    return back


def housing(bore=INSERT_BORE):
    rim = rect(0, 0, W, H, 0, DECK, CORNER)
    rim = rim.faces(">Z").edges().chamfer(.95).faces("<Z").edges().chamfer(.30)
    body = rim.cut(rect(0, 0, W - SIDE*2, H - SIDE*2, FACE, DECK+1, CORNER-SIDE))
    body = body.cut(rect(SCREEN_X, WIN_Y, VIEW_W, VIEW_H, -1, FACE+1, .95))
    aperture = cq.selectors.BoxSelector(
        (SCREEN_X-VIEW_W/2-.2, WIN_Y-VIEW_H/2-.2, -.05),
        (SCREEN_X+VIEW_W/2+.2, WIN_Y+VIEW_H/2+.2, .05))
    body = body.edges(aperture).chamfer(.45)
    body = usb_bezel(body)
    body = body.cut(rect(KEY_X, KEY_Y, KEY_W+2*KEY_GAP, KEY_H+2*KEY_GAP,
                         -.5, FACE+.5, KEY_R+KEY_GAP))
    # A mating 45-degree seat lets the key print face-down with its arrows.
    rear_edge = cq.selectors.BoxSelector(
        (KEY_X-KEY_W/2-KEY_GAP-.1, KEY_Y-KEY_H/2-KEY_GAP-.1, -FACE-.01),
        (KEY_X+KEY_W/2+KEY_GAP+.1, KEY_Y+KEY_H/2+KEY_GAP+.1, -FACE+.01))
    body = body.edges(rear_edge).chamfer(KEY_BEVEL)
    for side in SIDES:
        for dx, y, width, length in HOLD_POINTS:
            body = body.union(rect(PICO_X+side*dx, y, width, length, FACE, HOLD_D, .24))
    for x, y in REAR_POSTS:
        body = body.union(post(x, y, POST_R, FACE, SEAM))
        body = insert_pocket(body, x, y, SEAM, bore)
    # Shallow blind flutes taper toward the inside so their roofs close gradually.
    for i in range(12):
        groove = rect(0, 0, 1.25, 5, -.15, .60, .59).faces("<Z").edges().chamfer(.55)
        groove = groove.rotate((0,0,0),(0,0,1),-22)
        body = body.cut(groove.translate((SCREEN_X+(i-5.5)*2.65,-29.4,0)))
    return body


def display_mount(back):
    # PCB rests on four narrow adhesive lands. All registering features and
    # component recesses stay on this half when the face is lifted away.
    # The open region between the four lands clears the SMDs and solder pads.
    for i in SIDES:
        for j in SIDES:
            back = back.union(rect(SCREEN_X+i*LAND_X, SCREEN_Y+j*13., LAND_W,
                                   16., DECK-PAD_HEIGHT, DECK, .48))
            # Register only the blue board edge, below the overhanging white bezel.
            back = back.union(rect(SCREEN_X+i*(LCD_X+.60), SCREEN_Y+j*14., 1.2,
                                   10., DECK-GUIDE_HEIGHT, DECK, .24))
            back = back.union(rect(SCREEN_X+i*13.7, SCREEN_Y+j*(LCD_Y+.60), 3.2,
                                   1.2, DECK-GUIDE_HEIGHT, DECK, .24))
    return back


def rear_cover():
    back = rect(0, 0, W, H, DECK, DEPTH, CORNER)
    back = back.faces("<Z").edges().chamfer(.45).faces(">Z").edges().chamfer(.3)
    back = display_mount(usb_stops(back))
    for x, y in REAR_POSTS:
        # Local bearing pads absorb the cap depth without thickening the deck.
        back = back.union(post(x, y, PAD_R, SEAM, DECK))
        back = cap_seat(back, x, y)
    # Six tenths of a millimetre total margin for each 10 mm strip.
    for distance in BOARD_LANDS:
        back = back.union(rect(PICO_X, BOARD_Y0+distance, 10.6, 14.8,
                               DECK-RIB_HEIGHT, DECK, .42))
    for s in SIDES:
        for distance in (10., 34.):
            back = back.union(rect(PICO_X+s*(PICO_W/2+PICO_PLAY+.65), BOARD_Y0+distance,
                                   1.3, 6., DECK-2.2, DECK, .32))
        back = back.union(rect(PICO_X+s*(PICO_W/2-1.9), BOARD_TOP+END_GAP+.70,
                               2.8, 1.4, DECK-2.2, DECK, .28))
        # The screen stops occupy the left side of the tray.
        back = back.union(rect(W/2-SIDE-1, s*14, 1.25, 7, DECK-1.4, DECK, .30))
    # The flat switch seat needs no spacer. Terminals leave through the sides.
    for s in SIDES:
        back = back.union(rect(KEY_X, KEY_Y+s*(SEAT_W/2+.60), SEAT_W+1.1, 1.2,
                               SEAT-1.6, SEAT, .20))
        back = back.union(rect(KEY_X+s*(SEAT_W/2+.60), KEY_Y, 1.2, 1.55,
                               SEAT-1.6, SEAT, .20))
        # The sleeve rims are the physical left/right stops under the key.
        x = KEY_X + s*GUIDE_X
        sleeve = rect(x, KEY_Y, GUIDE_W, GUIDE_H, KEY_LIMIT, DECK, .38)
        guide = rect(x, KEY_Y, GUIDE_BORE_W, GUIDE_BORE_H, KEY_LIMIT-.1, DECK+.1, .36)
        sleeve = sleeve.cut(guide)
        lip = cq.selectors.BoxSelector((x-GUIDE_BORE_W/2-.05, KEY_Y-GUIDE_BORE_H/2-.05, -KEY_LIMIT-.01),
                                       (x+GUIDE_BORE_W/2+.05, KEY_Y+GUIDE_BORE_H/2+.05, -KEY_LIMIT+.01))
        back = back.union(sleeve.edges(lip).chamfer(.20))
    return back


def keycap(dots=2):
    # A: recessed central pad. B: standard. C: thinner guide pins.
    slope = FACE - KEY_BEVEL - KEY_GAP
    shaft = rect(KEY_X, KEY_Y, KEY_W, KEY_H, -KEY_LIFT, slope+.10, KEY_R)
    shaft = shaft.faces(">Z").edges().chamfer(.4)
    lip = rect(KEY_X, KEY_Y, KEY_W+2*KEY_OVERHANG, KEY_H+2*KEY_OVERHANG,
               slope, KEY_BACK, KEY_R+KEY_OVERHANG)
    cap = shaft.union(lip.faces(">Z").edges().chamfer(KEY_OVERHANG))
    if dots == 1:
        cap = cap.cut(post(KEY_X, KEY_Y, 2.55, KEY_BACK-.20, KEY_BACK+.1))
    for i in range(dots):
        cap = cap.cut(post(KEY_X+(i-(dots-1)/2)*1.9, KEY_Y+3.85, .63,
                           KEY_BACK-.40, KEY_BACK+.1))
    extra = .20 if dots == 3 else 0.
    for side in SIDES:
        pin = rect(KEY_X + side*GUIDE_X, KEY_Y, PIN_W-extra, PIN_H-extra,
                   KEY_BACK, DECK-PIN_END_GAP, .32)
        cap = cap.union(pin.faces("<Z").edges().chamfer(.24))
    return cap


def hardware_coupon():
    # Count the dimples adjacent to each post: 1 = 2.8, 2 = 2.9, 3 = 3.0.
    strip = rect(0, -1.5, 34, 12, 0, FACE, 1.8)
    lid = rect(0, 0, 34, 8, SEAM, DEPTH, 1.8)
    for idx, bore in enumerate(BORE_TRIALS):
        x = 11 * (idx - 1)
        strip = strip.union(post(x, 0, POST_R, FACE, SEAM))
        strip = insert_pocket(strip, x, 0, SEAM, bore)
        for n in range(idx + 1):
            strip = strip.cut(post(x + 2.2 * (n - idx / 2), -5.1, .75, FACE-.4, FACE+.1))
        lid = cap_seat(lid, x, 0)
    return strip, lid


# Purpose-drawn lettering: no installed typeface or external logo files required.
def lettering():
    outer = [(0, .7), (.7, 0), (2.3, 0), (3, .7), (3, 3.3),
             (2.3, 4), (.7, 4), (0, 3.3)]
    octagon = Polygon(outer)
    d = Polygon([(0, 0), (2.3, 0), (3, .7), (3, 3.3), (2.3, 4), (0, 4)])
    a = Polygon([(0, 0), (0, 3.3), (.7, 4), (2.3, 4), (3, 3.3), (3, 0),
                 (2.2, 0), (2.2, 1.32), (.8, 1.32), (.8, 0)])
    b = Polygon([(0, 0), (2.4, 0), (3, .6), (3, 1.62), (2.62, 2),
                 (3, 2.38), (3, 3.4), (2.4, 4), (0, 4)])
    chars = {
        'D': d - d.buffer(-.79, join_style=2),
        'U': Polygon([(0, 4), (0, .7), (.7, 0), (2.3, 0), (3, .7), (3, 4),
                      (2.2, 4), (2.2, 1.05), (1.93, .78), (1.07, .78), (.8, 1.05), (.8, 4)]),
        'A': a - box(.8, 2.1, 2.2, 3.2),
        'L': box(0, 0, .8, 4) | box(0, 0, 3, .8),
        'B': b - box(.8, .75, 2.2, 1.62) - box(.8, 2.38, 2.2, 3.25),
        'O': octagon - octagon.buffer(-.8, join_style=2),
        'T': box(1.1, 0, 1.9, 4) | box(0, 3.2, 3, 4),
    }
    return unary_union([affinity.translate(chars[c], -10.9 + i * 3.7, 29.2)
                        for i, c in enumerate('DUALBOOT')])


def marks():
    # Upper left wordmark. The right column is an independent control strip.
    word = affinity.translate(lettering(), SCREEN_X, -3.2)
    slash = Polygon([(-18, 26), (-16.15, 26), (-14.65, 30), (-16.5, 30)])
    slash = affinity.translate(slash, SCREEN_X, 0)
    icons_y = 6.3
    panes = unary_union([box(KEY_X+x, icons_y-17.4+y, KEY_X+x+4.25, icons_y-17.4+y+4.25)
                         for x in (-4.75, .50) for y in (-4.75, .50)])
    people = []
    for i in range(3):
        angle = 2*pi*i/3
        arc = [(3.55*cos(t+angle), 3.55*sin(t+angle)) for t in np.linspace(-.56, .56, 14)]
        people.append(LineString(arc).buffer(.70, cap_style=2, join_style=2))
        people.append(Point(-4.05*cos(angle), -4.05*sin(angle)).buffer(1.17, quad_segs=10))
    ubuntu = affinity.translate(unary_union(people), KEY_X, icons_y)
    # Small moulded USB trident aligned with the actual connector.
    lines = [LineString([(0,-3),(0,3)]), LineString([(0,-1.5),(-2.1,.2),(-2.1,1.25)]),
             LineString([(0,-.4),(2.1,1.1),(2.1,2.1)])]
    usb = unary_union([line.buffer(.39) for line in lines] + [
        Point(0,-3).buffer(.91), Point(-2.1,1.3).buffer(.77), box(1.39,1.7,2.81,3.1),
        Polygon([(-1,2.15),(1,2.15),(0,4.05)])])
    return [("02 Porcelain - DUALBOOT USB", word | affinity.translate(usb, USB_X, -28.8), 2),
            ("03 Tangerine - Ubuntu", slash | ubuntu, 3),
            ("04 Ice blue - Windows", affinity.translate(slash, 2.65, 0) | panes, 4)]


def arrows():
    a = Polygon([(-3.8, .44), (1.3, .44), (1.3, -.28), (3.8, .98), (1.3, 2.24),
                 (1.3, 1.46), (-3.8, 1.46)])
    return affinity.translate(a | affinity.rotate(a, 180, origin=(0, 0)), KEY_X, KEY_Y)


def relief(geometry, front, thickness=.6):
    def wire(ring):
        return cq.Wire.makePolygon([(x, y, front) for x, y in ring.coords[:-1]], close=True)
    polygons = geometry.geoms if hasattr(geometry, 'geoms') else [geometry]
    shapes = [cq.Solid.extrudeLinear(wire(p.exterior), [wire(r) for r in p.interiors],
                                     (0, 0, -thickness)) for p in polygons]
    return cq.Compound.makeCompound(shapes)


def components(body, label, slot, shapes, front):
    solids = [(name, relief(g, front), material) for name, g, material in shapes]
    inlays = cq.Compound.makeCompound([part for _, part, _ in solids])
    carved = body.val().cut(inlays)
    assert carved.isValid() and len(carved.Solids()) == 1
    assert abs(carved.Volume() + inlays.Volume() - body.val().Volume()) < .01
    return [(label, carved, slot)] + solids


def mesh(s):
    # Tessellate each solid independently so component interfaces stay separate.
    def convert(solid):
        xyz, tri = solid.tessellate(.012, .09)
        result = trimesh.Trimesh([v.toTuple() for v in xyz], tri)
        if not result.is_volume:
            raise ValueError(f"Non-manifold shape at {solid.Center()}")
        return result
    return trimesh.util.concatenate([convert(piece) for piece in s.Solids()])


def flat(m, flip=False):
    # The face prints against the bed. Preserve handedness by rotating, not reflecting.
    out = m.copy()
    if flip:
        out.apply_transform(np.diag([-1., 1., -1., 1.]))
    return out


def layout(name, models, output=OUT):
    output.mkdir(exist_ok=True, parents=True)
    groups, boxes = [], []
    for label, parts, x, y, flip in models:
        raw = [(p, flat(mesh(s), flip), c) for p, s, c in parts]
        bounds = np.array([m.bounds for _, m, _ in raw])
        assert np.ptp(bounds[:, 0, 2]) < 1e-5, 'All colour parts should touch the bed'
        low, high = bounds[:, 0].min(axis=0), bounds[:, 1].max(axis=0)
        delta = np.array([x, y, 0]) - np.r_[((low + high) / 2)[:2], low[2]]
        footprint = box(*(low + delta)[:2], *(high + delta)[:2])
        assert box(20, 25, 236, 230).contains(footprint)
        assert all(footprint.distance(b) >= 5 for b in boxes)
        boxes.append(footprint)
        # Fallback for slicers that import a generic 3MF without material slots.
        # Keep all inlays in their original position relative to their base.
        if len(raw) > 1 and output == OUT:
            dst = OUT / "Manual_AMS" / label.replace(" ", "_")
            dst.mkdir(exist_ok=True, parents=True)
            for part_name, m, _ in raw:
                path = dst / (part_name.replace(" ", "_") + ".stl")
                m.copy().apply_translation(delta - [x, y, 0]).export(path)
                assert trimesh.load_mesh(path).is_volume
        groups.append((label, [(p, m.apply_translation(delta), c) for p, m, c in raw]))
    if name in ('Pico_check.3mf', 'Fit_check.3mf', 'M2_gauge.3mf', 'Switch_5p5.3mf', 'TFT_check.3mf', 'Backplate.3mf'):
        write_3mf(output / name, groups, COLORS[:1])
    else:
        write_3mf(output / name, groups, COLORS)
        # Same grouping, opposite case/key contrast. Slot 1 is now the light one.
        inverted = [(label, [(p.replace('Graphite', 'Light').replace('Porcelain', 'Dark'),
                              m, slot) for p, m, slot in parts]) for label, parts in groups]
        write_3mf(output / name.replace('Graphite', 'White'), inverted,
                  [COLORS[1], COLORS[0], *COLORS[2:]])


def single(label, part, slot=1):
    return [(label, part.val(), slot)]


def write_stl(label, part, flip=False):
    m = flat(mesh(part.val()), flip)
    m.apply_translation([-m.bounds[:, 0].mean(), -m.bounds[:, 1].mean(), -m.bounds[0, 2]])
    m.export(STL / (label + '.stl'))
    again = trimesh.load_mesh(STL / (label + '.stl'))
    assert again.is_volume and again.body_count == 1, label
    print(label, np.round(m.extents, 2), 'mm;', round(m.volume / 1000, 2), 'cm3', flush=True)


def clearance_check(front, back, caps):
    # Rigid envelopes in assembly coordinates. Leads bend out to the sides.
    components_box = rect(PICO_X, BOARD_Y0+PICO_H/2, PICO_W-.4, PICO_H-.4,
                          BOARD_BACK-5., BOARD_FACE)
    # The four tip regions must be bare PCB. Leave the rest as a single
    # keep-out, including the centre of the antenna and the entire socket.
    for side in SIDES:
        for dx, y, w, h in HOLD_POINTS:
            components_box = components_box.cut(rect(PICO_X+side*dx, y, w+.50, h+.50,
                                                      FACE, BOARD_FACE+.1))
    objects = dict(
        face=front, back=back,
        pcb=rect(SCREEN_X, SCREEN_Y, SCREEN_PCB, SCREEN_H, SCREEN_BACK-1., SCREEN_BACK),
        bezel=rect(SCREEN_X, SCREEN_Y, SCREEN_W, 48., SCREEN_FRONT, SCREEN_BACK-1.),
        # Representative underside parts and solder joints, clear of adhesive lands.
        parts=rect(SCREEN_X, SCREEN_Y, 19., 14., SCREEN_BACK, SCREEN_BACK+1.4),
        pads=rect(SCREEN_X, SCREEN_Y-25.3, 21., 4., SCREEN_BACK, SCREEN_BACK+1.4),
        pico=rect(PICO_X, BOARD_Y0+PICO_H/2, PICO_W, PICO_H,
                  BOARD_FACE, BOARD_BACK),
        components=components_box,
        usb=rect(USB_X, (MOUTH_Y+BOARD_Y0)/2, 10., USB_OVERHANG, BOARD_BACK-5., BOARD_FACE),
        # Assumed 4 mm body and up to 4.2 mm diameter moving top on a 5.5 mm switch.
        switch=rect(KEY_X, KEY_Y, SWITCH_W, SWITCH_W, SEAT-4., SEAT),
        plunger=post(KEY_X, KEY_Y, 2.1, SEAT-SWITCH_HEIGHT, SEAT-4.),
        plug=rect(USB_X, MOUTH_Y-8., 16., 16., BOARD_BACK-7.3, BOARD_BACK+.7))
    for idx, dist in enumerate(BOARD_LANDS):
        objects[f'board tape {idx}'] = rect(PICO_X, BOARD_Y0+dist, 10., 14.,
                                             BOARD_BACK, DECK-RIB_HEIGHT)
    for side in SIDES:
        for lead in SIDES:
            objects[f'leg {side} {lead}'] = rect(KEY_X+side*4.75, KEY_Y+lead*2.25,
                                                  3.5, .58, DECK-.6, DECK-.1)
    for i in SIDES:
        for j in SIDES:
            objects[f'tape {i} {j}'] = rect(SCREEN_X+i*LAND_X, SCREEN_Y+j*13.,
                                             2., 15., SCREEN_BACK, DECK-PAD_HEIGHT)
    print('TFT air gap', round(SCREEN_FRONT-FACE, 3), 'mm')
    print('TFT backside component space', round(DECK-SCREEN_BACK, 3), 'mm')
    print('Socket projection', round(-H/2-MOUTH_Y, 2), 'mm')
    for (a, p), (b, q) in combinations(objects.items(), 2):
        if {a, b} == {'usb', 'plug'}:
            continue
        overlap = p.val().intersect(q.val()).Volume()
        if overlap > 1e-5:
            raise ValueError(f'{a} / {b}: {overlap:.3f} mm3 interference')
    for idx, cap in enumerate(caps):
        play = FREE_PLAY + (.2 if idx == 0 else 0.)
        assert .05 < play < cap.val().BoundingBox().zmax - .40
        for travel in (0, play, play + .35, KEY_STOP):
            moved = cap.translate((0, 0, -travel)).val()
            for label, rigid in objects.items():
                if label == 'plunger' and travel > play:
                    continue  # the plunger moves
                assert moved.intersect(rigid.val()).Volume() < 1e-5, (label, travel)
        assert cap.translate((0, 0, -KEY_STOP-.05)).val().intersect(back.val()).Volume() > .01
        print('Key free play', round(play, 2), 'mm')
    # Exercise a representative tilted key, at both ends. Full tilt projects
    # one pin sideways as well as changing the travel at each end.
    for direction in SIDES:
        for fraction in (.5, 1.):
            pivot = (KEY_X, KEY_Y, -KEY_BACK)
            moved = caps[1].rotate(pivot, (KEY_X, KEY_Y+1., -KEY_BACK), 2.*direction*fraction)
            moved = moved.translate((0, 0, -(FREE_PLAY+.35)*fraction)).val()
            for label in ('face', 'back', 'switch'):
                assert moved.intersect(objects[label].val()).Volume() < 1e-5, (label, direction, fraction)
    print('Key travel and +/-2 deg side press checks passed')
    # Check that the bare PCB is arrested on withdrawal and on insertion,
    # and a lifted PCB meets the four tips before leaving the rear guides.
    pcb = objects['pico']
    for direction in SIDES:
        assert pcb.translate((0, direction*END_GAP, 0)).val().intersect(back.val()).Volume() < 1e-5
        assert pcb.translate((0, direction*(END_GAP+.08), 0)).val().intersect(back.val()).Volume() > .02
        shifted = objects['usb'].translate((direction*PICO_PLAY, 0, 0)).val()
        for shell in (front, back):
            assert shifted.intersect(shell.val()).Volume() < 1e-5
    touched = pcb.translate((0, 0, BOARD_FACE-HOLD_D+.05)).val().intersect(front.val())
    assert len(touched.Solids()) == 4, 'Expected four contact patches'
    # Conservative checks using the photo and the representative LED in
    # the assembly preview. Confirm the bare contact patches on the real PCB.
    for sign in SIDES:
        light = rect(PICO_X+sign*6.65, BOARD_Y0+2.70, 1.4, 2.2, BOARD_FACE-1., BOARD_FACE)
        assert light.translate((0, -END_GAP, 0)).val().intersect(front.val()).Volume() < 1e-5
    aerial = rect(PICO_X, BOARD_TOP-3., 14.8, 6., BOARD_FACE-.15, BOARD_FACE)
    assert aerial.translate((0, -END_GAP, 0)).val().intersect(front.val()).Volume() < 1e-5
    print('Both PCB edge stops, four hold-downs and socket clearance passed')
    bearing = DEPTH - RECESS_H
    for x, y in REAR_POSTS:
        head = post(x, y, HEAD_D / 2, bearing, bearing + HEAD_H)
        shaft = post(x, y, SCREW_D / 2, bearing - SCREW_LEN, bearing)
        screw = head.union(shaft).val()
        for label, rigid in objects.items():
            assert screw.intersect(rigid.val()).Volume() < 1e-5, (x, y, label)
        assert bearing + HEAD_H < DEPTH
    # The nominal 3.0 bore matches the specified insert OD. Check axial clearance.
    for x, y in REAR_POSTS:
        insert = post(x, y, INSERT_OD/2, SEAM-INSERT_LEN, SEAM).val()
        for label, rigid in objects.items():
            if label != 'face':
                assert insert.intersect(rigid.val()).Volume() < 1e-5, (x, y, label)
    print('M2x5 engagement', round(SCREW_LEN - BACK_BOSS + RECESS_H, 2), 'mm')


def build():
    front, back = housing(), rear_cover()
    loose, key, easy = [keycap(n) for n in (1, 2, 3)]
    clearance_check(front, back, [loose, key, easy])
    main = components(front, '01 Graphite - housing', 1, marks(), 0)

    def marked(cap):
        return components(cap, '02 Porcelain - key', 2, [('01 Graphite - swap', arrows(), 1)],
                          KEY_LIFT)

    button = marked(key)
    cover = single('01 Graphite - rear panel', back)

    # Actual mating sections, including the PCB end supports and USB sill.
    left = rect(-18., 0, 47., H+4, -2, DEPTH+1)
    right = rect(22., 0, 36.4, H+4, -2, DEPTH+1)
    rf, rb = front.intersect(right), back.intersect(right)
    corner = rect(22, 29, 36.4, 22, -2, DEPTH+1)
    lf, lb = front.intersect(left), back.intersect(left)
    kp, kb = front.intersect(corner), back.intersect(corner)
    gauge, test_cover = hardware_coupon()
    pieces = [('01_Face', front, True), ('02_Back', back, False), ('03_Key', key, True),
              ('Alt_Loose', loose, True), ('Alt_Clearance', easy, True),
              ('Test_TFT_face', lf, True), ('Test_TFT_back', lb, False),
              ('Test_Pico_face', rf, True), ('Test_Pico_back', rb, False),
              ('Test_Switch_face', kp, True),
              ('Test_Switch_back', kb, False), ('Test_M2', gauge, True),
              ('Test_M2_lid', test_cover, False)]
    for name, part, flip in pieces:
        assert part.val().isValid(), name
        write_stl(name, part, flip)

    layout('Backplate.3mf', [('Rear tray', cover, 128, 128, False)])
    layout('TFT_check.3mf', [
        ('Window half', single('TFT front', lf), 99, 128, True),
        ('Mounting half', single('TFT rear', lb), 157, 128, False)])
    layout('Pico_check.3mf', [
        ('Pico front', single('Bezel and hold downs', rf), 99, 128, True),
        ('Pico back', single('Board stops and seats', rb), 157, 128, False),
        ('B Standard', single('B - standard', key), 128, 181, True)])
    layout('M2_gauge.3mf', [
        ('M2 inserts - 1 / 2 / 3 dots', single('Heat-set coupon', gauge), 128, 137, True),
        ('M2x5 screw seating', single('Socket head gauge', test_cover), 128, 118, False)])
    layout('Switch_5p5.3mf', [
        ('Switch face', single('Front corner', kp), 102, 143, True),
        ('Switch seat', single('Back corner', kb), 154, 143, False),
        ('A Loose', single('A - recessed pad', loose), 96, 114, True),
        ('B Normal', single('B - normal', key), 128, 114, True),
        ('C Wider clearance', single('C - thinner pins', easy), 160, 114, True)])
    layout('Keys_Graphite.3mf', [
        ('A Loose', marked(loose), 96, 128, True),
        ('B Normal', button, 128, 128, True),
        ('C Wider clearance', marked(easy), 160, 128, True)], OUT / 'Key_options')

    def plates(face_parts, plain_front, output):
        layout('V5_Graphite.3mf', [
            ('01 Face down', face_parts, 80, 126, True),
            ('02 Rear panel', cover, 165, 126, False),
            ('03 Key', button, 128, 181, True)], output)
        layout('Fit_check.3mf', [
            ('01 Plain face', single('Mono front', plain_front), 80, 126, True),
            ('02 Rear panel', cover, 165, 126, False),
            ('A Loose', single('A - recessed pad', loose), 96, 181, True),
            ('B Normal', single('B - normal', key), 128, 181, True),
            ('C Wider clearance', single('C - thinner pins', easy), 160, 181, True)], output)

    plates(main, front, OUT)
    for bore in BORE_TRIALS:
        if abs(bore - INSERT_BORE) < 1e-5:
            continue
        variant = housing(bore)
        variant_parts = components(variant, '01 Graphite - housing', 1, marks(), 0)
        plates(variant_parts, variant, OUT / 'Other_bores' / f'{bore:.1f}mm')

    assembly = cq.Assembly(name='DualBoot V5')
    for name, s, slot in main + cover + button:
        rgb = bytes.fromhex(COLORS[slot-1][1:])
        assembly.add(s, name=name, color=cq.Color(*[v / 255 for v in rgb]))
    assembly.export(str(CAD / 'V5.step'))
    print('Checked assembly envelopes, print orientation and mesh closure.', flush=True)


if __name__ == '__main__':
    build()
