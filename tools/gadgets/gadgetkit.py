"""Building blocks for gadgets made by script in Blender (python -m pip install bpy, or run inside Blender).

A gadget is made as the game's own twelve are: stiff parts on bones, one small texture with its light painted
in, short clips at 30 frames a second. Forward is -Y and up is Z here; the .glb is +Z forward, +Y up, which is
what the game reads (src/game/Port_Gadgets.c). See scattergun.py for one that uses it."""
import bpy, bmesh, math
from mathutils import Vector, Matrix

FPS = 30


def start():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.fps = FPS
    sc.render.engine = 'CYCLES'
    sc.cycles.samples = 48
    sc.view_settings.view_transform = 'Standard'
    return sc


class Paint:
    """Colours by name; each becomes a material whose worn edges, grime and shade are baked into the texture."""

    def __init__(self, colours, glow=()):
        self.colours, self.glow, self.mats = colours, set(glow), {}

    def mat(self, name):
        if name in self.mats:
            return self.mats[name]
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        N, L = m.node_tree.nodes, m.node_tree.links
        N.clear()
        out, em = N.new('ShaderNodeOutputMaterial'), N.new('ShaderNodeEmission')
        L.new(em.outputs[0], out.inputs[0])
        if name in self.glow:
            em.inputs[0].default_value = (*self.colours[name], 1)
        else:
            ao = N.new('ShaderNodeAmbientOcclusion'); ao.inputs['Distance'].default_value = .9; ao.samples = 24
            bev = N.new('ShaderNodeBevel'); bev.inputs['Radius'].default_value = .06; bev.samples = 16
            geo, dot = N.new('ShaderNodeNewGeometry'), N.new('ShaderNodeVectorMath'); dot.operation = 'DOT_PRODUCT'
            L.new(bev.outputs[0], dot.inputs[0]); L.new(geo.outputs['Normal'], dot.inputs[1])
            edge = self._range(N, .995, .90, 0, 1); L.new(dot.outputs['Value'], edge.inputs[0])
            tc, no = N.new('ShaderNodeTexCoord'), N.new('ShaderNodeTexNoise')
            no.inputs['Scale'].default_value = 2.4; no.inputs['Detail'].default_value = 5; L.new(tc.outputs['Object'], no.inputs[0])
            sep = N.new('ShaderNodeSeparateXYZ'); L.new(geo.outputs['Normal'], sep.inputs[0])
            top = self._range(N, -1, 1, .55, 1.12); L.new(sep.outputs[2], top.inputs[0])
            dark = self._range(N, 0, 1, .25, 1); L.new(ao.outputs['AO'], dark.inputs[0])
            grime = self._range(N, .35, .65, .74, 1.08); L.new(no.outputs[0], grime.inputs[0])
            wear, a, b = self._mul(N, L, edge, no), self._mul(N, L, dark, top), None
            b = self._mul(N, L, a, grime)
            mix = N.new('ShaderNodeMixRGB'); mix.inputs[1].default_value = (*self.colours[name], 1); mix.inputs[2].default_value = (.80, .82, .86, 1)
            L.new(wear.outputs[0], mix.inputs[0])
            sc = N.new('ShaderNodeVectorMath'); sc.operation = 'SCALE'; L.new(mix.outputs[0], sc.inputs[0]); L.new(b.outputs[0], sc.inputs['Scale'])
            L.new(sc.outputs[0], em.inputs[0])
        self.mats[name] = m
        return m

    @staticmethod
    def _range(N, a, b, c, d):
        n = N.new('ShaderNodeMapRange')
        for i, v in enumerate((a, b, c, d)):
            n.inputs[i + 1].default_value = v
        return n

    @staticmethod
    def _mul(N, L, a, b):
        n = N.new('ShaderNodeMath'); n.operation = 'MULTIPLY'
        L.new(a.outputs[0], n.inputs[0]); L.new(b.outputs[0], n.inputs[1])
        return n


