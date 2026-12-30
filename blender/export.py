"""Writes what is in Blender as a filmray scene. Blender only says where everything is; filmray draws it.

    blender -b my.blend -P blender/export.py -- out/my/scene                        the scene's own frames
    blender -b my.blend -P blender/export.py -- out/my/scene --frames 1-90          only these
    blender -b -P blender/export.py -- out/chair/scene --model chair.glb            a model file (.glb .gltf .obj .fbx .stl .ply .usd) on a turntable
                                                    [--seconds 8] [--size 1080x1920] [--fps 30] [--look plain] [--sky studio]
Then:  filmray out/my/scene out/my/pictures

What comes along: meshes, curves, text, copies (instances, geometry nodes, particles), armatures, shape keys and anything else that bends a mesh; the
camera; sun, point, spot and area lights; colour, metal, roughness, glow and see-through from the Principled shader, with a picture for the colour; the
world's colour or picture. What doesn't: other shader nodes (it says so), smoke, hair, lens blur.
"""
import bpy, json, math, os, shutil, sys, time
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import filmray

words = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
def option(name, otherwise=None):
    if name not in words: return otherwise
    i = words.index(name); v = words[i + 1]; del words[i:i + 2]; return v
model, seconds, size, fps, look, sky, frames = (option("--" + n) for n in ("model", "seconds", "size", "fps", "look", "sky", "frames"))
if len(words) != 1: sys.exit("say where to: blender -b my.blend -P blender/export.py -- out/my/scene")
out = Path(words[0]); began = time.time(); told = set()
def say(text):
    if text not in told: told.add(text); print("filmray:", text)

# ---- a model file on a turntable: put it on the ground, one turn, a camera that sees all of it

if model:
    bpy.ops.wm.read_factory_settings(use_empty=True); end = Path(model).suffix.lower(); path = str(Path(model).resolve())
    opens = {".glb": "import_scene.gltf", ".gltf": "import_scene.gltf", ".fbx": "import_scene.fbx", ".obj": "wm.obj_import", ".stl": "wm.stl_import", ".ply": "wm.ply_import", ".usd": "wm.usd_import", ".usda": "wm.usd_import", ".usdc": "wm.usd_import", ".usdz": "wm.usd_import"}
    if end not in opens: sys.exit(f"{end} files: open it in Blender yourself, save it as a .blend and give me that")
    group, name = opens[end].split("."); getattr(getattr(bpy.ops, group), name)(filepath=path)

