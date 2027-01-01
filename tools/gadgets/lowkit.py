"""Gadgets the way the game's own are made: 300 to 700 triangles, stiff parts, everything laid onto one small sheet (sheet.py),
and a few pieces of real chrome. Forward is -Y, up is Z, in the game's units; the roof is at 0. (needs bpy, numpy, Pillow)"""
import math, os, tempfile
import bpy
from mathutils import Matrix, Vector
import sheet
pi, cos, sin = math.pi, math.cos, math.sin


class Part:
    """One stiff piece, on a bone of its own. `origin` is what it turns about, `parent` another part's name."""

    def __init__(self, name, origin=(0, 0, 0), parent=None):
        self.name, self.origin, self.parent, self.V, self.F, self.U, self.M = name, Vector(origin), parent, [], [], [], []

    def face(self, pts, uv, mat='kit'):
        """pts: from outside, against the clock; uv: in the sheet's pixels, down from its top"""
        i = len(self.V); self.V += [Vector(p) for p in pts]; self.F.append(tuple(range(i, i + len(pts)))); self.U.append([(u / sheet.N, 1 - v / sheet.N) for u, v in uv]); self.M.append(mat)

    def quad(self, a, b, c, d, on, mat='kit', turn=0, cut=(0, 0, 1, 1)):
        """a lower left, b lower right, c upper right, d upper left"""
        x0, y0, x1, y1 = sheet.R[on]; w, h = x1 - x0, y1 - y0
        x0, x1, y0, y1 = x0 + cut[0] * w + .6, x0 + cut[2] * w - .6, y0 + cut[1] * h + .6, y0 + cut[3] * h - .6
        uv = [(x0, y1), (x1, y1), (x1, y0), (x0, y0)]; uv = uv[turn:] + uv[:turn]
        if (Vector(a) - Vector(b)).length < 1e-5: self.face([a, c, d], [uv[0], uv[2], uv[3]], mat)
        elif (Vector(c) - Vector(d)).length < 1e-5: self.face([a, b, c], uv[:3], mat)
        else: self.face([a, b, c, d], uv, mat)

    def flat(self, pts, on, mat='kit', up=(0, 0, 1)):
        """a face with its piece of the sheet laid flat on it"""
        P = [Vector(p) for p in pts]; n = sum(((P[k] - P[0]).cross(P[(k + 1) % len(P)] - P[0]) for k in range(1, len(P) - 1)), Vector()).normalized()
        y = Vector(up) - n * n.dot(Vector(up)); y = y.normalized() if y.length > .05 else Vector((0, -1, 0)); x = y.cross(n); X, Y = [p.dot(x) for p in P], [p.dot(y) for p in P]
        x0, y0, x1, y1 = sheet.R[on]; f = lambda v, L: (v - min(L)) / max(max(L) - min(L), 1e-6)
        self.face(P, [(x0 + .6 + f(a, X) * (x1 - x0 - 1.2), y1 - .6 - f(b, Y) * (y1 - y0 - 1.2)) for a, b in zip(X, Y)], mat)

    def tube(self, at, way, prof, n=8, ends=(None, None), rot=.5, mat='kit', squash=1.0):
        """prof: (how far along, radius, what piece of the sheet is on the band to the next, from where to where along it)."""
        w = Vector(way).normalized(); up = Vector((0, 0, 1)) if abs(w.z) < .9 else Vector((0, -1, 0)); up = (up - w * w.dot(up)).normalized(); s = up.cross(w) * -1; at = Vector(at)
        ring = lambda t, r: [at + w * t + (up * cos((k + rot) * 2 * pi / n) + s * squash * sin((k + rot) * 2 * pi / n)) * r for k in range(n)]
        A = [ring(p[0], p[1]) for p in prof]
        for i in range(len(prof) - 1):
            on = prof[i][2]; u0, u1 = (prof[i][3], prof[i][4]) if len(prof[i]) > 4 else (0, 1); m = prof[i][5] if len(prof[i]) > 5 else mat
            if on is None: continue
            x0, y0, x1, y1 = sheet.R[on]; U0, U1 = x0 + .6 + u0 * (x1 - x0 - 1.2), x0 + .6 + u1 * (x1 - x0 - 1.2)
            for k in range(n):
                j = (k + 1) % n; v = lambda q: y0 + .8 + (1 - cos((q + rot) * 2 * pi / n)) / 2 * (y1 - y0 - 1.6)
                q = [A[i][k], A[i][j], A[i + 1][j], A[i + 1][k]]; uv = [(U0, v(k)), (U0, v(k + 1)), (U1, v(k + 1)), (U1, v(k))]
                if on == 'ladder': e = (k % 2) * .5; uv = [(x0 + (e + .02) * 64, y1 - 1), (x0 + (e + .48) * 64, y1 - 1), (x0 + (e + .48) * 64, y0 + 1), (x0 + (e + .02) * 64, y0 + 1)]
                if prof[i][1] < 1e-4: q, uv = q[1:], uv[1:]
                elif prof[i + 1][1] < 1e-4: q, uv = q[:3], uv[:3]
                self.face(q, uv, m)
        for e, on in zip((0, -1), ends):
            if on: self.flat(A[e][::-1] if e == 0 else A[e], *((on,) if isinstance(on, str) else on))
        return A

    def loft(self, cuts, on, ends=('port', 'port'), mats=None):
        """Outlines [(x, z) ...] at each (y, outline), from the back to the front, all of as many corners, against the clock seen from
        the front. on(i, k): what is on the k-th side between the i-th cut and the next: a piece of the sheet, or (piece, material)."""
        n = len(cuts[0][1]); A = [[Vector((x, y, z)) for x, z in o] for y, o in cuts]
        for i in range(len(A) - 1):
            for k in range(n):
                j = (k + 1) % n; w = on(i, k)
                if w is None: continue
                w = w if isinstance(w, tuple) else (w, 'kit'); self.quad(A[i][k], A[i + 1][k], A[i + 1][j], A[i][j], w[0], w[1], *w[2:])
        for e, w in zip((0, -1), ends):
            if w: self.flat(A[e][::-1] if e == 0 else A[e], *((w,) if isinstance(w, str) else w))

    def box(self, lo, hi, on, top=None, front=None, back=None, bottom='dark', mat='kit'):
        (a, b, c), (x, y, z) = lo, hi; q = lambda P, w: w and self.quad(*P, *((w, mat) if isinstance(w, str) else w))
        q([(a, y, c), (a, b, c), (a, b, z), (a, y, z)][::1], on); q([(x, b, c), (x, y, c), (x, y, z), (x, b, z)], on); q([(a, b, z), (x, b, z), (x, y, z), (a, y, z)], top or on)
        q([(a, b, c), (x, b, c), (x, b, z), (a, b, z)], front or on); q([(x, y, c), (a, y, c), (a, y, z), (x, y, z)], back or on); q([(a, y, c), (x, y, c), (x, b, c), (a, b, c)], bottom)

    def bar(self, pts, r, on='gun', n=4, mat='kit', flat=1.0, side=(1, 0, 0)):
        """a rod that bends: through pts, r thick (one, or one for each)"""
        P = [Vector(p) for p in pts]; r = r if isinstance(r, (list, tuple)) else [r] * len(P); R = []
        for i, p in enumerate(P):
            w = (P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)]).normalized(); s = Vector(side); s = (s - w * w.dot(s)).normalized(); u = w.cross(s)
            R.append([p + (s * cos((k + .5) * 2 * pi / n) * flat + u * sin((k + .5) * 2 * pi / n)) * r[i] * 1.2 for k in range(n)])
        for i in range(len(P) - 1):
            for k in range(n):
                j = (k + 1) % n; self.quad(R[i][k], R[i][j], R[i + 1][j], R[i + 1][k], on, mat, 0)
        self.flat(R[0][::-1], 'dark', mat); self.flat(R[-1], 'dark', mat)

    def ball(self, at, r, on='orb', mat='glow', n=6, up=(0, 0, 1), rows=((-.75, .66), (0, 1), (.75, .66))):
        u = Vector(up).normalized(); at = Vector(at); prof = [(-r, 0, on, 0, .3, mat)] + [(a * r, b * r, on, .3, .6, mat) for a, b in rows] + [(r, 0, on)]
        x0, y0, x1, y1 = sheet.R[on]; s = u.orthogonal().normalized(); w = u.cross(s); R = [[at + u * t + (s * cos(k * 2 * pi / n) + w * sin(k * 2 * pi / n)) * q for k in range(n)] for t, q, *_ in prof]
        uv = lambda p: (x0 + (x1 - x0) * (.5 + .44 * ((p - at).x * .8 - (p - at).y * .6) / r), y0 + (y1 - y0) * (.5 - .44 * (p - at).z / r))
        for i in range(len(R) - 1):
            for k in range(n):
                j = (k + 1) % n; q = [R[i][k], R[i][j], R[i + 1][j], R[i + 1][k]]
                q = q[1:] if i == 0 else q[:3] if i == len(R) - 2 else q; self.face(q, [uv(p) for p in q], mat)


