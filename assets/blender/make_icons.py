# Menu icons of the game's cars, made in Blender.
#
# HWVX-SDL's "Export models" writes this file beside the cars' models. Open it in Blender's
# Scripting tab and press the play button (Run Script): a car is loaded and lined up as in the
# game's own icons, and the "HWVX" tab at the right edge of the 3D view (N shows and hides it)
# picks another one and renders the icon to where the game looks for it.
#
# Blender 3.6 or newer.

bl_info = {
    "name": "HWVX menu icons",
    "description": "Renders the Hot Wheels: Velocity X port's cars as menu icons",
    "author": "HWVX-SDL",
    "version": (1, 0, 0),
    "blender": (3, 6, 0),
    "location": "3D view > Sidebar > HWVX",
    "category": "Render",
}

import json
import math
import os
import shutil

import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

# The folder with the models and cars.json; the export fills it in.
FOLDER = ""

SCENE = "HWVX icons"
CAR = "HWVX car"            # collections: the car loaded, and the camera and lights
STUDIO = "HWVX studio"

# How the game's own icons are taken: from the front left, 45 degrees round and 23 up, with a lens
# 30 degrees wide, 3 wide by 2 high.
ROUND, UP, WIDE = 45.0, 23.0, 30.0
SIZE = (768, 512)
MARGIN = 0.03

# Name, direction it shines from (the car faces -Y, the camera is at +X -Y), size, strength, color.
# Sizes and strengths go by the car's size.
LIGHTS = (
    ("Top light", (-0.35, 0.45, 1.0), 0.95, 520.0, (1.0, 0.94, 0.82)),
    ("Blue side light", (1.0, 0.75, 0.10), 0.9, 330.0, (0.36, 0.52, 1.0)),
    ("Front light", (0.45, -1.0, 0.45), 1.2, 110.0, (1.0, 0.97, 0.92)),
    ("Back light", (-1.0, 0.5, 0.35), 0.8, 160.0, (0.62, 0.74, 1.0)),
)


# ---- cars.json -------------------------------------------------------------------------------

_data = {}
_items = {}         # Blender needs the lists a menu shows to stay in memory


def folder():
    return FOLDER or os.path.dirname(os.path.abspath(__file__))


def data():
    """cars.json, read again when it has changed."""
    path = os.path.join(folder(), "cars.json")
    try:
        when = os.path.getmtime(path)
        if _data.get("when") != when:
            with open(path, encoding="utf-8") as f:
                _data.update(json.load(f))
            _data["when"] = when
            _items.clear()
    except (OSError, ValueError) as e:
        _data.clear()
        _items.clear()
        _data["cars"] = []
        _data["error"] = str(e)
    return _data


def cars(group):
    return [c for c in data()["cars"] if group == "all" or c["group"] == group]


def car_items(self, context):
    group = self.group
    cars_now = cars(group)
    if group not in _items:
        _items[group] = [(c["file"], c["name"], "", i) for i, c in enumerate(cars_now)] or [("", "None", "", 0)]
    return _items[group]


def chosen(props):
    """The entry the menu is on, or None."""
    for c in cars(props.group):
        if c["file"] == props.car:
            return c
    return None


def icon_path(props, car):
    """Where the game looks for this car's picture."""
    d = data()
    if car["group"] == "skin":
        if os.path.isabs(car["icon"]):      # one shipped beside the game
            return os.path.normpath(car["icon"])
        return os.path.join(d["skins"], *car["icon"].split("/"))
    if not car["icon"]:     # a mod's car: its picture is the mod's
        return os.path.join(folder(), "Icons", car["file"][:-4] + ".png")
    return os.path.join(d["texturepacks"], props.pack.strip() or "New Icons", *car["icon"].split("/"))


def keep_old(path, car):
    """The picture that was there before the first one made here."""
    old = os.path.join(folder(), "Old icons", car["file"][:-4] + ".png")
    if os.path.exists(path) and not os.path.exists(old):
        os.makedirs(os.path.dirname(old), exist_ok=True)
        shutil.copy2(path, old)


# ---- the studio ------------------------------------------------------------------------------

def collection(scene, name):
    """The scene's collection of this name, made if it isn't there."""
    for c in scene.collection.children:
        if c.name == name or c.name.startswith(name + "."):
            return c
    c = bpy.data.collections.new(name)
    scene.collection.children.link(c)
    return c


