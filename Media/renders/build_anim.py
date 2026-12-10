import bpy
import math
import numpy as np
from mathutils import Vector

s = bpy.context.scene
cam = s.camera

# 16:9 framing
cam.location = (0.0, 1.0, 0.16)
cam.data.lens = 48
cam.rotation_euler = (Vector((0, 0, 0.05)) - Vector(cam.location)).to_track_quat("-Z", "Y").to_euler()

s.render.resolution_x = 1920
s.render.resolution_y = 1080
s.render.resolution_percentage = 100
s.render.fps = 24
s.frame_step = 1
s.frame_start = 1
s.frame_end = 288
s.render.engine = "CYCLES"
s.cycles.samples = 16
s.cycles.use_denoising = True

# GPU
prefs = bpy.context.preferences.addons["cycles"].preferences
prefs.compute_device_type = "OPTIX"
prefs.get_devices()
for d in prefs.devices:
    d.use = (d.type == "OPTIX")
s.cycles.device = "GPU"

bd = bpy.data.objects.get("Backdrop")
if bd:
    bd.hide_render = True

# camera + light rig for a continuous 360 orbit
rig = bpy.data.objects.new("CamRig", None)
s.collection.objects.link(rig)
rig.location = (0, 0, 0.03)
bpy.context.view_layer.update()
for name in ("C", "Key", "Fill", "Rim", "Top", "SpikeRim"):
    o = bpy.data.objects.get(name)
    if o:
        mw = o.matrix_world.copy()
        o.parent = rig
        o.matrix_parent_inverse = rig.matrix_world.inverted()
        o.matrix_world = mw
bpy.context.view_layer.update()
rig.rotation_euler = (0, 0, 0)
drv = rig.driver_add("rotation_euler", 2)
drv.driver.type = "SCRIPTED"
drv.driver.expression = "2*pi*(frame-1)/288"

# explosion pulse keyed at 0 at both ends, 1 in the middle
keys = [(1, 0.0), (49, 0.0), (120, 1.0), (168, 1.0), (240, 0.0), (288, 0.0)]

# dolly out 15% while exploded, back in for the hero pose
bpy.context.view_layer.update()
print("CAM", tuple(round(v, 3) for v in cam.matrix_world.translation), flush=True)
cam_base = cam.location.copy()
for f, fac in keys:
    cam.location = cam_base * (1.0 + 0.15 * fac)
    cam.keyframe_insert("location", frame=f)
spikes = [o for o in bpy.data.objects if o.type == "MESH" and (o.name.startswith("Spike_L") or o.name.startswith("Spike_R"))]
leds = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith("LED_S")]
glows = [o for o in bpy.data.objects if o.type == "LIGHT" and o.name.startswith("Glow_")]

mask = bpy.data.objects.get("Mask-v3")
mc = sum([mask.matrix_world @ Vector(c) for c in mask.bound_box], Vector()) / 8 if mask else Vector((0, 0, 0))

for sp in spikes:
    vs = np.array([(sp.matrix_world @ v.co)[:] for v in sp.data.vertices])
    c = vs.mean(0)
    w, V = np.linalg.eigh(np.cov((vs - c).T))
    ax = V[:, 2]
    proj = (vs - c) @ ax
    rad = np.linalg.norm((vs - c) - np.outer(proj, ax), axis=1)
    ends = []
    for e in (proj.min(), proj.max()):
        sel = np.abs(proj - e) < 0.002
        ends.append((rad[sel].max(), e))
    ends.sort(key=lambda t: -t[0])
    sb = np.abs(proj - ends[0][1]) < 0.0015
    st = np.abs(proj - ends[1][1]) < 0.0015
    bc = vs[sb].mean(0)
    tc = vs[st].mean(0)
    d = tc - bc
    d /= np.linalg.norm(d)
    base = Vector(bc)
    move_dir = Vector(d)
    print("AXIS", sp.name, tuple(round(v, 2) for v in move_dir), flush=True)
    pivot = bpy.data.objects.new("Pivot_" + sp.name, None)
    s.collection.objects.link(pivot)
    pivot.location = base
    bpy.context.view_layer.update()
    near_led = min(leds, key=lambda o: (o.location - base).length) if leds else None
    near_glow = min(glows, key=lambda o: (o.location - base).length) if glows else None
    for o in (sp, near_led, near_glow):
        if o:
            mw = o.matrix_world.copy()
            o.parent = pivot
            o.matrix_parent_inverse = pivot.matrix_world.inverted()
            o.matrix_world = mw
    for f, fac in keys:
        pivot.location = base + move_dir * (0.030 * fac)
        pivot.keyframe_insert("location", frame=f)

asm = bpy.data.objects.get("Assembly")
if asm:
    base = asm.location.copy()
    for f, fac in keys:
        asm.location = base + Vector((0, -0.06 * fac, 0))
        asm.keyframe_insert("location", frame=f)

for name, lname in (("LED_EYE_L", "EyeGlow_L"), ("LED_EYE_R", "EyeGlow_R")):
    led = bpy.data.objects.get(name)
    lo = bpy.data.objects.get(lname)
    if led:
        if lo:
            mw = lo.matrix_world.copy()
            lo.parent = led
            lo.matrix_parent_inverse = led.matrix_world.inverted()
            lo.matrix_world = mw
        base = led.location.copy()
        for f, fac in keys:
            led.location = base + Vector((0, 0.03 * fac, 0))
            led.keyframe_insert("location", frame=f)

import os
frames_dir = r"C:\Github\Echoes of Termina\Media\renders\anim_final_frames"
os.makedirs(frames_dir, exist_ok=True)
s.render.image_settings.file_format = "PNG"
s.render.filepath = os.path.join(frames_dir, "frame_")

bpy.ops.wm.save_as_mainfile(filepath=r"C:\Github\Echoes of Termina\Media\renders\hero_anim.blend", compress=True)
print("BUILT", len(spikes), "spikes", flush=True)
if os.environ.get("ANIM_TEST"):
    test_frame = int(os.environ.get("ANIM_TEST_FRAME", "121"))
    s.frame_set(test_frame)
    s.render.image_settings.file_format = "PNG"
    s.render.filepath = rf"C:\Github\Echoes of Termina\Media\renders\anim_final_test_{test_frame}.png"
    bpy.ops.render.render(write_still=True)
else:
    bpy.ops.render.render(animation=True)
print("RENDERED", flush=True)