def octo(w, h, x=0.0, z=0.0, cut=.42):
    """a box with its corners cut off, as an outline"""
    a, b = w * (1 - cut), h * (1 - cut); return [(x + p, z + q) for p, q in ((a, -h), (w, -b), (w, b), (a, h), (-a, h), (-w, b), (-w, -b), (-a, -h))]


def neck(r=.86, foot=1.02, top=.98, low=-.55, n=10, mat='kit'):
    """the ribbed post all of the game's stand on"""
    p = Part('base'); p.tube((0, 0, 0), (0, 0, 1), [(low, foot, 'ladder'), (top - .10, r, 'gun', .30, .46), (top, r * .93, 'dark')], n, (None, 'dark')); return p


def build(name, parts, points, accent, lamp=None, chrome=(.17, .19, .22), rig_parts=None, sharp=38):
    """The parts as objects on an armature, a bone each; the points as bones with nothing on them. Parts not in rig_parts (what is fired)
    stand on their own beside it."""
    col = bpy.context.scene.collection; f = os.path.join(tempfile.mkdtemp(), name + '.png'); sheet.sheet(accent, lamp).save(f); img = bpy.data.images.load(f); img.pack(); img.name = name
    M = {}
    for k in ('kit', 'glow', 'chrome'):
        m = M[k] = bpy.data.materials.new({'kit': name, 'glow': 'Glow ' + name, 'chrome': 'Chrome ' + name}[k]); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']; b.inputs['Metallic'].default_value = float(k == 'chrome'); b.inputs['Roughness'].default_value = .12 if k == 'chrome' else .6
        if k == 'chrome': b.inputs['Base Color'].default_value = (*chrome, 1); continue
        t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = img; t.interpolation = 'Closest'; m.node_tree.links.new(t.outputs[0], b.inputs['Base Color'])
        if k == 'glow': m.node_tree.links.new(t.outputs[0], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
    objs, tris = {}, {}
    for p in parts:
        me = bpy.data.meshes.new(p.name); at = {}; idx = []; V = []
        for v in p.V:
            k = tuple(round(c, 4) for c in v)
            if k not in at: at[k] = len(V); V.append(v)
            idx.append(at[k])
        F = [[idx[i] for i in q] for q in p.F]; ok = [len(set(q)) == len(q) for q in F]; me.from_pydata(V, [], [q for q, o in zip(F, ok) if o]); uv = me.uv_layers.new(name='UVMap'); i = 0
        use = [k for k in M if k in p.M]
        for k in use: me.materials.append(M[k])
        for q, u, m, o in zip(F, p.U, p.M, ok):
            if o:
                for c in u: uv.data[i].uv = c; i += 1
        for pl, m in zip(me.polygons, [m for m, o in zip(p.M, ok) if o]): pl.material_index = use.index(m)
        me.shade_smooth(); me.set_sharp_from_angle(angle=math.radians(sharp)); o = objs[p.name] = bpy.data.objects.new(p.name, me); col.objects.link(o); tris[p.name] = sum(len(q.vertices) - 2 for q in me.polygons)
        o.data.transform(Matrix.Translation(-p.origin)); o.location = p.origin
    rig_parts = rig_parts or [p.name for p in parts]; ad = bpy.data.armatures.new(name); rig = bpy.data.objects.new(name, ad); col.objects.link(rig); bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    for n, at, par in [(p.name, p.origin, p.parent) for p in parts if p.name in rig_parts] + [(n, Vector(at), par) for n, at, par in points]:
        e = ad.edit_bones.new(n); e.head = at; e.tail = Vector(at) + Vector((0, -.5, 0)); e.roll = 0
        if par: e.parent = ad.edit_bones[par]
    bpy.ops.object.mode_set(mode='OBJECT')
    for p in parts:
        o = objs[p.name]
        if p.name in rig_parts: bpy.context.view_layer.update(); w = o.matrix_world.copy(); o.parent = rig; o.parent_type = 'BONE'; o.parent_bone = p.name; bpy.context.view_layer.update(); o.matrix_world = w
        else: o.location = (0, 0, 0)
    print(name, 'triangles', tris, 'in all', sum(tris[n] for n in rig_parts)); return rig, objs

def start():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = 30


def clip(rig, name, keys):
    """keys: {bone: {'turn': [(frame, x, y, z in degrees)], 'move': [(frame, x, y, z)]}}, in the bone's own axes: x is
    to the gun's right (turning about it tips the front up), y forward, z up."""
    act = bpy.data.actions.new(name); act.use_fake_user = True
    rig.animation_data_create().action = act
    for pb in rig.pose.bones:
        pb.rotation_mode = 'XYZ'; pb.location = (0, 0, 0); pb.rotation_euler = (0, 0, 0)
    for bone, tracks in keys.items():
        pb = rig.pose.bones[bone]
        for f, *v in tracks.get('turn', []):
            pb.rotation_euler = [math.radians(a) for a in v]; pb.keyframe_insert('rotation_euler', frame=f)
        for f, *v in tracks.get('move', []):
            pb.location = v; pb.keyframe_insert('location', frame=f)


def save(rig, folder, name):
    sc = bpy.context.scene; sc.frame_start = 0
    bpy.ops.wm.save_as_mainfile(filepath=f'{folder}/{name}.blend')
    bpy.ops.export_scene.gltf(filepath=f'{folder}/{name}.glb', export_format='GLB', export_animations=True, export_animation_mode='ACTIONS',
                              export_force_sampling=True, export_optimize_animation_size=False, export_materials='EXPORT', export_yup=True, export_image_format='AUTO',
                              export_tangents=False, export_def_bones=False, export_rest_position_armature=True)