def make_world(scene):
    """What the paint and chrome mirror: a bright band above the horizon, dark below."""
    world = bpy.data.worlds.new(SCENE)
    scene.world = world
    if hasattr(world, "use_nodes") and not world.use_nodes:
        world.use_nodes = True
    nodes, links = world.node_tree.nodes, world.node_tree.links
    nodes.clear()
    where = nodes.new("ShaderNodeTexCoord")
    split = nodes.new("ShaderNodeSeparateXYZ")
    half = nodes.new("ShaderNodeMapRange")
    half.inputs["From Min"].default_value = -1.0
    ramp = nodes.new("ShaderNodeValToRGB")
    back = nodes.new("ShaderNodeBackground")
    out = nodes.new("ShaderNodeOutputWorld")
    for i, n in enumerate((where, split, half, ramp, back, out)):
        n.location = (i * 220 - 600, 0)
    links.new(where.outputs["Generated"], split.inputs[0])
    links.new(split.outputs["Z"], half.inputs["Value"])
    links.new(half.outputs["Result"], ramp.inputs["Fac"])
    links.new(ramp.outputs["Color"], back.inputs["Color"])
    links.new(back.outputs["Background"], out.inputs["Surface"])
    stops = ((0.0, (0.004, 0.005, 0.01)), (0.49, (0.02, 0.025, 0.05)), (0.56, (0.30, 0.38, 0.62)), (0.70, (0.03, 0.04, 0.08)),
             (1.0, (0.05, 0.055, 0.065)))
    ramp.color_ramp.elements[0].position, ramp.color_ramp.elements[1].position = stops[0][0], stops[-1][0]
    ramp.color_ramp.elements[0].color, ramp.color_ramp.elements[1].color = (*stops[0][1], 1), (*stops[-1][1], 1)
    for at, color in stops[1:-1]:
        ramp.color_ramp.elements.new(at).color = (*color, 1)


def has_denoiser():
    """Blender's own downloads have one; some Linux packages are built without."""
    try:
        import _cycles
        return bool(getattr(_cycles, "with_openimagedenoise", True))
    except ImportError:
        return False


def make_scene():
    """The scene of its own that the icons are made in: nothing of yours is touched."""
    scene = bpy.data.scenes.get(SCENE)
    if scene is not None:
        return scene
    scene = bpy.data.scenes.new(SCENE)
    r = scene.render
    r.engine = "CYCLES"
    r.film_transparent = True
    r.resolution_x, r.resolution_y = SIZE
    r.resolution_percentage = 100
    r.image_settings.file_format = "PNG"
    r.image_settings.color_mode = "RGBA"
    r.image_settings.color_depth = "8"
    scene.cycles.preview_samples = 32
    scene.cycles.use_denoising = has_denoiser()
    scene.cycles.samples = 96 if scene.cycles.use_denoising else 384
    scene.view_settings.view_transform = "Standard"     # colors as they are in the textures
    make_world(scene)

    studio = collection(scene, STUDIO)
    cam = bpy.data.objects.new("Icon camera", bpy.data.cameras.new("Icon camera"))
    cam.data.sensor_width = 36.0
    cam.data.angle = math.radians(WIDE)
    a, e = math.radians(ROUND), math.radians(UP)
    toward = Vector((math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)))
    cam.rotation_euler = toward.to_track_quat("Z", "Y").to_euler()
    cam.location = toward * 40.0
    studio.objects.link(cam)
    scene.camera = cam

    lights = bpy.data.objects.new("Lights (move and scale them all)", None)
    lights.empty_display_size = 0.5
    studio.objects.link(lights)
    for name, way, size, power, color in LIGHTS:
        light = bpy.data.objects.new(name, bpy.data.lights.new(name, "AREA"))
        way = Vector(way).normalized()
        light.data.shape = "DISK"
        light.data.size = size
        light.data.color = color
        light.data.energy = power
        light.location = way * 2.2
        light.rotation_euler = way.to_track_quat("Z", "Y").to_euler()
        light.parent = lights
        studio.objects.link(light)
    return scene


def fit_lights(scene, low, high):
    """The lights about the car, as far off and as strong as its size asks for. What was moved, turned,
    scaled or set by hand, all of them together or one, stays so in proportion."""
    size, middle = (high - low).length / 2, (low + high) / 2
    for o in collection(scene, STUDIO).objects:
        if o.type == "EMPTY" and o.name.startswith("Lights"):
            before, was = o.get("size", 1.0), Vector(o.get("middle", (0.0, 0.0, 0.0)))
            o.location = middle + (o.location - was) * (size / before)
            o.scale = o.scale * (size / before)
            for light in o.children:        # twice as far wants four times the power
                if light.type == "LIGHT":
                    light.data.energy *= (size / before) ** 2
                    light.data.size *= size / before
            o["size"], o["middle"] = size, middle


