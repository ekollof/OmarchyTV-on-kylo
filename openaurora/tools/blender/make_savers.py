"""Generate seamless looping screensaver clips (one per theme).

Run headless from the repo root:
    blender -b --python openaurora/tools/blender/make_savers.py -- [theme_idx ...]
Defaults to all themes. Renders 854x480 @30fps, 180 frames (6 s)
EEVEE PNG sequences to /tmp/opencode/savers/wp<N>saver/####.png;
encode each all-intra (the vendor MFC decoder garbles
long-GOP/B-frame streams; same params as the intro clips):
    ffmpeg -framerate 30 -i wp<N>saver/%04d.png -c:v libx264 \
        -preset medium -profile:v high -level 4.0 \
        -pix_fmt yuv420p -crf 24 -g 1 -keyint_min 1 -bf 0 -refs 1 \
        wp<N>saver.h264
All motion is periodic over the clip length, so loops are seamless.
Palettes mirror THEMES[] in modules/ui_omarchy/ui_omarchy.c
(bg, accent, accent2, bright per theme).
"""
import math
import os
import random
import sys

import bpy

FRAMES = 180
FPS = 30
W, H = 854, 480

THEMES = [
    # name, bg, accent, accent2, bright (sRGB 0-255)
    ("last-horizon", (12, 11, 12), (181, 151, 144), (196, 216, 226), (250, 252, 251)),
    ("tokyo-night", (26, 27, 38), (122, 162, 247), (173, 142, 230), (192, 202, 245)),
    ("catppuccin", (30, 30, 46), (137, 180, 250), (245, 194, 231), (205, 214, 244)),
    ("gruvbox", (40, 40, 40), (125, 174, 163), (211, 134, 155), (212, 190, 152)),
    ("nord", (46, 52, 64), (129, 161, 193), (180, 142, 173), (216, 222, 233)),
    ("everforest", (45, 53, 59), (127, 187, 179), (214, 153, 182), (211, 198, 170)),
    ("cumulus", (25, 62, 88), (119, 186, 243), (247, 160, 211), (250, 243, 230)),
]


def lin(rgb):
    return tuple((c / 255.0) ** 2.2 for c in rgb)


def emission_mat(name, rgb, strength=1.6):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    nodes.clear()
    out = nodes.new("ShaderNodeOutputMaterial")
    emi = nodes.new("ShaderNodeEmission")
    emi.inputs["Color"].default_value = (*lin(rgb), 1.0)
    emi.inputs["Strength"].default_value = strength
    mat.node_tree.links.new(emi.outputs["Emission"], out.inputs["Surface"])
    return mat


def add_mesh(kind, name, loc, scale, mat):
    if kind == "sphere":
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=1.0, location=loc)
    elif kind == "cube":
        bpy.ops.mesh.primitive_cube_add(location=loc)
    elif kind == "torus":
        bpy.ops.mesh.primitive_torus_add(major_radius=1.0, minor_radius=0.05,
                                         major_segments=36, minor_segments=8,
                                         location=loc)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    if mat:
        obj.data.materials.append(mat)
    return obj


def bake(obj, fn):
    """Keyframes obj transform from fn(t01) -> (loc, rot_euler, scale)."""
    for f in range(1, FRAMES + 1):
        t = (f - 1) / FRAMES
        loc, rot, scl = fn(t)
        obj.location = loc
        obj.rotation_euler = rot
        if scl is not None:
            obj.scale = scl
        obj.keyframe_insert("location", frame=f)
        obj.keyframe_insert("rotation_euler", frame=f)
        if scl is not None:
            obj.keyframe_insert("scale", frame=f)


