# SPDX-License-Identifier: GPL-3.0-only
"""Ayaori: manufacture and photograph a miniature graphite rotary encoder.
Blender 4.3.2 • see KNOB.md for batch invocation. No external dependencies.
"""
from math import cos, sin, tau, radians
from pathlib import Path
import sys
import bpy
from mathutils import Vector

OUT = Path(__file__).resolve().parent
# The device rack imports this lighting rig via runpy. Its own output
# directory is not an encoder command, and importing must never write files.
MODE = (sys.argv[sys.argv.index("--") + 1] if "--" in sys.argv else "all") if __name__ == "__main__" else None
if MODE not in (None, "all", "hero", "check", "atlas", "model"):
    raise ValueError("Choose all, hero, check, model or atlas")
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.name = "Ayaori • Encoder 01"
sc.render.engine = 'CYCLES'
sc.cycles.device = 'CPU'
sc.cycles.max_bounces = 3
sc.cycles.seed = 11
sc.cycles.use_animated_seed = False
sc.cycles.use_adaptive_sampling = False
sc.cycles.use_denoising = False
sc.cycles.sample_clamp_indirect = 2.
sc.render.resolution_percentage = 100
sc.render.image_settings.file_format = 'PNG'
sc.render.image_settings.color_mode = 'RGBA'
sc.render.image_settings.color_depth = '8'
sc.render.image_settings.compression = 80
sc.render.film_transparent = True
sc.view_settings.view_transform = 'Standard'
sc.view_settings.look = 'None'
sc.frame_start, sc.frame_end = 1, 61
sc.world = bpy.data.worlds.new("Softbox tent")
sc.world.use_nodes = True
sc.world.node_tree.nodes["Background"].inputs[0].default_value = (.23,.24,.255,1.)
sc.world.node_tree.nodes["Background"].inputs[1].default_value = .53

def group(name):
    col = bpy.data.collections.new(name)
    sc.collection.children.link(col)
    return col

studio, base, unit, panel = map(group, ["Studio  /  optics", "Socket  /  stationary",
                                      "Dial  /  animated", "Panel  /  preview only"])
def item(col, name, data=None):
    ob = bpy.data.objects.new(name, data)
    col.objects.link(ob)
    return ob

dial = item(unit, "Travel  •  270°")
dial.empty_display_size = .32
for f, angle in ((1,135), (61,-135)):
    dial.rotation_euler.z = radians(angle)
    dial.keyframe_insert(data_path="rotation_euler", index=2, frame=f)
for point in dial.animation_data.action.fcurves[0].keyframe_points:
    point.interpolation = 'LINEAR'

def surface(name, color, metal, rough, glow=0):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*color, 1)
    mat.use_nodes = True
    p = mat.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = mat.diffuse_color
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if glow:
        p.inputs["Emission Color"].default_value = mat.diffuse_color
        p.inputs["Emission Strength"].default_value = glow
    return mat

rubber = surface("Rubber  /  fine knurl", (.021,.022,.025), .18, .49)
dark = surface("Oxide  /  recesses", (.0045,.0048,.0051), .25,.63)
edge = surface("Gunmetal  /  polished edge", (.119,.121,.133), .77,.32)
liner = surface("Gunmetal  /  socket", (.045,.047,.052), .65,.44)
cap = surface("Turned graphite  /  face", (.054,.056,.061), .73,.34)
amber = surface("Amber enamel  /  pointer", (.85,.38,.091), .14,.43,.69)
faceplate = surface("Panel  /  satin", (.019,.020,.023), .25,.63)
major = surface("Pale grey  /  scale", (.53,.53,.52), .13,.52)
minor = surface("Nickel grey  /  scale", (.235,.24,.25), .22,.53)

