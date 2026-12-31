"""What the port's gadgets can fire (assets/gadgets/fx/shots.glb): small shapes in the game's units, forward -Y in Blender.
python3 tools/gadgets/shots.py [file] (needs bpy)"""
import bpy, math, os, sys
OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../assets/gadgets/fx/shots.glb'))
bpy.ops.wm.read_factory_settings(use_empty=True)
M = {}


def mat(name, c):
    if name not in M:
        m = M[name] = bpy.data.materials.new(name); m.use_nodes = True; p = m.node_tree.nodes['Principled BSDF']
        p.inputs['Base Color'].default_value = (*c, 1); p.inputs['Metallic'].default_value = 0
    return M[name]


def turned(name, prof, mats, n=8, up=False):
    """prof: (along, radius, which material from here), forward along -Y, or up"""
    V, F, I, R = [], [], [], []
    for a, r, _ in prof:
        R.append(list(range(len(V), len(V) + (n if r > 1e-6 else 1))))
        V += [((r * math.cos(2 * math.pi * k / n), r * math.sin(2 * math.pi * k / n), a) if up else (r * math.cos(2 * math.pi * k / n), -a, r * math.sin(2 * math.pi * k / n))) for k in range(n if r > 1e-6 else 1)]
    for j in range(len(prof) - 1):
        a, b = R[j], R[j + 1]
        for k in range(n):
            q = tuple(dict.fromkeys((a[k % len(a)], a[(k + 1) % len(a)], b[(k + 1) % len(b)], b[k % len(b)])))
            if len(q) > 2:
                F.append(q); I.append(prof[j][2])
    return V, F, I, mats


def make(name, *parts):
    V, F, I, mats = [], [], [], []
    for v, f, i, m in parts:
        o = len(V); V += v; F += [tuple(q + o for q in x) for x in f]
        for x in i:
            if m[x] not in mats: mats.append(m[x])
            I.append(mats.index(m[x]))
    me = bpy.data.meshes.new(name); me.from_pydata(V, [], F); [me.materials.append(m) for m in mats]
    for p, i in zip(me.polygons, I): p.material_index = i
    import bmesh; b = bmesh.new(); b.from_mesh(me); bmesh.ops.recalc_face_normals(b, faces=b.faces); b.to_mesh(me); b.free()
    bpy.context.scene.collection.objects.link(bpy.data.objects.new(name, me))


hot, white, dark, steel, red, yellow = mat('Glow hot', (1, .55, .16)), mat('Glow white', (1, 1, 1)), mat('dark', (.02, .022, .028)), mat('steel', (.32, .35, .4)), mat('red', (.62, .02, .015)), mat('yellow', (.9, .5, .02))
make('pellet', turned('p', [(-.35, 0, 0), (0, .2, 0), (.5, 0, 0)], [hot], 5))
make('bolt', turned('b', [(-2.6, 0, 0), (-1.6, .30, 0), (1.8, .34, 0), (2.6, 0, 0)], [white], 6))
make('ball', turned('c', [(-.9, 0, 0), (-.64, .64, 0), (0, .9, 0), (.64, .64, 0), (.9, 0, 0)], [white], 10))
fins = []
for k in range(4):
    a = k * math.pi / 2 + math.pi / 4; c, s = math.cos(a), math.sin(a); P = [(.4, 2.1), (1.25, 2.75), (1.25, 2.1), (.4, .9)]; w = .05
    V = [(r * c - w * q * s, y, r * s + w * q * c) for q in (-1, 1) for r, y in P]
    fins.append((V, [(0, 1, 2, 3), (7, 6, 5, 4)] + [(i, (i + 1) % 4, (i + 1) % 4 + 4, i + 4) for i in range(4)], [0] * 6, [red]))
make('rocket', turned('r', [(-2.3, 0, 3), (-2.3, .34, 3), (-2.0, .46, 1), (1.1, .5, 2), (1.35, .5, 0), (2.3, .22, 0), (2.6, 0, 0)], [red, steel, yellow, hot], 10), *fins)
make('grenade', turned('g', [(-.95, 0, 0), (-.8, .55, 0), (-.35, .85, 1), (-.1, .9, 1), (.1, .9, 0), (.35, .85, 0), (.8, .55, 2), (1.0, .3, 2), (1.0, 0, 2)], [dark, hot, steel], 10))
make('mine', turned('m', [(0, 0, 0), (0, 1.7, 0), (.35, 2.0, 1), (.6, 1.75, 0), (.85, .9, 0), (.95, .55, 2), (1.25, .4, 2), (1.3, 0, 2)], [dark, yellow, hot], 12, True))
n = 14; V, F = [], []
for z in (-.08, .08):
    V += [((2.0 if k % 2 else 1.55) * math.cos(math.pi * k / n + (0 if k % 2 else .16)), (2.0 if k % 2 else 1.55) * math.sin(math.pi * k / n + (0 if k % 2 else .16)), z) for k in range(2 * n)]
F = [tuple(range(2 * n - 1, -1, -1)), tuple(range(2 * n, 4 * n))] + [(k, (k + 1) % (2 * n), (k + 1) % (2 * n) + 2 * n, k + 2 * n) for k in range(2 * n)]
make('saw', (V, F, [0] * len(F), [steel]), turned('h', [(-.16, 0, 0), (-.16, .6, 0), (.16, .6, 0), (.16, 0, 0)], [red], 10, True))
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_yup=True)
print(OUT, os.path.getsize(OUT), {o.name: len(o.data.polygons) for o in bpy.context.scene.objects})
