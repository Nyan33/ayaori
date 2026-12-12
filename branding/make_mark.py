# SPDX-License-Identifier: GPL-3.0-only
"""Pickup. Blender 4.3 / Cycles CPU. No add-ons, textures or HDRI files.

blender --factory-startup -b -t 6 --python-exit-code 1 -P branding/make_mark.py -- out [proof]
"""
import bpy
import sys
import math
from math import cos,sin,pi,sqrt
from mathutils import Vector
from pathlib import Path


def build(letter,folder,draft):
    small=letter in ("B16","B32")
    tiny=letter=="B16"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc=bpy.context.scene
    sc.name="Ayaori / "+{"B":"Pickup","B16":"Pickup · optical 16","B32":"Pickup · optical 32"}[letter]
    sc.render.engine="CYCLES"
    sc.cycles.device="CPU"
    sc.cycles.samples=24 if draft else 48 if small else 144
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

    def material(name,rgb,metal,rough,grain=None,radial=False):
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
        if radial:
            tangent=add("Tangent",-340,-560);tangent.axis='Z';tangent.direction_type="RADIAL"
            g.links.new(tangent.outputs[0],bs.inputs["Tangent"])
            bs.inputs["Anisotropic"].default_value=.71
        return m

    graphite=material("Basalt   /   powder-coated aluminium",(.024,.031,.044),.55,.47,(190,190,190))
    onyx=material("Shadow   /   microcellular black",(.006,.008,.012),.21,.55)
    tumbler=material("Tumbled titanium",(.17,.205,.251),.87,.397,(4,210,120))
    tin=material("Nickel   /   brushed silver",(.54,.603,.63),.92,.34,(6,210,140))
    silk=material("Ceramic    /    bead-blasted bone",(.69,.73,.77),.43,.424,(150,150,150))
    edge=material("Rhodium   /   diamond skim",(.47,.523,.63),.95,.265)
    burnt=material("Saffron   /   solid anodized",(.965,.198,.006),.58,.397,(100,140,130))
    ink=material("Iron black",(.017,.022,.031),.65,.43)
    desk=material("Studio mat",(.028,.033,.043),.19,.69,(152,152,152))
    disc=material("Radial record",(.023,.026,.038),.79,.278,None,True)
    def groove(material):
        # Radial press; fine and broad variation come from the shader, no bitmap.
        g=material.node_tree
        def add(kind,x,y):
            node=g.nodes.new("ShaderNode"+kind);node.location=x,y;return node
        bs=g.nodes.get("Principled BSDF")
        bs.inputs["Anisotropic"].default_value=.94
        coord=add("TexCoord",-1140,120)
        rings=add("TexWave",-880,120);rings.wave_type="RINGS";rings.rings_direction="Z"
        rings.inputs["Scale"].default_value=38.
        g.links.new(coord.outputs["Object"],rings.inputs["Vector"])
        bump=add("Bump",-344,-290)
        bump.inputs["Strength"].default_value=.125
        bump.inputs["Distance"].default_value=.00047
        g.links.new(rings.outputs["Fac"],bump.inputs["Height"])
        g.links.new(bump.outputs["Normal"],bs.inputs["Normal"])
        rough=add("MapRange",-499,100)
        rough.inputs[3].default_value=.218
        rough.inputs[4].default_value=.319
        g.links.new(rings.outputs["Fac"],rough.inputs[0])
        g.links.new(rough.outputs[0],bs.inputs["Roughness"])
    groove(disc)
    turned=material("Turned magnesium",(.49,.53,.58),.88,.34,None,True)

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

    def cyl(col,name,xy,r,z0,z1,m,b=0.,steps=160):
        return plate(col,name,[(r*cos(a*2*pi/steps),r*sin(a*2*pi/steps)) for a in range(steps)],z0,z1,m,b,center=xy)

    def ring(col,name,xy,r,inside,z0,z1,m,b=0.,steps=192):
        verts=[(rho*cos(k*2*pi/steps),rho*sin(k*2*pi/steps),z) for rho,z in [(r,z0),(r,z1),(inside,z1),(inside,z0)] for k in range(steps)]
        faces=[]
        for i in range(4):
            for k in range(steps):
                def v(a,d):return a%4*steps+d%steps
                faces.append((v(i,k),v(i,k+1),v(i+1,k+1),v(i+1,k)))
        ob=mesh(col,name,verts,faces,m,b)
        ob.location=(*xy,0)
        return ob

    def bar(col,name,a,b,w,z0,z1,m,bevel,trim=0.):
        a=Vector(a);b=Vector(b);d=b-a
        l=d.length*.5
        return plate(col,name,[(-l,-w/2),(l,-w/2),(l,w/2),(-l,w/2)],z0,z1,m,bevel,trim,(a+b)*.5,math.atan2(d.y,d.x))

    # Broad shoulder up, rounded vertex down. A single physical housing.
    tria(base,"01   lower shoe",.806,-.208,-.111,ink,.028,.71)
    tria(base,"02   ground titanium shoulder",.821,-.156,-.027,tumbler,.025,.73)
    tria(base,"03   cut light line",.815,-.042,-.001,tin,.012,.72)
    tria(base,"04   upper face",.746 if tiny else .765 if small else .794,-.014,.075,graphite,.024,.69)


    if letter=="B":
        c=(-.086,.278)
        cyl(main,"01   spindle recess",c,.713,.070,.088,onyx,.006)
        cyl(main,"02   turntable rim",c,.695,.081,.167,turned,.015)
        cyl(main,"03   recessed bed",c,.634,.157,.178,onyx,.006)
        cyl(main,"04   lacquer record",c,.608,.176,.208,disc,.008)
        for i,(r,w) in enumerate([(.577,.006),(.499,.004),(.473,.003),(.417,.006),(.347,.005),(.29,.006)]):
            ring(main,"05   band %02d"%(i+1),c,r,r-w,.206,.2086,ink,.0007)
        cyl(main,"06   centre",c,.246,.205,.226,burnt,.009)
        d=.093
        plate(accent,"07   shaped spindle seat",[(-sqrt(3)*d,d),(0,-2*d),(sqrt(3)*d,d)],.223,.232,onyx,.003,.58*d,c)
        cyl(main,"07   mounting boss",c,.061,.229,.242,tumbler,.004)
        cyl(main,"08   arbor",c,.042,.235,.273,turned,.009)
        hub=(.794,.737)
        cyl(main,"09   pivot pocket",hub,.199,.073,.11,onyx,.012)
        cyl(main,"10   pivot mount",hub,.164,.10,.269,graphite,.019)
        cyl(main,"11   pivot",hub,.14,.252,.292,turned,.012)
        shape=[(.734,.815),(.871,.748),(.525,-.007),(.195,-.187),(.119,-.066),(.411,.094)]
        plate(main,"12   one-piece tonearm",shape,.284,.363,tin,.016,[.04,.04,.067,.028,.028,.049])
        cyl(main,"13   knuckle",hub,.11,.335,.396,turned,.013)
        cyl(main,"14   knuckle island",hub,.067,.393,.402,ink,.003)
        bar(main,"15   pickup head",(.371,.007),(.035,-.19),.236,.246,.396,silk,.018,.052)
        bar(accent,"16   cantilever",(.091,-.154),(-.021,-.222),.162,.238,.37,burnt,.014,.028)
        bar(main,"17   relief",(.278,-.047),(.213,-.088),.026,.394,.399,tumbler,.002,.006)
        bar(main,"18   switch pocket",(-.205,-.618),(.205,-.618),.162,.069,.101,onyx,.009,.071)
        bar(main,"19   steel channel",(-.182,-.618),(.182,-.618),.117,.097,.113,tumbler,.007,.055)
        bar(main,"20   slot",(-.156,-.618),(.156,-.618),.035,.112,.116,onyx,.001,.012)
        bar(accent,"21   cue selector",(-.133,-.618),(.026,-.618),.137,.113,.171,burnt,.011,.026)
        for i in range(3):
            x=-.09+i*.038
            bar(accent,"22   cue grip %d"%i,(x,-.659),(x,-.576),.015,.168,.18,burnt,.003,.004)
        for i in range(-2,3):
            x=i*.067
            bar(accent,"22   selector scale "+str(i),(x,-.74),(x,-.717 if i!=0 else -.707),.009,.073,.077,tin,.001,.002)
        # Two strobe indices in a machined recess.
        bar(accent,"23   strobe well",(-1.028,.815),(-.827,.815),.089,.072,.091,onyx,.008,.039)
        for i,m in enumerate([burnt,tumbler]):
            cyl(accent,"24   strobe %d"%i,(-.97+i*.079,.815),.026,.088,.099,m,.004)

    else:
        # Optical masters for the two smallest slots. Rendered with the
        # same geometry and lighting family, *not* pixel-painted reductions.
        c=(-.087,.235)
        cyl(main,"01   rim",c,.692,.070,.165,silk,.008)
        cyl(main,"02   record",c,.586 if tiny else .612,.163,.208,onyx,.006)
        cyl(main,"03   label",c,.30 if tiny else .279,.205,.226,burnt,.005)
        if not tiny:
            cyl(main,"04   centre",c,.068,.221,.247,onyx,.004)
        hub=(.778,.69)
        cyl(main,"05   mount",hub,.184,.073,.29,onyx,.018)
        shape=[(.698,.762),(.882,.717),(.552,-.029),(.19,-.231),(.083,-.066),(.4,.1)]
        plate(main,"06   tonearm",shape,.284,.363,silk,.012,.05)
        cyl(main,"07   pivot",hub,.143,.331,.392,silk,.009)
        if not tiny:
            cyl(main,"08   pivot centre",hub,.071,.388,.411,ink,.006)
        bar(main,"09   cartridge",(.363,.003),(.0,-.213),.256,.246,.396,silk,.018,.052)
        if not tiny:
            bar(accent,"10   cantilever",(.06,-.18),(-.048,-.247),.188,.238,.37,burnt,.014,.028)
            bar(main,"11   switch",(-.199,-.632),(.199,-.632),.151,.069,.101,onyx,.009,.071)
            bar(accent,"12   cue",(-.134,-.635),(.05,-.635),.139,.093,.173,burnt,.01,.024)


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

    if not small:
        compose((-.22,-2.30,7.7),(0,-.045,.05),3.12,496 if draft else 1152,False)
        save("Hero")
        render("Hero")
    compose((0,0,7),(0,0,0),2.62,256 if small else 352 if draft else 768,True)
    if small: save("Front")
    if not draft and not small:sc.cycles.samples=80
    render("Front")


if __name__=="__main__":
    args=sys.argv[sys.argv.index("--")+1:]
    if len(args) not in (1,2) or (len(args)==2 and args[1]!="proof"):
        raise SystemExit("Supply an output directory and optionally: proof")
    dest=Path(args[0]).resolve()
    dest.mkdir(exist_ok=True,parents=True)
    for variant in ("B","B16","B32"):
        build(variant,dest,len(args)>1)
