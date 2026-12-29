"""Makes a small Blender file with one of everything the exporter knows: blender -b -P tests/make_blend.py -- out/test.blend [out/cycles.png <frame>]
With the last two it also draws that frame with Cycles, Blender's own renderer, to compare."""
import bpy, math, sys
import numpy as np
words = sys.argv[sys.argv.index("--") + 1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
s = bpy.context.scene; s.frame_start, s.frame_end = 1, 24; s.render.fps = 24; s.render.resolution_x, s.render.resolution_y = 960, 960
D, link = bpy.data, s.collection.objects.link

def material(name, color, metal=0, rough=.5, glow=0, picture=None, solid=1):
    m = D.materials.new(name); m.use_nodes = True; b = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    b.inputs["Base Color"].default_value = (*color, 1); b.inputs["Metallic"].default_value = metal; b.inputs["Roughness"].default_value = rough; b.inputs["Alpha"].default_value = solid
    if glow: b.inputs["Emission Color"].default_value = (*color, 1); b.inputs["Emission Strength"].default_value = glow
    if picture: t = m.node_tree.nodes.new("ShaderNodeTexImage"); t.image = picture; m.node_tree.links.new(t.outputs["Color"], b.inputs["Base Color"])
    return m
def thing(name, make, at, mat, **k):
    make(**k); o = bpy.context.object; o.name = name; o.location = at; o.data.materials.clear(); o.data.materials.append(mat); return o
ops = bpy.ops.mesh

n = 256; y, x = np.mgrid[:n, :n] / n; check = ((x * 8).astype(int) + (y * 8).astype(int)) % 2; px = np.ones((n, n, 4), "f4")
px[..., :3] = np.where(check[..., None], [.75, .62, .48], [.42, .30, .24]); px[:32, :32, :3] = [.8, .1, .1]      # a red corner at u = v = 0
image = D.images.new("tiles", n, n); image.pixels.foreach_set(px.ravel()); image.pack()
thing("floor", ops.primitive_plane_add, (0, 0, 0), material("tiles", (1, 1, 1), rough=.35, picture=image), size=9)
monkey = thing("monkey", ops.primitive_monkey_add, (-1.5, .2, 1.05), material("gold", (.95, .62, .25), metal=1, rough=.25), size=1.7); m = monkey.modifiers.new("fine", "SUBSURF"); m.levels = m.render_levels = 2
for p in monkey.data.polygons: p.use_smooth = True
monkey.rotation_euler = (0, 0, -.5); monkey.keyframe_insert("rotation_euler", frame=1); monkey.rotation_euler = (0, 0, .9); monkey.keyframe_insert("rotation_euler", frame=24)
cube = thing("cube", ops.primitive_cube_add, (1.5, 1.2, .55), material("blue", (.08, .22, .62), rough=.4), size=1.1); b = cube.modifiers.new("round", "BEVEL"); b.width = .08; b.segments = 3; cube.rotation_euler = (0, 0, .5)

# a post that bends: an armature with two bones
post = thing("post", ops.primitive_cylinder_add, (0, 0, 0), material("green", (.12, .5, .22), rough=.6), radius=.16, depth=2, vertices=24, location=(0, 0, 1)); post.location = (.45, -1.0, 1)
bpy.ops.object.mode_set(mode="EDIT"); ops.select_all(action="SELECT"); ops.subdivide(number_cuts=12); bpy.ops.object.mode_set(mode="OBJECT")
bpy.ops.object.armature_add(location=(.45, -1.0, 0)); rig = bpy.context.object; bpy.ops.object.mode_set(mode="EDIT"); e = rig.data.edit_bones; low = e[0]; low.name = "low"; low.head, low.tail = (0, 0, 0), (0, 0, 1); high = e.new("high"); high.head, high.tail, high.parent = (0, 0, 1), (0, 0, 2), low; high.use_connect = True; bpy.ops.object.mode_set(mode="OBJECT")
bpy.ops.object.select_all(action="DESELECT"); post.select_set(True); rig.select_set(True); bpy.context.view_layer.objects.active = rig; bpy.ops.object.parent_set(type="ARMATURE_AUTO")
bone = rig.pose.bones["high"]; bone.rotation_mode = "XYZ"
for f, a in ((1, 0), (12, .9), (24, -.6)): bone.rotation_euler = (a, 0, 0); bone.keyframe_insert("rotation_euler", frame=f)

# a small group used five times, and something that appears half-way
group = D.collections.new("cones"); cone = thing("cone", ops.primitive_cone_add, (0, 0, .25), material("red", (.7, .10, .07), rough=.5), radius1=.16, depth=.5, vertices=32); s.collection.objects.unlink(cone); group.objects.link(cone)
for i in range(5): o = D.objects.new(f"copy{i}", None); o.instance_type = "COLLECTION"; o.instance_collection = group; o.location = (-2.6 + 1.0 * i, -2.3, 0); link(o)
late = thing("late", ops.primitive_uv_sphere_add, (2.4, -1.4, .4), material("pane", (.9, .9, .95), rough=.1, solid=.45), radius=.4); late.hide_render = True; late.keyframe_insert("hide_render", frame=1); late.hide_render = False; late.keyframe_insert("hide_render", frame=10)
bulb = thing("bulb", ops.primitive_uv_sphere_add, (2.9, .4, 1.7), material("bulb", (1, .55, .2), glow=6), radius=.12); bulb.visible_shadow = False

def light(name, kind, at, energy, color, **k):
    l = D.lights.new(name, kind); l.energy = energy; l.color = color
    for a, v in k.items(): setattr(l, a, v)
    o = D.objects.new(name, l); o.location = at; link(o); return o
light("sun", "SUN", (0, 0, 5), 2.5, (1, .93, .82), angle=.03).rotation_euler = (.75, .25, .5)
light("lamp", "POINT", (2.9, .4, 1.7), 60, (1, .6, .3), shadow_soft_size=.12)
light("spot", "SPOT", (-3.2, 2.6, 3.4), 220, (.45, .6, 1), spot_size=.7, spot_blend=.3, shadow_soft_size=.05).rotation_euler = (-.75, -.55, 0)
w = D.worlds.new("world"); s.world = w; w.use_nodes = True; w.node_tree.nodes["Background"].inputs["Color"].default_value = (.18, .24, .34, 1)
cam = D.objects.new("eye", D.cameras.new("eye")); link(cam); s.camera = cam; cam.data.lens = 40; aim = D.objects.new("aim", None); aim.location = (.1, 0, .75); link(aim); c = cam.constraints.new("TRACK_TO"); c.target = aim
for f, at in ((1, (1.2, -7.6, 3.0)), (24, (2.6, -7.0, 2.6))): cam.location = at; cam.keyframe_insert("location", frame=f)
bpy.ops.wm.save_as_mainfile(filepath=words[0])
if len(words) > 1:
    s.frame_set(int(words[2])); s.render.engine = "CYCLES"; s.cycles.samples = 48; s.cycles.use_denoising = False; s.view_settings.view_transform = "Standard"; s.render.use_motion_blur = True; s.render.filepath = words[1]; s.render.image_settings.file_format = "PNG"; bpy.ops.render.render(write_still=True)