class Part:
    """One stiff piece. `parent` is another part's name; `origin` is what it turns about."""

    def __init__(self, name, origin=(0, 0, 0), parent=None):
        self.name, self.origin, self.parent, self.bm, self.mats = name, Vector(origin), parent, bmesh.new(), []

    def _m(self, m, k=0):
        m = m if isinstance(m, str) else m[k % len(m)]
        if m not in self.mats:
            self.mats.append(m)
        return self.mats.index(m)

    def lathe(self, prof, seg, axis, at=(0, 0, 0), rot=0.0, squash=1.0):
        """prof: (along the axis, radius, colour of the band to the next one)."""
        ax = Vector(axis).normalized(); u = ax.orthogonal().normalized(); v = ax.cross(u); at = Vector(at); R = []
        for t, r, _ in prof:
            R.append([self.bm.verts.new(at + ax * t + (u * math.cos(rot + 2 * math.pi * k / seg) + v * squash * math.sin(rot + 2 * math.pi * k / seg)) * r)
                      for k in range(seg)] if r > 1e-4 else [self.bm.verts.new(at + ax * t)])
        for (a, b), (_, _, m) in zip(zip(R, R[1:]), prof):
            for k in range(seg):
                q = list(dict.fromkeys([a[k % len(a)], a[(k + 1) % len(a)], b[(k + 1) % len(b)], b[k % len(b)]]))
                if len(q) > 2:
                    self.bm.faces.new(q).material_index = self._m(m, k)
        return self

    def prism(self, pts, x0, x1, m, side=None, mtx=None, taper=1.0):
        """An outline in (y, z), thick from x0 to x1; taper narrows the x1 end about the outline's middle."""
        mtx = mtx or Matrix(); n = len(pts); cy, cz = sum(p[0] for p in pts) / n, sum(p[1] for p in pts) / n
        A = [self.bm.verts.new(mtx @ Vector((x0, y, z))) for y, z in pts]
        B = [self.bm.verts.new(mtx @ Vector((x1, cy + (y - cy) * taper, cz + (z - cz) * taper))) for y, z in pts]
        self.bm.faces.new(A[::-1]).material_index = self._m(m)
        self.bm.faces.new(B).material_index = self._m(m)
        for k in range(n):
            self.bm.faces.new((A[k], A[(k + 1) % n], B[(k + 1) % n], B[k])).material_index = self._m(side or m, k)
        return self

    def box(self, lo, hi, m, bevel=0.0):
        """A box with its long edges (along y) cut off by `bevel`."""
        (x0, y0, z0), (x1, y1, z1), b = lo, hi, bevel
        ring = [(x0 + b, z0), (x1 - b, z0), (x1, z0 + b), (x1, z1 - b), (x1 - b, z1), (x0 + b, z1), (x0, z1 - b), (x0, z0 + b)] if b else [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]
        A = [self.bm.verts.new((x, y0, z)) for x, z in ring]; B = [self.bm.verts.new((x, y1, z)) for x, z in ring]; n = len(ring)
        self.bm.faces.new(A[::-1]).material_index = self._m(m); self.bm.faces.new(B).material_index = self._m(m)
        for k in range(n):
            self.bm.faces.new((A[k], A[(k + 1) % n], B[(k + 1) % n], B[k])).material_index = self._m(m)
        return self