# Radial tool traces, in object space. Pure normal detail, no texture files.
def turning_marks(mat):
    tree = mat.node_tree
    def add(kind, x, y):
        n = tree.nodes.new("ShaderNode"+kind)
        n.location = (x,y)
        return n
    coord = add("TexCoord",-1250,0)
    xy = add("VectorMath",-1030,0)
    xy.operation = "MULTIPLY"
    xy.inputs[1].default_value = (1,1,0)
    radius = add("VectorMath",-815,0)
    radius.operation = "LENGTH"
    rate = add("Math",-610,0)
    rate.operation = "MULTIPLY"
    rate.inputs[1].default_value = 625
    trace = add("Math",-410,0)
    trace.operation = "SINE"
    bump = add("Bump",-210,0)
    bump.inputs["Strength"].default_value = .14
    bump.inputs["Distance"].default_value = .00055
    join = tree.links.new
    join(coord.outputs["Object"],xy.inputs[0])
    join(xy.outputs[0], radius.inputs[0])
    join(radius.outputs["Value"], rate.inputs[0])
    join(rate.outputs[0], trace.inputs[0])
    join(trace.outputs[0], bump.inputs["Height"])
    join(bump.outputs["Normal"], tree.nodes["Principled BSDF"].inputs["Normal"])
turning_marks(cap)

def mesh(col, name, verts, faces, materials):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts, [], faces)
    data.update()
    ob = item(col, name, data)
    if col == unit:
        ob.parent = dial
    for m in materials:
        data.materials.append(m)
    return ob

# One profile point per ring: radius, height, finish on the outgoing strip,
# optional milling depth. Winding runs from the underside up and inwards.
def turned(col, name, profile, teeth=0):
    count = teeth*10 if teeth else 384
    verts, faces, assigned = [], [], []
    palette = list(dict.fromkeys(r[2] for r in profile))
    for j, (r,z,mat,*depth) in enumerate(profile):
        for i in range(count):
            a = tau*i/count
            rad = r
            if depth:
                rad -= depth[0]*(.5+.5*cos(teeth*a))**1.4
            verts.append((rad*cos(a),rad*sin(a),z))
            if j:
                b = (j-1)*count
                h = (i+1)%count
                faces.append((b+i,b+h,b+h+count,b+i+count))
                assigned.append(palette.index(profile[j-1][2]))
    faces += [tuple(reversed(range(count))),tuple(range(len(verts)-count,len(verts)))]
    ob = mesh(col,name,verts,faces,palette)
    for p,idx in zip(ob.data.polygons, assigned):
        p.use_smooth = True
        p.material_index = idx
    ob.data.polygons[-1].material_index = palette.index(profile[-1][2])
    return ob

turned(base,"Annular bearing",[
    (1.041,0,dark),(1.074,.008,dark),(1.080,.015,liner),
    (1.080,.024,liner),(1.073,.037,liner),(1.058,.047,liner),
    (1.052,.049,dark),(1.038,.049,dark),(1.025,.035,dark),
    (.952,.023,dark),(.925,.025,dark),(.89,.065,dark)])
turned(unit,"Elastomer grip  /  80 flutes",[
    (.907,.048,dark),(.960,.053,rubber),(.98,.07,rubber,.007),
    (.992,.090,rubber,.016),(.996,.114,rubber,.019),
    (.996,.382,rubber,.019),(.995,.419,rubber,.018),
    (.988,.450,rubber,.017),(.973,.471,rubber,.014),
    (.955,.49,rubber,.009),(.932,.502,rubber,.002),
    (.904,.505,dark),(.892,.498,dark),(.88,.478,dark),(.77,.476,dark)],80)
turned(unit,"Machined cap",[
    (.834,.478,dark),(.866,.49,liner),(.875,.508,liner),
    (.874,.518,edge),(.869,.527,edge),(.851,.541,edge),
    (.843,.544,cap),(.838,.545,cap),(.821,.545,cap),
    (.810,.545,cap)])

