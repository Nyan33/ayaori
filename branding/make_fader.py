# SPDX-License-Identifier: GPL-3.0-only
"""Ayaori Studio  /  bridge fader. Original mesh and optical rig.
blender -b -t 4 -P branding/make_fader.py -- /tmp/ayaori-console [proof]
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
sc.name = "Bridge  /  linear fader"
sc.render.engine = "CYCLES"
sc.cycles.device = "CPU"
sc.cycles.samples = 20 if proof else 112
sc.cycles.use_denoising = False
sc.cycles.max_bounces = 4
sc.cycles.sample_clamp_indirect = 2.
sc.cycles.seed = 83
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
world.inputs[0].default_value = (.58, .61, .68, 1)
world.inputs[1].default_value = .37

def group(name):
    col = bpy.data.collections.new(name)
    sc.collection.children.link(col)
    return col

studio, base, unit = map(group, ["Studio  /  softboxes", "Panel  /  hero only", "Carriage  /  travels"])
travel = bpy.data.objects.new("Linear travel",None)
unit.objects.link(travel)
travel.empty_display_size = .22

def material(name,rgb,metal,roughness,glow=0):
    m=bpy.data.materials.new(name)
    m.diffuse_color=(*rgb,1)
    m.use_nodes=True
    p=m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value=m.diffuse_color
    p.inputs["Roughness"].default_value=roughness
    p.inputs["Metallic"].default_value=metal
    if glow:
        p.inputs["Emission Color"].default_value=m.diffuse_color
        p.inputs["Emission Strength"].default_value=glow
    return m

edge=material("Chamfer  /  satin nickel",(.46,.51,.56),.88,.25)
steel=material("Titanium  /  micro bead",(.21,.239,.278),.80,.34)
graphite=material("Anthracite  /  PBT",(.026,.029,.035),.20,.38)
grip=material("Shadow  /  gasket",(.006,.007,.010),.19,.47)
light=material("Guide  /  amber glass",(1.,.32,.022),.13,.27,.87)
dark=material("Channel  /  shadow",(.002,.003,.004),.0,.71)
panel=material("Faceplate  /  blue oxide",(.026,.031,.042),.58,.44)
printInk=material("Graduation  /  silver",(.31,.35,.40),.31,.48)

def body(col,name,verts,faces,mat,bevel,segments=4):
    data=bpy.data.meshes.new(name)
    data.from_pydata(verts,[],faces);data.update()
    ob=bpy.data.objects.new(name,data)
    col.objects.link(ob)
    if col==unit:ob.parent=travel
    ob.data.materials.append(mat)
    if bevel:
        chamfer=ob.modifiers.new("Micro chamfer","BEVEL")
        chamfer.width=bevel;chamfer.segments=segments
        chamfer.harden_normals=True
        chamfer.limit_method="ANGLE";chamfer.angle_limit=.50
        ob.modifiers.new("Area normals","WEIGHTED_NORMAL")
    return ob

def box(col,name,center,size,mat,radius=.01):
    x,y,z=center;a,b,c=[v/2 for v in size]
    v=[(x+i*a,y+j*b,z+k*c) for k in (-1,1) for i,j in [(-1,-1),(1,-1),(1,1),(-1,1)]]
    f=[(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]
    return body(col,name,v,f,mat,radius,6)

def profile(name,x,width,path,mat,radius):
    # Closed bottom + top sampled in ascending Y. Faces are wound outward.
    n=len(path)
    verts=[(x+i*width/2,y,z) for i in (-1,1) for y,z in path]
    faces=[tuple(range(n)),tuple(reversed(range(n,2*n)))]
    for i in range(n):
        j=(i+1)%n;faces.append((i,n+i,n+j,j))
    ob=body(unit,name,verts,faces,mat,radius)
    for i in range(3,len(ob.data.polygons)-2):
        ob.data.polygons[i].use_smooth=True
    return ob

box(unit,"01   Rubber shoe",(0,0,.033),(1.24,2.01,.126),grip,.06)
box(unit,"02   Floating chassis",(0,0,.123),(1.34,2.06,.16),graphite,.055)
box(unit,"03   Nickel lip",(0,0,.197),(1.334,2.043,.056),edge,.027)
box(unit,"04   Indicator surround",(0,0,.227),(1.335,1.974,.058),grip,.028)
box(unit,"05   Full-width index",(0,0,.259),(1.319,.072,.036),light,.016)
for side in (-1,1):
    tag="Lower" if side<0 else "Upper"
    def contour(t):
        # The finger cup and grip cuts are geometry, not painted stripes.
        base=.298+.217*t*t+.052*t
        if t<.24 or t>.84:return base
        return base-.026*(.5+.5*math.cos(2*math.pi*(t-.30)/.12))**2
    path=[(.100,.230),(.100,.284),(.102,.293)]
    for i in range(145):
        t=.11+.855*i/144
        path.append((t,contour(t)))
    path.extend([(.974,.543),(.981,.535),(.984,.517),(.984,.23)])
    if side<0:path=[(-y,z) for y,z in reversed(path)]
    profile(tag+"  /  milled cup",0,1.18,path,steel,.025)
    # A softly radiused end shoe protects the metal grip at the travel limits.
    box(unit,tag+"  /  travel stop",(0,side*.992,.36),(1.232,.057,.301),graphite,.027)
    box(unit,tag+"  /  satin end facet",(0,side*1.019,.36),(1.052,.014,.158),steel,.007)
    rail=[(.094,.214),(.094,.257),(.106,.298)]+[(t,.292+.217*t*t+.052*t) for t in (.13,.26,.44,.63,.79,.96)]+[(.985,.533),(.997,.500),(.997,.214)]
    if side<0:rail=[(-y,z) for y,z in reversed(rail)]
    for k in (-1,1):
        profile(tag+"  /  edge rail",k*.62,.092,rail,graphite,.019)
box(base,"Powder-coated console",(0,0,-.214),(30.,30.,.346),panel,.03)
box(base,"Slot bevel",(0,0,-.039),(.236,9.3,.019),edge,.009)
box(base,"Carbon slot",(0,0,-.031),(.192,9.29,.011),dark,.005)
for i in range(-18,19):
    for k in (-1,1):
        width=.34 if i%4==0 else .18 if i%2==0 else .1
        box(base,"Laser scale",(k*(.80+width/2),i*.19,-.038),(width,.021,.005),printInk,.002)
for side in (-1,1):
    box(base,"Panel joint",(side*1.72,0,-.038),(.018,12,.006),dark,.002)

def lightbox(name,pos,power,width,height,tint):
    data=bpy.data.lights.new(name,"AREA")
    data.energy=power;data.color=tint;data.shape="RECTANGLE"
    data.size=width;data.size_y=height
    ob=bpy.data.objects.new(name,data);studio.objects.link(ob)
    ob.location=pos;ob.rotation_euler=(-Vector(pos)).to_track_quat("-Z","Y").to_euler()
lightbox("Softbox  /  key",(-2.6,2.4,4.6),165,3.,2.2,(1.,.96,.89))
lightbox("Strip  /  cold rim",(2.8,1.24,2.45),129,1.2,2.9,(.7,.82,1.))
lightbox("Bounce  /  front",(-1.9,-2.8,2.2),76,1.68,.74,(.89,.93,1.))
lightbox("Softbox  /  overhead",(-.92,1.24,4.2),45,1.48,1.82,(1.,.96,.89))
cam=bpy.data.objects.new("Camera",bpy.data.cameras.new("Product camera"))
cam.data.type="ORTHO";studio.objects.link(cam);sc.camera=cam

def shoot(name,eye,scale,x,y,hero):
    cam.location=eye
    cam.rotation_euler=(Vector((0,0,.255))-Vector(eye)).to_track_quat("-Z","Y").to_euler()
    cam.data.ortho_scale=scale
    sc.render.resolution_x=x;sc.render.resolution_y=y
    base.hide_render=not hero
    sc.render.film_transparent=not hero
    sc.render.filepath=str(folder/(name+".png"))
    bpy.ops.render.render(write_still=True)

bpy.context.preferences.filepaths.save_version=0
shoot("fader",(0,-2.24,8.),2.33,128,192,False)
size=480 if proof else 1024
shoot("Ayaori-Bridge",(2.86,-4.18,7.3),3.26,size,size,True)
sc.render.filepath="//Ayaori-Bridge.png"
bpy.ops.wm.save_as_mainfile(filepath=str(folder/"Ayaori-Bridge.blend"),compress=True)
