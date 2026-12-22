"""Generate the Signal Exchange paper recorder. Run with Blender --background --factory-startup --python."""
import importlib.util
from math import exp, sin
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("workshop", ROOT / "scripts/export-pressure-transfer-glb.py")
workshop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(workshop)


def recorder():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    m = workshop.material
    body = m("Baked sage enamel", (.13, .205, .18), .53, .14)
    case = m("Charcoal phenolic", (.025, .038, .034), .60)
    paper = m("Buff chart stock", (.78, .68, .47), .89)
    rule = m("Muted chart ruling", (.44, .36, .23), .95)
    steel = m("Roller steel", (.32, .35, .32), .47, .62)
    brass = m("Oxidized brass", (.39, .24, .085), .48, .55)
    inks = (m("Oxide red ink", (.36, .046, .023), .94),
            m("Blue-black ink", (.034, .075, .103), .94),
            m("Deep green ink", (.037, .145, .079), .94))
    box = workshop.bay_box
    label = lambda value, pos, size, mat: workshop.bay_label(value, pos, size, mat, "+z")

    def roller(name, a, b, radius, material):
        def blender(p):
            x, y, z = p
            return (x, -z, y)
        return workshop.rod(name, blender(a), blender(b), radius, material, 16)

    # Local +Z points into the room. The rear fixing plate is at Z=0.
    box("Folded mounting plate", (0, 0, .009), (1.07, .82, .018), steel)
    box("Pressed steel case", (0, 0, .066), (1.025, .79, .112), body, .025)
    box("Dark inner bezel", (-.062, -.026, .126), (.80, .556, .024), case, .014)
    box("Paper bed", (-.062, -.025, .143), (.733, .492, .010), paper, .003)
    label("RELAY  /  TRACE REGISTER", (0, .291, .124), .060, paper)

    def stroke(name, points, width, material, depth):
        workshop.surface_crack(name, [(x, y, depth) for x, y in points], (0, 0, 1), width, material)

    # A quiet run, then the same short disturbance on three otherwise independent channels.
    # This is fixed archive paper, not a live graph and not an interaction prompt.
    left, right = -.408, .287
    for i in range(13):
        x = left + (right-left)*i/12
        stroke("Time division", [(x, -.257), (x, .201)], .0018, rule, .149)
    for i in range(10):
        y = -.249 + .049*i
        stroke("Chart rule", [(left, y), (right, y)], .0018, rule, .149)
    for channel, (baseline, ink) in enumerate(zip((.133, -.014, -.158), inks)):
        trace = []
        for i in range(83):
            t = i/82
            quiet = .004*sin(37*t+2*channel) + .0025*sin(83*t-channel)
            spike = (.064-.008*channel)*exp(-((t-.615)/.019)**2)
            tail = .022*exp(-((t-.666)/.038)**2)*sin(120*t+channel)
            trace.append((left+(right-left)*t, baseline+quiet+spike+tail))
        stroke("Pen trace", trace, .006, ink, .150)
        label(str(channel+1), (.391, baseline-.013, .124), .059, paper)
        box("Ink legend", (.397, baseline-.037, .125), (.069, .012, .007), ink, .001)

    for x in (-.400, .285):
        box("Spool keeper", (x, -.285, .147), (.034, .051, .067), case, .004)
    roller("Paper feed roller", (-.389, -.284, .166), (.273, -.284, .166), .024, steel)
    roller("Hand-feed wheel", (.399, -.265, .118), (.399, -.265, .170), .056, brass)
    box("Feed wheel slot", (.399, -.265, .171), (.055, .008, .004), case, .001)
    for x in (-.485, .485):
        for y in (-.358, .352):
            roller("Case fixing", (x, y, .122), (x, y, .129), .012, steel)
    bpy.context.preferences.filepaths.use_file_compression = True
    workshop.OUT.mkdir(parents=True, exist_ok=True)
    workshop.export("relay_trace_recorder")


if __name__ == "__main__":
    recorder()