def wordmark_mesh(mat):
    """Merged-cube OMARCHY wordmark from the UI bitgrid (logo_glyph.h)."""
    here = os.path.dirname(os.path.abspath(__file__))
    header = os.path.join(here, "..", "..", "modules", "ui_omarchy",
                          "logo_glyph.h")
    rows = []
    with open(header) as f:
        text = f.read()
    block = text.split("LOGO_WORD_ROWS[] = {", 1)[1].split("};", 1)[0]
    for line in block.splitlines():
        line = line.strip().rstrip(",")
        if line.startswith('"'):
            rows.append(line.strip('"'))
    cols = max(len(r) for r in rows)
    cell = 6.4 / cols
    half = cell * 0.46
    verts, faces = [], []
    for ry, row in enumerate(rows):
        for cx, ch in enumerate(row):
            if ch != "1":
                continue
            x0 = (cx - cols / 2.0) * cell
            y0 = ((len(rows) - 1 - ry) - len(rows) / 2.0) * cell
            base = len(verts)
            for dz in (-half, half):
                for dy in (-half, half):
                    for dx in (-half, half):
                        verts.append((x0 + dx, y0 + dy, dz))
            faces += [
                (base + 0, base + 1, base + 3, base + 2),
                (base + 4, base + 6, base + 7, base + 5),
                (base + 0, base + 4, base + 5, base + 1),
                (base + 2, base + 3, base + 7, base + 6),
                (base + 0, base + 2, base + 6, base + 4),
                (base + 1, base + 5, base + 7, base + 3),
            ]
    mesh = bpy.data.meshes.new("wordmark")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new("wordmark", mesh)
    bpy.context.scene.collection.objects.link(obj)
    if mat:
        mesh.materials.append(mat)
    return obj


