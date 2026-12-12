# SPDX-License-Identifier: GPL-3.0-only
"""Ayaori / Loom. Original procedural meshes; Blender 4.3+, no add-ons.
blender -b -t 4 -P branding/make_mark.py -- /tmp/ayaori-brand [proof]
"""
import bpy
import sys
import math
from mathutils import Vector
from pathlib import Path

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
folder = Path(args[0]) if args else Path.cwd()
folder.mkdir(exist_ok=True, parents=True)
proof = "proof" in args
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.name = "Loom  /  Ayaori"
sc.render.engine = "CYCLES"
sc.cycles.device = "CPU"
sc.cycles.samples = 28 if proof else 144
sc.cycles.use_denoising = False
sc.cycles.max_bounces = 5
sc.cycles.sample_clamp_indirect = 3
sc.cycles.seed = 72
sc.render.image_settings.file_format = "PNG"
sc.render.image_settings.color_mode = "RGBA"
sc.render.image_settings.color_depth = "8"
sc.render.image_settings.compression = 80
sc.view_settings.view_transform = "AgX"
sc.view_settings.look = "AgX - Medium High Contrast"
sc.render.resolution_percentage = 100
sc.world = bpy.data.worlds.new("Soft silver tent")
sc.world.use_nodes = True
world = sc.world.node_tree.nodes["Background"]
world.inputs[0].default_value = (.61, .68, .84, 1)
world.inputs[1].default_value = .38

def collection(name):
    x = bpy.data.collections.new(name)
    sc.collection.children.link(x)
    return x

studio, base, weaving = map(collection, ["Studio  /  optics", "Triangle  /  chassis", "Warp + weft  /  enamel"])

def mat(name, rgb, metal, rough, coat=0.):
    m = bpy.data.materials.new(name)
    m.diffuse_color = (*rgb, 1)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    for key, value in (("Base Color", (*rgb, 1)), ("Roughness", rough),
                       ("Metallic", metal), ("Coat Weight", coat), ("Coat Roughness", .19)):
        b.inputs[key].default_value = value
    return m

charcoal = mat("Oiled graphite", (.023,.033,.052),.65,.29,.27)
steel = mat("Smoked titanium", (.105,.133,.175),.88,.27,.12)
copper = mat("Rose gold reveal", (.66,.232,.063),.86,.24)
amber = mat("Mandarin enamel", (.99,.158,.005),.28,.25,.49)
silk = mat("Filament gold", (1.,.68,.22),.48,.21,.38)
rubber = mat("Soft black table", (.024,.03,.044),.16,.58)

def mesh(group,name,verts,faces,material,bevel=0):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts,[],faces)
    data.update()
    obj = bpy.data.objects.new(name, data)
    group.objects.link(obj)
    data.materials.append(material)
    for face in data.polygons:
        face.use_smooth = True
    if bevel:
        b = obj.modifiers.new("Soft milled edge","BEVEL")
        b.width = bevel
        b.segments = 6
        b.limit_method = "ANGLE"
        b.harden_normals = True
        normals = obj.modifiers.new("Face normals", "WEIGHTED_NORMAL")
        normals.keep_sharp = True
    return obj

def triangle(name,scale,low,top,m,bevel):
    corners = [Vector((-1.37,.94)),Vector((0,-1.345)),Vector((1.37,.94))]
    outline = []
    for i,point in enumerate(corners):
        a = point.lerp(corners[(i-1)%3],.205)
        b = point.lerp(corners[(i+1)%3],.205)
        for k in range(25):
            t = k/24
            p = (a*(1-t)**2 + point*(2*(1-t)*t) + b*t*t)*scale
            outline.append((p.x,p.y))
    n = len(outline)
    verts = [(x,y,z) for z in [low,top] for x,y in outline]
    faces = [list(reversed(range(n))),list(range(n,2*n))]
    faces.extend((i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n))
    return mesh(base,name,verts,faces,m,bevel)

triangle("01    lower shell",1.,-.24,-.055,steel,.052)
triangle("02    copper hairline",.994,-.075,-.02,copper,.018)
triangle("03    graphite inlay",.982,-.037,.064,charcoal,.046)

def spline(nodes,steps=16):
    result=[]
    for i in range(len(nodes)-1):
        a,b,c,d=[nodes[max(0,min(i+j,len(nodes)-1))] for j in [-1,0,1,2]]
        for k in range(steps):
            t=k/steps
            result.append(tuple((2*B+(C-A)*t+(2*A-5*B+4*C-D)*t*t+
                           (3*B-A-3*C+D)*t**3)*.5 for A,B,C,D in zip(a,b,c,d)))
    return result+[nodes[-1]]