def bar(col, name, rot, dist, z, width, length, height, mat, fillet):
    w,l,h = width/2,length/2,height/2
    pts = [(x,y,z0) for z0 in (-h,h) for x,y in ((-w,-l),(w,-l),(w,l),(-w,l))]
    sides = [(i,(i+1)%4,(i+1)%4+4,i+4) for i in range(4)]
    ob = mesh(col, name, pts, sides+[(3,2,1,0),(4,5,6,7)], [mat])
    ob.location = (sin(rot)*dist, cos(rot)*dist, z)
    ob.rotation_euler.z = -rot
    if fillet:
        bevel = ob.modifiers.new("Microfillet", "BEVEL")
        bevel.width = fillet
        bevel.segments = 4
        ob.modifiers.new("Weighted highlights", "WEIGHTED_NORMAL")
    return ob

bar(unit,"Pointer recess", 0,.660,.542,.098,.441,.017,dark,.007)
bar(unit,"Amber position index",0,.66,.544,.065,.411,.020,amber,.007)
bar(panel,"Satin faceplate",0,0,-.05,12,12,.1,faceplate,0)
for i in range(-24,25):
    a = radians(i*135/24)
    accent = not i%4
    length = .125 if accent else .059
    bar(panel,"Graduation %+03d"%i, a,1.176+length/2,.006,
        .025 if accent else .012,length,.012,
        amber if i==0 else major if accent else minor,.003)

def aim(ob, pt):
    ob.rotation_euler = (Vector(pt) - ob.location).to_track_quat('-Z','Y').to_euler()
def source(name, position, power, width, height, color=(1.,1.,1.)):
    light = bpy.data.lights.new(name, "AREA")
    ob = item(studio,name,light)
    ob.location = position
    aim(ob,(0,0,.4))
    light.shape = 'RECTANGLE'
    light.size,light.size_y = width,height
    light.energy,light.color = power,color
source("Broadbox  /  key",(-2.5,2.7,4.0), 180, 3.5, 1.0,(1.,.98,.95))
source("Strip  /  rim",(3.8,1.4,2.2), 102, 3.8,.72,(.80,.87,1.))
source("Strip  /  left",(-1.75,1.3,4.5), 33,1.35,2.4,(.9,.95,1.))
source("Bounce  /  front",(-3.1,-3.3,1.5), 57, 3.2,2.1,(.83,.88,1.))
cam = item(studio, "Orthographic", bpy.data.cameras.new("Product camera"))
sc.camera = cam
cam.data.type = 'ORTHO'

def set_shot(hero):
    panel.hide_render = panel.hide_viewport = not hero
    angle = radians(16 if hero else 9)
    target = .245
    cam.location = (0,-8*sin(angle),target+8*cos(angle))
    aim(cam,(0,0,target))
    cam.data.ortho_scale = 3.28 if hero else 2.45
    sc.render.resolution_x = sc.render.resolution_y = 768 if hero else 128
    sc.cycles.samples = 128 if hero else 64
    sc.cycles.filter_width = 1.4
    sc.render.film_transparent = not hero
    sc.render.filepath = "//frames/"

def photo(path, frame):
    sc.frame_set(frame)
    sc.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)

bpy.context.preferences.filepaths.save_version = 0
set_shot(False)
sc.frame_set(31)
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.shading.color_type = "MATERIAL"
            space.overlay.show_overlays = False
            region = space.region_3d
            region.view_distance = 4.3
            region.view_location = (0,0,.24)
            region.view_rotation = Vector((0,.6,-1)).to_track_quat('-Z','Y')
if MODE in ("atlas","all","check","model"):
    (OUT / "frames").mkdir(exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT/"ayaori-knob.blend"), compress=True)
if MODE in ("atlas","all","check"):
    for i in ([0,30,60] if MODE=="check" else range(61)):
        photo(OUT / "frames" / ("%02d.png"%i),i+1)
if MODE in ("all","hero","check"):
    set_shot(True)
    if MODE=="check":
        sc.render.resolution_percentage = 65
        sc.cycles.samples = 24
    photo(OUT / ("proof.png" if MODE=="check" else "ayaori-knob-preview.png"), 43)