def build_theme(idx):
    name, bg, accent, accent2, bright = THEMES[idx]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.frame_start = 1
    scene.frame_end = FRAMES
    scene.render.fps = FPS
    scene.render.resolution_x = W
    scene.render.resolution_y = H
    scene.render.resolution_percentage = 100
    try:
        scene.render.engine = "BLENDER_EEVEE_NEXT"
    except Exception:
        scene.render.engine = "BLENDER_EEVEE"
    scene.render.image_settings.file_format = "PNG"
    outdir = f"/tmp/opencode/savers/wp{idx}saver"
    os.makedirs(outdir, exist_ok=True)
    scene.render.filepath = os.path.join(outdir, "####.png")

    world = bpy.data.worlds.new(name)
    scene.world = world
    world.use_nodes = True
    bg_node = world.node_tree.nodes["Background"]
    bg_node.inputs[0].default_value = (*lin(bg), 1.0)
    bg_node.inputs[1].default_value = 1.0

    mats = [emission_mat("accent", accent), emission_mat("accent2", accent2),
            emission_mat("bright", bright, 1.2)]
    rng = random.Random(1000 + idx)

    # Wordmark: merged cubes from the UI bitgrid, bright material,
    # gentle bob/tilt so it sits inside the scene, not pasted on.
    wm = wordmark_mesh(mats[2])
    # Face the camera (its tilt is ~78 deg): wordmark built in the
    # XY plane, so rotate X ~80 deg to stand it upright facing -Y.
    bake(wm, lambda t: ((0, 0.9, 0.85 + 0.12 * math.sin(2 * math.pi * t)),
                        (math.radians(80) + 0.04 * math.sin(4 * math.pi * t),
                         0, 0), None))

    if idx == 0:  # last-horizon: orbiting shards
        for i in range(14):
            r = 3.0 + (i % 3) * 0.9
            ph = i * (2 * math.pi / 14)
            sp = 1 + (i % 3)  # integer turns per loop: seamless
            sz = 0.16 + (i % 4) * 0.07
            o = add_mesh("sphere", f"orb{i}", (0, 0, 0), (sz, sz, sz),
                         mats[i % 3])
            bake(o, lambda t, r=r, ph=ph, sp=sp, sz=sz: (
                (r * math.cos(ph + 2 * math.pi * sp * t),
                 r * 0.55 * math.sin(ph + 2 * math.pi * sp * t),
                 0.6 * math.sin(ph * 3 + 2 * math.pi * t)),
                (0, 0, 2 * math.pi * t), None))
    elif idx == 1:  # tokyo-night: tunnel rings streaming past
        # Travel = 2 ring spacings per loop, so the alternating
        # 2-material cycle realigns at the wrap (seamless). Chain
        # extends past both frame edges (z=8+ is out of frame, far
        # rings hide behind the wordmark) so nothing pops at the wrap.
        for i in range(19):
            z0 = 4.0 - i * 2.0
            o = add_mesh("torus", f"ring{i}", (0, 0, z0), (2.6, 2.6, 1.0),
                         mats[i % 2])
            bake(o, lambda t, z0=z0: ((0, 0.2 * math.sin(2 * math.pi * t),
                                        z0 + 4.0 * t),
                                      (0, 0, 0), None))
    elif idx == 2:  # catppuccin: bobbing soft spheres
        for i in range(18):
            bx = rng.uniform(-7, 7)
            by = rng.uniform(-2.4, 2.4)
            ph = rng.uniform(0, 2 * math.pi)
            amp = rng.uniform(0.3, 0.8)
            sz = rng.uniform(0.18, 0.5)
            o = add_mesh("sphere", f"bob{i}", (bx, by, 0), (sz, sz, sz),
                         mats[i % 3])
            bake(o, lambda t, bx=bx, by=by, ph=ph, amp=amp: (
                (bx, by + amp * math.sin(2 * math.pi * (2 * t) + ph), 0),
                (0, 0, 0), None))
    elif idx == 3:  # gruvbox: falling blocks (integer wraps = seamless)
        span = 10.0
        for i in range(22):
            bx = rng.uniform(-7.5, 7.5)
            off = rng.uniform(0, span)
            sz = rng.uniform(0.12, 0.24)
            o = add_mesh("cube", f"fall{i}", (bx, 0, 0), (sz, sz, sz * 1.6),
                         mats[i % 3])
            mult = 1 + (i % 3)
            bake(o, lambda t, bx=bx, off=off, mult=mult: (
                (bx, 0, 5.0 - ((off + t * span * mult) % span)),
                (0, 0, math.pi * t * mult), None))
    elif idx == 4:  # nord: wave bars
        for i in range(12):
            y = -3.3 + i * 0.6
            o = add_mesh("cube", f"wave{i}", (0, y, 0), (8.5, 0.16, 0.16),
                         mats[i % 3])
            bake(o, lambda t, y=y, i=i: (
                (0, y, 0.45 * math.sin(2 * math.pi * (2 * t + i * 0.07))),
                (0, 0, 0), None))
    elif idx == 5:  # everforest: rising motes (integer wraps)
        span = 12.0
        for i in range(60):
            bx = rng.uniform(-8, 8)
            bz = rng.uniform(-4, 4)
            off = rng.uniform(0, span)
            sz = rng.uniform(0.04, 0.12)
            o = add_mesh("sphere", f"mote{i}", (bx, 0, bz), (sz, sz, sz),
                         mats[i % 3])
            mult = 1 + (i % 2)
            bake(o, lambda t, bx=bx, bz=bz, off=off, mult=mult: (
                (bx + 0.3 * math.sin(2 * math.pi * t + off),
                 0, -6.0 + ((off + t * span * mult) % span)),
                (0, 0, 0), None))
    else:  # cumulus: drifting cloud groups (integer wraps)
        span = 18.0
        for gi in range(5):
            base_x = -9 + gi * 3.6
            base_y = rng.uniform(-1.5, 2.2)
            base_z = rng.uniform(-1.6, 0.0)  # behind the wordmark (z~0.85)
            for k in range(3):
                sz = 0.7 + k * 0.35
                ox, oy = (k - 1) * 0.9, (k % 2) * 0.4 - 0.2
                o = add_mesh("sphere", f"cloud{gi}_{k}",
                             (base_x + ox, base_y + oy, base_z),
                             (sz, sz * 0.72, sz * 0.72), mats[(gi + k) % 3])
                mult = 1
                bake(o, lambda t, bx=base_x + ox, by=base_y + oy,
                     bz=base_z, off=base_x + 9.0: (
                    (-9.0 + ((off + t * span * mult) % span), by,
                     bz + 0.15 * math.sin(2 * math.pi * t + bx)),
                    (0, 0, 0), None))

    # Camera: fixed framing with a slow cyclic sway.
    cam_data = bpy.data.cameras.new("cam")
    cam_data.lens = 38
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam
    bake(cam, lambda t: ((0.7 * math.sin(2 * math.pi * t), -9.5,
                          3.1 + 0.35 * math.sin(4 * math.pi * t + 1.0)),
                         (math.radians(78), 0, 0), None))
    print(f"theme {idx} ({name}) scene built; rendering to {outdir}")
    bpy.ops.render.render(animation=True)
    print(f"theme {idx} ({name}) done")


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    idxs = [int(a) for a in argv] or list(range(len(THEMES)))
    for i in idxs:
        build_theme(i)


main()