def band(name,pts,material,half=.128,depth=.064,rad=.032):
    steps=spline(pts)
    verts,faces=[],[]
    # A transported rounded rectangle, never a self-rotating tube.
    cross=[]
    for i,(sx,sy) in enumerate([(1,1),(-1,1),(-1,-1),(1,-1)]):
        for k in range(7):
            t=(i+k/6)*math.pi/2
            cross.append(((half-rad)*sx + rad*math.cos(t),(depth-rad)*sy + rad*math.sin(t)))
    sides=len(cross)
    for i,node in enumerate(steps):
        prev=Vector(steps[max(i-1,0)][:3]);next=Vector(steps[min(i+1,len(steps)-1)][:3])
        along=(next-prev).normalized()
        side=Vector((0,0,1)).cross(along).normalized()
        normal=along.cross(side)
        theta=math.radians(node[3])
        for a,b in cross:
            x=a*math.cos(theta)-b*math.sin(theta)
            z=a*math.sin(theta)+b*math.cos(theta)
            verts.append(Vector(node[:3])+side*x+normal*z)
        if i:
            for j in range(sides):
                a=(i-1)*sides+j;b=(i-1)*sides+(j+1)%sides
                faces.append((a,b,b+sides,a+sides))
    faces.append(list(reversed(range(sides))))
    faces.append(list(range(len(verts)-sides,len(verts))))
    return mesh(weaving,name,verts,faces,material,.011)

band("Warp  /  lacquered arch",[
    (-.547,-.345,.225,-17),(-.39,-.034,.215,2),(-.212,.337,.233,15),
    (-.116,.545,.275,9),(-.061,.603,.292,5),(0,.62,.307,0),
    (.061,.603,.319,-7),(.116,.545,.33,-12),(.215,.337,.357,-16),
    (.39,-.04,.345,-4),(.547,-.345,.238,16)],amber,.133,.068,.04)
band("Weft  /  rising underpass",[
    (-.696,-.206,.30,-30),(-.47,-.103,.408,-5),(-.28,-.057,.425,5),
    (-.057,-.014,.338,20),(.164,.04,.205,16),(.38,.112,.166,0),
    (.655,.235,.235,-24)],silk,.091,.052,.028)

def softbox(name,pos,power,diameter,tint,aspect=1):
    light=bpy.data.lights.new(name,"AREA")
    light.energy=power;light.color=tint;light.shape="RECTANGLE"
    light.size=diameter;light.size_y=diameter*aspect
    obj=bpy.data.objects.new(name,light);studio.objects.link(obj)
    obj.location=pos;obj.rotation_euler=(-Vector(pos)).to_track_quat("-Z","Y").to_euler()

softbox("01   cream softbox",(-2.2,2.4,4.2),290,3,(1.,.86,.7),.68)
softbox("02   sky strip",(3,1.3,1.7),150,2,(.68,.78,1.),.24)
softbox("03   edge kicker",(-2.6,-2.7,.72),100,1.45,(1.,.49,.18),.32)
softbox("04   overhead",(1,-2,4.3),126,2.4,(.85,.94,1.),.8)
table = mesh(studio,"Table  /  hero only",[(-50,-50,-.245),(50,-50,-.245),(50,50,-.245),(-50,50,-.245)],[(0,1,2,3)],rubber)
camera=bpy.data.objects.new("Camera",bpy.data.cameras.new("Product lens"))
camera.data.type="ORTHO";studio.objects.link(camera);sc.camera=camera

def shoot(name,pos,center,scale,pixels,transparent):
    camera.location=pos
    camera.rotation_euler=(Vector(center)-Vector(pos)).to_track_quat("-Z","Y").to_euler()
    camera.data.ortho_scale=scale
    table.hide_render=transparent
    sc.render.film_transparent=transparent
    sc.render.resolution_x=sc.render.resolution_y=pixels
    sc.render.filepath=str(folder/(name+".png"))
    bpy.ops.render.render(write_still=True)

bpy.context.preferences.filepaths.save_version=0
shoot("Ayaori-Mark",(0,-.14,7),(0,-.085,0),2.47,448 if proof else 1024,True)
shoot("Ayaori-Loom",(-.30,-2.50,7.5),(0,-.045,0),3.07,540 if proof else 1280,False)
sc.render.filepath="//Ayaori-Loom.png"
bpy.ops.wm.save_as_mainfile(filepath=str(folder/"Ayaori-Loom.blend"),compress=True)