def fit_camera(scene, points):
    """The camera moved, not turned, until the car fills the picture."""
    cam = scene.camera
    if cam is None or not points:
        return
    turn = cam.matrix_world.to_3x3().normalized()
    right, up, back = turn.col[0], turn.col[1], turn.col[2]
    middle = sum(points, Vector()) / len(points)
    size = max((p - middle).length for p in points)
    cam.location = middle + back * size * 4
    for _ in range(12):
        scene.view_layers[0].update()
        seen = [world_to_camera_view(scene, cam, p) for p in points]
        x0, x1 = min(p.x for p in seen), max(p.x for p in seen)
        y0, y1 = min(p.y for p in seen), max(p.y for p in seen)
        away = (cam.matrix_world.translation - middle).dot(back)
        frame = cam.data.view_frame(scene=scene)
        wide = (frame[0].x - frame[2].x) / -frame[0].z * away
        high = (frame[0].y - frame[2].y) / -frame[0].z * away
        middle = middle + right * ((x0 + x1) / 2 - 0.5) * wide + up * ((y0 + y1) / 2 - 0.5) * abs(high)
        cam.location = middle + back * away * max(x1 - x0, y1 - y0) / (1.0 - 2 * MARGIN)
    scene.view_layers[0].update()


# ---- the car ---------------------------------------------------------------------------------

def clear_car(scene):
    c = collection(scene, CAR)
    used = set()
    for o in list(c.objects):
        if o.type == "MESH":
            used.add(o.data)
        bpy.data.objects.remove(o, do_unlink=True)
    mats = {m for mesh in used for m in mesh.materials if m is not None}
    images = {n.image for m in mats if m.node_tree for n in m.node_tree.nodes if n.type == "TEX_IMAGE" and n.image}
    for kind, things in ((bpy.data.meshes, used), (bpy.data.materials, mats), (bpy.data.images, images)):
        for thing in things:
            if thing.users == 0:
                kind.remove(thing)


def polish(objects):
    """Paint as in the game's own icons: its highlights in its own color, under a thin clear coat."""
    for m in {m for o in objects if o.type == "MESH" for m in o.data.materials if m is not None and m.name.startswith("Paint")}:
        for n in m.node_tree.nodes if m.node_tree else ():
            if n.type != "BSDF_PRINCIPLED":
                continue
            for names, value in (
                    (("Metallic",), 0.75), (("Roughness",), 0.34), (("Specular IOR Level", "Specular"), 0.12),
                    (("Coat Weight", "Clearcoat"), 0.2)):
                for name in names:      # (3.6 has the older names)
                    if name in n.inputs:
                        n.inputs[name].default_value = value


def load_car(context, car, fit=True):
    scene = make_scene()
    path = os.path.join(folder(), car["file"])
    if not os.path.exists(path):
        raise RuntimeError("There is no " + path)
    if context.window is not None and context.window.scene != scene:
        context.window.scene = scene
    clear_car(scene)
    before = set(bpy.data.objects)
    with context.temp_override(scene=scene, view_layer=scene.view_layers[0]):
        bpy.ops.import_scene.gltf(filepath=path)
    new = [o for o in bpy.data.objects if o not in before]
    home = collection(scene, CAR)
    for o in new:
        for c in list(o.users_collection):
            c.objects.unlink(o)
        home.objects.link(o)
        o.rotation_mode = "XYZ"         # easier to turn by hand: a front wheel by its Z steers it
        if o.type == "EMPTY":
            o.empty_display_size = 0.1
        o.select_set(False, view_layer=scene.view_layers[0])
    polish(new)
    scene.view_layers[0].update()
    points = [o.matrix_world @ v.co for o in new if o.type == "MESH" for v in o.data.vertices]
    if not points:
        raise RuntimeError(car["file"] + " has nothing in it")
    low = Vector([min(p[i] for p in points) for i in range(3)])
    high = Vector([max(p[i] for p in points) for i in range(3)])
    fit_lights(scene, low, high)
    if fit:
        fit_camera(scene, points)
    scene["loaded"] = car["file"]
    return scene


def loaded(scene):
    """The entry of the car in the scene, or None."""
    for c in data()["cars"]:
        if c["file"] == scene.get("loaded"):
            return c
    return None


def render_car(props, scene, car, show):
    path = icon_path(props, car)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    keep_old(path, car)
    scene.render.filepath = path
    if show and not bpy.app.background:
        bpy.ops.render.render("INVOKE_DEFAULT", write_still=True, scene=scene.name)
    else:
        bpy.ops.render.render(write_still=True, scene=scene.name)
    return path


# ---- Blender's side --------------------------------------------------------------------------

class HWVX_props(bpy.types.PropertyGroup):
    group: bpy.props.EnumProperty(name="List", items=(
        ("beta", "Beta cars", "The prototype's cars"),
        ("car", "Cars", "The game's cars"),
        ("skin", "Skins", "Cars in the skins you made"),
        ("all", "Everything", "All of them")))
    car: bpy.props.EnumProperty(name="Car", items=car_items)
    pack: bpy.props.StringProperty(name="Pack", default="New Icons",
                                   description="The texture pack the icons go into. The launcher's Mods page picks the pack in use")
    fit: bpy.props.BoolProperty(name="Fit the picture to the car", default=True,
                                description="Move the camera, without turning it, so that each car loaded fills the picture")


