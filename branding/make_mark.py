# SPDX-License-Identifier: GPL-3.0-only
"""Rotor. Blender 4.3 / Cycles CPU. No add-ons, textures or HDRI files.

blender --factory-startup -b -t 6 --python-exit-code 1 -P branding/make_mark.py -- out [proof]
"""
import bpy
import sys
import math
from math import cos,sin,pi,sqrt
from mathutils import Vector
from pathlib import Path


def build(folder,draft,layers=False):
    letter="A"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc=bpy.context.scene
    sc.name="Ayaori / Rotor"
    sc.render.engine="CYCLES"
    sc.cycles.device="CPU"
    sc.cycles.samples=24 if draft else 70
    sc.cycles.use_adaptive_sampling=True
    sc.cycles.adaptive_threshold=.012 if not draft else .04
    sc.cycles.adaptive_min_samples=16
    sc.cycles.use_denoising=False
    sc.cycles.max_bounces=4
    sc.cycles.sample_clamp_indirect=2
    sc.cycles.seed=19
    sc.render.image_settings.file_format='PNG'
    sc.render.image_settings.color_mode='RGBA'
    sc.render.image_settings.color_depth='8'
    sc.render.image_settings.compression=70
    sc.render.resolution_percentage=100
    sc.view_settings.view_transform="AgX"
    sc.view_settings.look="AgX - Medium High Contrast"
    sc.world=bpy.data.worlds.new("Graphite soft room")
    sc.world.use_nodes=True
    world=sc.world.node_tree.nodes["Background"]
    world.inputs[0].default_value=(.51,.59,.78,1)
    world.inputs[1].default_value=.31
    bpy.context.preferences.filepaths.save_version=0

    def group(name):
        col=bpy.data.collections.new(name)
        sc.collection.children.link(col)
        return col
    studio=group("01    Studio   /   lights, lenses & table")
    base=group("02    Chassis   /   inverted triangle")
    main=group("03    Mechanism")
    accent=group("04    Details")

    def material(name,rgb,metal,rough,grain=None):
        m=bpy.data.materials.new(name)
        m.diffuse_color=(*rgb,1);m.use_nodes=True
        g=m.node_tree
        def add(kind,x,y):
            node=g.nodes.new("ShaderNode"+kind);node.location=x,y;return node
        bs=g.nodes.get("Principled BSDF")
        for key,v in (("Base Color",(*rgb,1)),("Roughness",rough),("Metallic",metal),
            ("Coat Weight",0.),("Transmission Weight",0.)):
            bs.inputs[key].default_value=v
        if grain:
            tex=add("TexCoord",-1160,0)
            stretch=add("VectorMath",-965,0);stretch.operation="MULTIPLY"
            stretch.inputs[1].default_value=grain
            noise=add("TexNoise",-715,0)
            noise.inputs["Scale"].default_value=1
            noise.inputs["Detail"].default_value=2
            noise.inputs["Roughness"].default_value=.52
            control=add("MapRange",-470,30)
            control.inputs[3].default_value=max(rough-.115,.21)
            control.inputs[4].default_value=rough+.145
            bump=add("Bump",-530,-195)
            bump.inputs["Strength"].default_value=.14
            bump.inputs["Distance"].default_value=.0022
            g.links.new(tex.outputs["Object"],stretch.inputs[0])
            g.links.new(stretch.outputs[0],noise.inputs["Vector"])
            g.links.new(noise.outputs["Fac"],control.inputs[0])
            g.links.new(control.outputs[0],bs.inputs["Roughness"])
            g.links.new(noise.outputs["Fac"],bump.inputs["Height"])
            g.links.new(bump.outputs["Normal"],bs.inputs["Normal"])
        return m

    graphite=material("Basalt   /   powder-coated aluminium",(.024,.031,.044),.55,.47,(190,190,190))
    onyx=material("Shadow   /   microcellular black",(.006,.008,.012),.21,.55)
    tumbler=material("Tumbled titanium",(.17,.205,.251),.87,.397,(4,210,120))
    tin=material("Nickel   /   brushed silver",(.54,.603,.63),.92,.34,(6,210,140))
    silk=material("Ceramic    /    bead-blasted bone",(.69,.73,.77),.43,.424,(150,150,150))
    burnt=material("Saffron   /   solid anodized",(.965,.198,.006),.58,.397,(100,140,130))
    ink=material("Iron black",(.017,.022,.031),.65,.43)
    desk=material("Studio mat",(.028,.033,.043),.19,.69,(152,152,152))
    def mesh(col,name,verts,faces,mat,b=0.,segments=3):
        data=bpy.data.meshes.new(name)
        data.from_pydata(verts,[],faces);data.update()
        ob=bpy.data.objects.new(name,data);col.objects.link(ob)
        data.materials.append(mat)
        if b:
            for f in data.polygons:f.use_smooth=True
            mod=ob.modifiers.new("Machined chamfer","BEVEL")
            mod.width=b;mod.segments=segments;mod.limit_method="ANGLE"
            mod.angle_limit=math.radians(26)
            mod.profile=.46;mod.harden_normals=True
            mod.use_clamp_overlap=False
            norm=ob.modifiers.new("Face-weighted normals","WEIGHTED_NORMAL")
            norm.keep_sharp=True
        return ob

    def rounded(pts,trim=.05,steps=12):
        f=list(map(Vector,pts));out=[]
        for i,c in enumerate(f):
            prev=f[(i-1)%len(f)];nxt=f[(i+1)%len(f)]
            t=(trim[i] if isinstance(trim,(list,tuple)) else trim)
            if t==0:
                out.append(c);continue
            a=c+(prev-c).normalized()*min(t,.49*(prev-c).length)
            b=c+(nxt-c).normalized()*min(t,.49*(nxt-c).length)
            for k in range(steps+1):
                u=k/steps
                out.append(a*(1-u)**2+c*2*(1-u)*u+b*u*u)
        return out

    def plate(col,name,pts,z0,z1,m,b,trim=0.,center=(0,0),angle=0.,segments=3):
        def point(p,z):return (*p,z(*p) if callable(z) else z)
        pts=rounded(pts,trim) if trim else list(map(Vector,pts))
        n=len(pts)
        if sum(pt.x*pts[(i+1)%n].y-pt.y*pts[(i+1)%n].x for i,pt in enumerate(pts))<0:
            pts.reverse()
        verts=[point(p,z) for z in (z0,z1) for p in pts]
        faces=[list(reversed(range(n))),list(range(n,n*2))]+[(i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n)]
        ob=mesh(col,name,verts,faces,m,b,segments)
        ob.location=(*center,0);ob.rotation_euler.z=angle
        return ob

    cy=.235
    def tria(col,name,d,z0,z1,m,b,r=.50):
        return plate(col,name,[(-sqrt(3)*d,d),(0,-2*d),(sqrt(3)*d,d)],z0,z1,m,b,r*d,(0,cy))

    # Broad shoulder up, rounded vertex down. A single physical housing.
    tria(base,"01   lower shoe",.806,-.208,-.111,ink,.028,.71)
    tria(base,"02   ground titanium shoulder",.821,-.156,-.027,tumbler,.025,.73)
    tria(base,"03   cut light line",.815,-.042,-.001,tin,.012,.72)
    tria(base,"04   upper face",.794,-.014,.075,graphite,.024,.69)


    tria(main,"01   rotor well",.712,.071,.091,onyx,.008,.677)
    for i,angle in enumerate([0,-2*pi/3,2*pi/3]):
        n0=.259;d=.681
        def x(y,k):return (k+y*.5)*2/sqrt(3)
        pts=[(-x(n0,.204),n0),(x(n0,d),n0),(x(d,d),d),(-x(d,.204),d)]
        top=lambda x,y:.268+.076*x-.069*y
        plate(main,["Warp","Weft","Shuttle"][i],pts,.092,top,
              [silk,tin,tumbler][i],.019,[.101,.102,.473,.123],(0,cy),angle,segments=2)
    tria(main,"02   detent",.207,.083,.162,ink,.023,.55)
    tria(accent,"03   cue",.148,.142,.197,burnt,.013,.73)


    def lamp(name,xyz,power,size,aspect,rgb):
        light=bpy.data.lights.new(name,"AREA")
        light.energy=power;light.color=rgb;light.shape="RECTANGLE"
        light.size=size;light.size_y=size*aspect
        ob=bpy.data.objects.new(name,light);studio.objects.link(ob)
        ob.location=xyz;ob.rotation_euler=(-Vector(xyz)).to_track_quat("-Z","Y").to_euler()
    lamp("01   ivory window",(-2.3,1.55,4.7),274,3.28,.78,(1,.91,.80))
    lamp("02   horizon cut",(2.85,1.2,1.85),207,2.9,.286,(.68,.78,1))
    lamp("03   edge kicker",(-2.5,-1.7,.84),64,1.5,.26,(1.,.79,.65))
    lamp("04   bounce",(.67,-2.4,4.2),82,2.1,1.3,(.92,.94,1))
    lamp("05   strip card",(1.90,1.82,5.4),56,2.2,.11,(.85,.92,1))
    table=mesh(studio,"Table   /   hero only",[(-20,-20,-.211),(20,-20,-.211),(20,20,-.211),(-20,20,-.211)],[(0,1,2,3)],desk)
    camera=bpy.data.objects.new("Camera",bpy.data.cameras.new("Product lens"))
    camera.data.type="ORTHO";studio.objects.link(camera);sc.camera=camera
    def compose(pos,target,scale,size,alpha):
        camera.location=pos
        camera.rotation_euler=(Vector(target)-Vector(pos)).to_track_quat("-Z","Y").to_euler()
        camera.data.ortho_scale=scale
        table.hide_render=alpha
        sc.render.film_transparent=alpha
        sc.render.resolution_x=sc.render.resolution_y=size

    def render(label):
        sc.render.filepath=str(folder/(letter+"-"+label+".png"))
        bpy.ops.render.render(write_still=True)

    def save(label):
        sc.render.filepath="//"+letter+"-"+label+".png"
        sc["Artwork"]="Ayaori / mark study 02 / "+sc.name.split(" / ")[-1]
        sc["License"]="GPL-3.0-only"
        for scr in bpy.data.screens:
            for area in scr.areas:
                if area.type=="VIEW_3D":
                    view=area.spaces.active
                    view.region_3d.view_perspective="CAMERA"
                    view.region_3d.view_camera_zoom=10
                    view.overlay.show_overlays=False
                    view.shading.color_type="MATERIAL"
        bpy.ops.wm.save_as_mainfile(filepath=str(folder/(letter+"-Source.blend")),compress=True)

    if layers:
        compose((0,0,7),(0,0,0),2.62,640,True)
        sc.cycles.samples=48
        sc.cycles.adaptive_min_samples=12
        sc.cycles.adaptive_threshold=.028
        blades=["Warp","Weft","Shuttle","03   cue"]
        meshes=[o for o in sc.objects if o.type=="MESH" and not o.hide_render]
        for layer in ["Base",*blades]:
            for obj in meshes:
                obj.visible_camera=obj.name not in blades if layer=="Base" else obj.name==layer
            render(layer if layer!="03   cue" else "Light")
        return

    compose((-.22,-2.30,7.7),(0,-.045,.05),3.12,496 if draft else 600,False)
    save("Hero")
    render("Hero")
    compose((0,0,7),(0,0,0),2.62,352 if draft else 512,True)
    render("Front")


if __name__=="__main__":
    args=sys.argv[sys.argv.index("--")+1:]
    if len(args) not in (1,2) or (len(args)==2 and args[1] not in ("proof","layers")):
        raise SystemExit("Supply an output directory and optionally: proof or layers")
    dest=Path(args[0]).resolve()
    dest.mkdir(exist_ok=True,parents=True)
    build(dest,"proof" in args[1:],"layers" in args[1:])