scene = bpy.context.scene
if fps: scene.render.fps = int(fps); scene.render.fps_base = 1
rate = scene.render.fps / scene.render.fps_base
if frames: a, b = (int(v) for v in (frames.split("-") + [frames])[:2]); numbers = list(range(a, b + 1))
elif model: numbers = list(range(1, max(2, round(float(seconds or 8) * rate)) + 1))
else: numbers = list(range(scene.frame_start, scene.frame_end + 1, scene.frame_step))
width, height = (int(v) for v in size.split("x")) if size else (1080, 1920) if model else (scene.render.resolution_x * scene.render.resolution_percentage // 100, scene.render.resolution_y * scene.render.resolution_percentage // 100)
n = len(numbers)
film = filmray.Film(out, size=(width, height), fps=rate, frames=n, look=look or "plain", sky=sky or ("studio" if model else "day")); film.scene = out
shutil.rmtree(film.folder / "scene", ignore_errors=True); out.mkdir(parents=True, exist_ok=True)

# ---- materials

def socket(node, *names):
    for name in names:
        s = node.inputs.get(name)
        if s is not None: return s
def source(s):      # the node behind a socket, through whatever only passes it on
    while s is not None and s.is_linked:
        node = s.links[0].from_node
        if node.type in ("REROUTE", "GAMMA", "BRIGHTCONTRAST", "HUE_SAT", "CURVE_RGB"): s = node.inputs.get("Color") or node.inputs[0]; continue
        return node
def number(s, otherwise):
    if s is None: return otherwise
    if s.is_linked: return None
    v = s.default_value; return float(v) if not hasattr(v, "__len__") else [float(x) for x in v][:3]
def written(image, to, kind):      # an image as a new file, wherever it comes from
    w, h = image.size
    if not w: say(f'the picture "{image.name}" can\'t be found: {image.filepath}'); w = h = 1; px = np.array([.8, .1, .8, 1], "f4")
    else: px = np.empty(w * h * 4, "f4"); image.pixels.foreach_get(px)
    if kind == "HDR":      # Radiance's format: three amounts and one power of two for each dot. (Blender's own way of saving it changes the colours)
        c = np.maximum(px.reshape(h, w, 4)[::-1, :, :3], 0); top = c.max(2); e = np.where(top > 1e-30, np.floor(np.log2(np.maximum(top, 1e-30))) + 1, -128); dots = np.zeros((h, w, 4), "u1")
        dots[..., :3] = np.clip(c * (256 / 2.0 ** e)[..., None], 0, 255); dots[..., 3] = np.where(top > 1e-30, e + 128, 0)
        Path(to).write_bytes(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {h} +X {w}\n".encode() + dots.tobytes()); return
    if image.is_float: p = px.reshape(-1, 4); p[:, :3] = np.where(p[:, :3] <= .0031308, p[:, :3] * 12.92, 1.055 * np.maximum(p[:, :3], .0031308) ** (1 / 2.4) - .055); np.clip(px, 0, 1, out=px)
    new = bpy.data.images.new("filmray", w, h, alpha=True); new.pixels.foreach_set(px); new.filepath_raw = str(to); new.file_format = kind; new.save(); bpy.data.images.remove(new)
def saved(image):
    path = Path(bpy.path.abspath(image.filepath_from_user())) if image.filepath else None; name = "".join(c if c.isalnum() else "_" for c in Path(image.name).stem)
    if path and path.is_file() and path.suffix.lower() in (".png", ".jpg", ".jpeg", ".tga", ".bmp"): to = out / (name + path.suffix.lower()); shutil.copy(path, to)
    else: to = out / (name + ".png"); written(image, to, "PNG")
    return to.name
materials, painted = {}, {}      # painted: whose colour comes from the mesh's own colours
def material(m):
    key = m.name_full if m else ""
    if key in materials: return materials[key]
    e = dict(name=key or "nothing", color=[.8, .8, .8], metal=0, rough=.5, solid=1)
    node = next((x for x in m.node_tree.nodes if x.type == "BSDF_PRINCIPLED"), None) if m and m.node_tree else None
    if m and node is None:
        shine = next((x for x in m.node_tree.nodes if x.type == "EMISSION"), None) if m.node_tree else None
        if shine: e["color"] = [0, 0, 0]; e["glow"] = [v * (number(shine.inputs["Strength"], 1) or 1) for v in number(shine.inputs["Color"], [1, 1, 1]) or [1, 1, 1]]
        else: e["color"] = list(m.diffuse_color)[:3]; e["metal"] = m.metallic; e["rough"] = m.roughness; say(f'the material "{key}" has no Principled shader: I take its viewport colour')
    if node:
        s = node.inputs["Base Color"]; from_ = source(s)
        if from_ is None: e["color"] = number(s, [.8, .8, .8])
        elif from_.type == "TEX_IMAGE" and from_.image: e["color"] = [1, 1, 1]; e["picture"] = saved(from_.image)
        elif from_.type in ("VERTEX_COLOR", "ATTRIBUTE"): e["color"] = [1, 1, 1]; painted[key] = from_.layer_name if from_.type == "VERTEX_COLOR" else from_.attribute_name
        else: e["color"] = list(m.diffuse_color)[:3]; say(f'the colour of "{key}" comes from the node "{from_.name}", which I can\'t read: I take its viewport colour. Bake it into a picture for the real one')
        for name, to, plain in (("Metallic", "metal", 0), ("Roughness", "rough", .5), ("Alpha", "solid", 1)):
            v = number(socket(node, name), plain)
            if v is None and not (to == "solid" and "picture" in e): say(f'"{name}" of "{key}" comes from a node: I take {plain}')
            e[to] = plain if v is None else v
        through = number(socket(node, "Transmission Weight", "Transmission"), 0)
        if through and through > .5: e["solid"] = min(e["solid"], .25); say(f'"{key}" is glass: filmray only makes it see-through, without bending the light')
        glow = number(socket(node, "Emission Strength"), 0) or 0; c = number(socket(node, "Emission Color", "Emission"), [1, 1, 1]) or [1, 1, 1]
        if glow > 0 and max(c) > 0: e["glow"] = [v * glow for v in c]
    film.film["materials"].append(e); materials[key] = e["name"]; return e["name"]

# ---- shapes

def shape(me, mats):
    """The points of an evaluated mesh, with sharp edges and the seams of its pictures as double points."""
    me.calc_loop_triangles(); tris = len(me.loop_triangles)
    if not tris: return None
    co = np.empty(len(me.vertices) * 3, "f4"); me.vertices.foreach_get("co", co); co = co.reshape(-1, 3)
    loops = np.empty(tris * 3, "i4"); me.loop_triangles.foreach_get("loops", loops); v = np.empty(len(me.loops), "i4"); me.loops.foreach_get("vertex_index", v)
    normal = np.empty(len(me.loops) * 3, "f4"); me.corner_normals.foreach_get("vector", normal); normal = normal.reshape(-1, 3)
    which = np.empty(tris, "i4"); me.loop_triangles.foreach_get("material_index", which)
    uv = None
    if me.uv_layers.active: uv = np.empty(len(me.loops) * 2, "f4"); me.uv_layers.active.uv.foreach_get("vector", uv); uv = uv.reshape(-1, 2)
    names = [material(m) for m in mats] or [material(None)]      # first: this also finds out which of them take the mesh's own colours
    colors = None; layer = next((painted[m.name_full] for m in mats if m and m.name_full in painted), None)
    if layer is not None:
        a = me.color_attributes.get(layer) or me.color_attributes.active_color
        if a: c = np.empty(len(a.data) * 4, "f4"); a.data.foreach_get("color", c); c = c.reshape(-1, 4)[:, :3]; colors = c if a.domain == "CORNER" else c[v]
    key = [v[:, None].astype("i8"), np.round(normal * 300).astype("i8")] + ([np.round(uv * 8192).astype("i8")] if uv is not None else []) + ([np.round(colors * 255).astype("i8")] if colors is not None else [])
    _, first, back = np.unique(np.concatenate(key, 1), axis=0, return_index=True, return_inverse=True); back = back.ravel()
    return dict(points=co[v[first]], triangles=back[loops].reshape(-1, 3), normals=normal[first], uv=None if uv is None else uv[first], colors=None if colors is None else colors[first],
                materials=[names[min(max(i, 0), len(names) - 1)] for i in which], vertex=v[first], loop=first, count=(len(me.vertices), len(me.loops)))

BENDS = {"ARMATURE", "CAST", "CURVE", "DISPLACE", "HOOK", "LAPLACIANDEFORM", "LATTICE", "MESH_DEFORM", "SHRINKWRAP", "SIMPLE_DEFORM", "SMOOTH", "SURFACE_DEFORM", "WARP", "WAVE", "CLOTH", "SOFT_BODY", "NODES", "MESH_CACHE", "MESH_SEQUENCE_CACHE", "OCEAN", "FLUID", "DYNAMIC_PAINT", "BUILD", "EXPLODE"}
def may_change(o):
    d = o.data
    return any(m.type in BENDS for m in o.modifiers) or bool(getattr(d, "shape_keys", None)) or bool(getattr(d, "animation_data", None)) or any(c.type == "HOOK" for c in o.modifiers) or o.type in ("META",)

parts, made = {}, {}      # parts: every thing we have seen, by who it is. made: shapes, by the data they come from
def visit(i, deps):
    for inst in deps.object_instances:
        o = inst.object
        if not (inst.show_self or inst.is_instance) or o.type not in ("MESH", "CURVE", "SURFACE", "FONT", "META"): continue
        root = inst.parent if inst.is_instance else o
        if root and root.original.hide_render or o.original.hide_render: continue
        who = (o.name_full, tuple(inst.persistent_id) if inst.is_instance else (), root.name_full if inst.is_instance else "")
        p = parts.get(who); changes = may_change(o.original)
        if p is None:
            key = (o.name_full,) if changes or inst.is_instance else (o.data.name_full, tuple(s.material.name_full if s.material else "" for s in o.material_slots), tuple(m.name for m in o.modifiers) and o.name_full)
            if key not in made:
                me = o.to_mesh(); made[key] = shape(me, [s.material for s in o.material_slots]) if me else None; o.to_mesh_clear()
                if made[key]: made[key]["name"] = f"{o.data.name_full if o.data else o.name_full} {len(made)}"
            if made[key] is None: continue
            p = parts[who] = dict(shape=made[key], at=np.zeros((n, 3, 4)), there=np.zeros(n, bool), name=o.name_full, sees=dict(camera=o.visible_camera, shadow=o.visible_shadow, mirror=o.visible_glossy))
        p["at"][i] = np.array(inst.matrix_world)[:3]; p["there"][i] = True; s = p["shape"]
        if not changes or s.get("seen") == i: continue
        s["seen"] = i; me = o.to_mesh()      # does it still have the same shape as in the first frame?
        if (len(me.vertices), len(me.loops)) != s["count"]:
            o.to_mesh_clear(); say(f'"{o.name_full}" gets more or fewer points on its way (frame {numbers[i]}): filmray needs the same points all the time. It keeps its last shape'); continue
        co = np.empty(len(me.vertices) * 3, "f4"); me.vertices.foreach_get("co", co); co = co.reshape(-1, 3)[s["vertex"]]
        if "bends" not in s and np.abs(co - s["points"]).max(initial=0) > 1e-6 * (1 + np.abs(co).max(initial=0)):
            s["bends"] = np.broadcast_to(s["points"], (n,) + s["points"].shape).astype("f4").copy(); s["turns"] = np.broadcast_to(s["normals"], (n,) + s["normals"].shape).astype("f4").copy()
        if "bends" in s:
            normal = np.empty(len(me.loops) * 3, "f4"); me.corner_normals.foreach_get("vector", normal)
            s["bends"][i:] = co; s["turns"][i:] = normal.reshape(-1, 3)[s["loop"]]
        o.to_mesh_clear()

# ---- the camera and the lights

def field(cam):      # degrees from the bottom of the picture to its top
    f = cam.data.view_frame(scene=scene); top = max(v.y for v in f); low = min(v.y for v in f)
    if cam.data.type == "ORTHO": say("the camera has no perspective (orthographic): I use a very long lens instead"); return 5
    if abs(top + low) > 1e-4 or cam.data.shift_x: say("the camera's lens is shifted: filmray looks straight ahead")
    return math.degrees(2 * math.atan((top - low) / 2 / -f[0].z))

if model:
    deps = bpy.context.evaluated_depsgraph_get(); corners = []
    for inst in deps.object_instances:
        if inst.object.type in ("MESH", "CURVE", "SURFACE", "FONT", "META"): b = np.array(inst.object.bound_box); m = np.array(inst.matrix_world); corners.append(b @ m[:3, :3].T + m[:3, 3])
    if not corners: sys.exit(f"there is nothing to see in {model}")
    c = np.concatenate(corners); low, high = c.min(0), c.max(0); middle = (low + high) / 2; r = np.linalg.norm(high - low) / 2; view = 34.0
    wide = 2 * math.atan(math.tan(math.radians(view / 2)) * width / height); far = max(np.hypot(*(high - low)[:2]) / 2 / math.sin(min(wide, math.radians(view)) / 2), r / math.sin(math.radians(view) / 2)) * 1.08

began_export = time.time(); eye = np.zeros((n, 3, 4)); fov = np.zeros(n); suns, lamps = {}, {}
for i, f in enumerate(numbers):
    scene.frame_set(f); deps = bpy.context.evaluated_depsgraph_get(); visit(i, deps)
    if model:
        a = 2 * math.pi * i / n - .6; eye[i] = filmray.looking(middle + far * np.array([math.sin(a) * .95, -math.cos(a) * .95, .31]), middle); fov[i] = view; continue
    cam = scene.camera
    if cam is None: sys.exit("the scene has no camera")
    m = np.array(cam.evaluated_get(deps).matrix_world)[:3]; m[:, :3] = filmray.unit(m[:, :3].T).T; eye[i] = m; fov[i] = field(cam.evaluated_get(deps))
    for inst in deps.object_instances:
        o = inst.object
        if o.type != "LIGHT" or o.original.hide_render: continue
        l = o.data; m = np.array(inst.matrix_world); c = np.array(l.color) * l.energy * 2 ** getattr(l, "exposure", 0); who = (o.name_full, tuple(inst.persistent_id) if inst.is_instance else ())
        if l.type == "SUN": suns.setdefault(who, dict(way=np.zeros((n, 6)), wide=math.degrees(l.angle)))["way"][i] = [*filmray.unit(m[:3, 2]), *c]
        else:
            e = lamps.setdefault(who, dict(way=np.zeros((n, 6)), light=l, aim=-m[:3, 2], size=l.shadow_soft_size if l.type != "AREA" else (l.size + (l.size_y if l.shape in ("RECTANGLE", "ELLIPSE") else l.size)) / 4))
            e["way"][i] = [*m[:3, 3], *c]

# ---- writing it down

if model:      # something to stand on
    film.mesh("floor", *filmray.lathe([(0, 0), (.5, 0), (1, 0)], 96), material=film.material("floor", "#cfcac3", rough=.55)); film.thing("floor", at=filmray.place((*middle[:2], low[2] - r * .002), size=r * 300))

for p in parts.values():
    s = p["shape"]
    if "mesh" not in s:
        s["mesh"] = film.mesh(f"mesh{len(film.film['meshes'])}", s["points"], s["triangles"], normals=s["normals"], uv=s["uv"], colors=s["colors"], materials=s["materials"])
        film.film["meshes"][-1]["about"] = s["name"]
    there = np.flatnonzero(p["there"]); at = p["at"]
    if len(there) < n: at[~p["there"]] = at[there[0]]
    runs = [None] if len(there) == n else [(int(r[0]), int(r[-1])) for r in np.split(there, np.flatnonzero(np.diff(there) > 1) + 1)]
    still = np.abs(at - at[0]).max() < 1e-7 * (1 + np.abs(at[0]).max())
    for run in runs: film.thing(s["mesh"], p["name"], at=at[0] if still else at, bends=s.get("bends"), bend_normals=filmray.unit(s["turns"]) if "turns" in s else None, frames=run, **p["sees"])
film.camera(eye, fov=fov)
if suns:
    main = max(suns.values(), key=lambda s: s["way"][:, 3:].max())
    if len(suns) > 1: say("filmray has one sun: I take the brightest")
    w = main["way"]; first = w[np.flatnonzero(w[:, 3:].max(1) > 0)[0]] if w[:, 3:].max() > 0 else w[0]; top = max(first[3:].max(), 1e-9)
    film.film["sun"] = {"from": first[:3].tolist(), "color": (first[3:] / top).tolist(), "strength": float(top), "wide": main["wide"]}
    if np.ptp(w, 0).max() > 1e-6: film.film["sun"]["moves"] = film._array("sun", w)
elif not model: film.film["sun"] = {"strength": 0}
for e in lamps.values():
    w, l = e["way"], e["light"]; top = max(w[:, 3:].max(), 1e-9); j = dict(at=w[0, :3].tolist(), color=(w[0, 3:] / top).tolist(), watts=float(top), radius=max(float(e["size"]), 1e-3))
    if l.type == "SPOT": j.update(aim=e["aim"].tolist(), angle=math.degrees(l.spot_size), soft=l.spot_blend)
    if l.type == "AREA": j.update(aim=e["aim"].tolist(), angle=180, flat=True)
    if np.ptp(w, 0).max() > 1e-6: j["moves"] = film._array(f"lamp{len(film.film['lamps'])}", w)
    film.film["lamps"].append(j)
if not model and not sky:
    w = scene.world; tree = w.node_tree if w and w.node_tree else None; back = next((x for x in tree.nodes if x.type == "BACKGROUND"), None) if tree else None
    if back:
        power = number(back.inputs["Strength"], 1) or 1; from_ = source(back.inputs["Color"])
        if from_ is None: c = [v * power for v in number(back.inputs["Color"], [.05] * 3)]; film.film["sky"] = {"bands": [[-90, c], [90, c]]}
        elif from_.type == "TEX_ENVIRONMENT" and from_.image:
            written(from_.image, out / "sky.hdr", "HDR"); film.film["sky"] = {"picture": "sky.hdr", "strength": power}
        else: say(f'the world\'s colour comes from the node "{from_.name}", which I can\'t read: I use the sky "day"')
    elif w: c = list(w.color); film.film["sky"] = {"bands": [[-90, c], [90, c]]}
(out / "film.json").write_text(json.dumps(film.film, indent=1))
print(f"filmray: {len(film.film['things'])} things, {len(film.film['meshes'])} meshes, {len(film.film['materials'])} materials, {n} frames, written to {out} in {time.time() - began:.1f} s")