class HWVX_OT_load(bpy.types.Operator):
    bl_idname = "hwvx.load"
    bl_label = "Load this car"
    bl_description = "Put this car before the camera, in place of the one there"

    def execute(self, context):
        props = context.window_manager.hwvx
        car = chosen(props)
        if car is None:
            self.report({"ERROR"}, data().get("error", "Pick a car first"))
            return {"CANCELLED"}
        try:
            load_car(context, car, props.fit)
        except RuntimeError as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        return {"FINISHED"}


class HWVX_OT_render(bpy.types.Operator):
    bl_idname = "hwvx.render"
    bl_label = "Render this icon"
    bl_description = "Render the picture and save it where the game looks for this car's icon"

    @classmethod
    def poll(cls, context):
        return SCENE in bpy.data.scenes and loaded(bpy.data.scenes[SCENE]) is not None

    def execute(self, context):
        scene = bpy.data.scenes[SCENE]
        try:
            path = render_car(context.window_manager.hwvx, scene, loaded(scene), True)
        except (OSError, RuntimeError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        self.report({"INFO"}, "Saved as " + path)
        return {"FINISHED"}


class HWVX_OT_render_all(bpy.types.Operator):
    bl_idname = "hwvx.render_all"
    bl_label = "Render every car in the list"
    bl_description = "Load and render them one after the other, with this camera and these lights. Blender waits until it is done"

    def execute(self, context):
        props = context.window_manager.hwvx
        todo = cars(props.group)
        wm = context.window_manager
        wm.progress_begin(0, max(len(todo), 1))
        done = 0
        try:
            for i, car in enumerate(todo):
                wm.progress_update(i)
                render_car(props, load_car(context, car, props.fit), car, False)
                done += 1
        except (OSError, RuntimeError) as e:
            self.report({"ERROR"}, "%d done, then: %s" % (done, e))
        wm.progress_end()
        self.report({"INFO"}, "%d icons saved" % done)
        return {"FINISHED"}


class HWVX_PT_icons(bpy.types.Panel):
    bl_label = "Menu icons"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "HWVX"

    def draw(self, context):
        props = context.window_manager.hwvx
        layout = self.layout
        if "error" in data():
            layout.label(text="cars.json isn't there:", icon="ERROR")
            layout.label(text="export the models again")
            return
        layout.prop(props, "group")
        layout.prop(props, "car")
        layout.operator("hwvx.load", icon="IMPORT")
        layout.prop(props, "fit")
        layout.separator()
        layout.prop(props, "pack")
        scene = bpy.data.scenes.get(SCENE)
        car = loaded(scene) if scene is not None else None
        if car is not None:
            layout.label(text="Loaded: " + car["name"])
        layout.operator("hwvx.render", icon="RENDER_STILL")
        layout.operator("hwvx.render_all", icon="RENDER_ANIMATION")


CLASSES = (HWVX_props, HWVX_OT_load, HWVX_OT_render, HWVX_OT_render_all, HWVX_PT_icons)


def register():
    unregister()            # it was run before
    for c in CLASSES:
        bpy.utils.register_class(c)
    bpy.types.WindowManager.hwvx = bpy.props.PointerProperty(type=HWVX_props)


def unregister():
    if hasattr(bpy.types.WindowManager, "hwvx"):
        del bpy.types.WindowManager.hwvx
    for c in reversed(CLASSES):
        old = getattr(bpy.types, c.__name__, None)
        if old is not None:
            bpy.utils.unregister_class(old)


def show(context):
    """The first car, seen through the camera in the Layout tab, with the panel open."""
    props = context.window_manager.hwvx
    props.pack = data().get("pack", "New Icons")
    props.group = next((g for g in ("beta", "car", "skin") if cars(g)), "all")
    bpy.ops.hwvx.load()
    if context.window is None:
        return
    layout = bpy.data.workspaces.get("Layout")
    if layout is not None:
        context.window.workspace = layout
    for screen in (layout or context.window.workspace).screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.show_region_ui = True
                space.shading.type = "RENDERED"
                space.region_3d.view_perspective = "CAMERA"
                for region in area.regions:
                    if region.type == "UI" and hasattr(region, "active_panel_category"):
                        try:
                            region.active_panel_category = "HWVX"
                        except (AttributeError, TypeError):
                            pass        # read-only in this version: press the tab


if __name__ == "__main__":
    register()
    show(bpy.context)