def build(name, parts, points, paint, size, rig_parts):
    """The parts as objects on an armature (a bone each), the points as bones with nothing on them, one baked texture.
    Parts not in rig_parts (what is fired, an empty shell) stand on their own beside it."""
    col = bpy.context.scene.collection
    objs = {}
    for p in parts:
        bmesh.ops.recalc_face_normals(p.bm, faces=p.bm.faces[:]); bmesh.ops.triangulate(p.bm, faces=p.bm.faces[:])
        me = bpy.data.meshes.new(p.name); p.bm.to_mesh(me); p.bm.free()
        for m in p.mats:
            me.materials.append(paint.mat(m))
        o = objs[p.name] = bpy.data.objects.new(p.name, me); col.objects.link(o)
    for o in objs.values():
        o.select_set(True)
    bpy.context.view_layer.objects.active = next(iter(objs.values()))
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(50), island_margin=.004); bpy.ops.uv.average_islands_scale(); bpy.ops.uv.pack_islands(rotate=True, margin=.004)
    bpy.ops.object.mode_set(mode='OBJECT')
    img = bpy.data.images.new(name, size, size, alpha=False)
    for m in paint.mats.values():
        n = m.node_tree.nodes.new('ShaderNodeTexImage'); n.image = img; m.node_tree.nodes.active = n
    bpy.context.scene.render.bake.margin = 3
    bpy.ops.object.bake(type='EMIT')
    img.pack()

    def final(n, glow):
        m = bpy.data.materials.new(n); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']; t = m.node_tree.nodes.new('ShaderNodeTexImage'); t.image = img
        m.node_tree.links.new(t.outputs[0], b.inputs['Base Color']); b.inputs['Roughness'].default_value = .45; b.inputs['Metallic'].default_value = 0
        if glow:                        # the game draws these at full brightness, day or night
            m.node_tree.links.new(t.outputs[0], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
        return m
    solid, glow = final(name, False), final(name + ' glow', True)
    for o in objs.values():
        lit = [m.name in paint.glow for m in o.data.materials]; which = [int(lit[f.material_index]) for f in o.data.polygons]
        o.data.materials.clear()
        use = [k for k in (0, 1) if k in which]
        for k in use:
            o.data.materials.append((solid, glow)[k])
        for f, k in zip(o.data.polygons, which):
            f.material_index = use.index(k)
    ad = bpy.data.armatures.new(name); rig = bpy.data.objects.new(name, ad); col.objects.link(rig)
    bpy.context.view_layer.objects.active = rig; bpy.ops.object.mode_set(mode='EDIT')
    bones = [(p.name, p.origin, p.parent) for p in parts if p.name in rig_parts] + [(n, Vector(at), par) for n, at, par in points]
    for n, at, par in bones:
        e = ad.edit_bones.new(n); e.head = at; e.tail = at + Vector((0, -.5, 0)); e.roll = 0
        if par:
            e.parent = ad.edit_bones[par]
    bpy.ops.object.mode_set(mode='OBJECT')
    for p in parts:
        o = objs[p.name]
        if p.name in rig_parts:
            w = o.matrix_world.copy(); o.parent = rig; o.parent_type = 'BONE'; o.parent_bone = p.name
            bpy.context.view_layer.update(); o.matrix_world = w
        else:                           # its own middle is its origin
            o.data.transform(Matrix.Translation(-p.origin))
    print(name, 'triangles', {n: len(o.data.polygons) for n, o in objs.items()}, 'in all', sum(len(objs[n].data.polygons) for n in rig_parts))
    return rig, objs


def clip(rig, name, keys):
    """keys: {bone: {'turn': [(frame, x, y, z in degrees)], 'move': [(frame, x, y, z)]}}, in the bone's own axes: x is
    to the gun's right (turning about it tips the front up), y forward, z up."""
    act = bpy.data.actions.new(name); act.use_fake_user = True
    rig.animation_data_create().action = act
    last = 0
    for pb in rig.pose.bones:
        pb.rotation_mode = 'XYZ'; pb.location = (0, 0, 0); pb.rotation_euler = (0, 0, 0)
    for bone, tracks in keys.items():
        pb = rig.pose.bones[bone]
        for f, *v in tracks.get('turn', []):
            pb.rotation_euler = [math.radians(a) for a in v]; pb.keyframe_insert('rotation_euler', frame=f); last = max(last, f)
        for f, *v in tracks.get('move', []):
            pb.location = v; pb.keyframe_insert('location', frame=f); last = max(last, f)
    return last


def save(rig, folder, name):
    sc = bpy.context.scene; sc.frame_start = 0
    bpy.ops.wm.save_as_mainfile(filepath=f'{folder}/{name}.blend')
    bpy.ops.export_scene.gltf(filepath=f'{folder}/{name}.glb', export_format='GLB', export_animations=True, export_animation_mode='ACTIONS',
                              export_force_sampling=True, export_optimize_animation_size=False, export_materials='EXPORT', export_yup=True, export_image_format='AUTO',
                              export_tangents=False, export_def_bones=False, export_rest_position_armature=True)
