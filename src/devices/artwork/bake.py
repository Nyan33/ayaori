# SPDX-License-Identifier: GPL-3.0-only
"""Original rack hardware for Ayaori. Blender 4.3.2, Cycles CPU.
Run: blender -b --factory-startup --python-exit-code 1 -P bake.py -- OUTPUT_DIRECTORY [quick]
"""
import bpy
import runpy
import sys
from pathlib import Path
from math import sin, cos, radians, tau

root = Path(__file__).resolve().parents[3]
args = sys.argv[sys.argv.index("--")+1:]
out = Path(args[0]).resolve()
out.mkdir(parents=True, exist_ok=True)
quick = "quick" in args
kit = runpy.run_path(str(root / "make_knob.py"), run_name="ayaori_knob")
sc, cam, aim, bar, item, group, turned, surface, photo, mesh = [
    kit[k] for k in ("sc","cam","aim","bar","item","group","turned","surface","photo","mesh")]
cap, liner, rubber, dark, edge, amber, panel, plate, base, unit, major = [
    kit[k] for k in ("cap","liner","rubber","dark","edge","amber","panel","faceplate","base","unit","major")]
matte = surface("Hard anodized graphite",(.052,.059,.069),.54,.48)
silicone = surface("Acoustic silicone",(.029,.032,.039),.12,.56)
brass = surface("Brushed aluminium • champagne",(.28,.225,.161),.76,.39)
dim = surface("Smoked light pipe",(.24,.25,.25),.28,.45)
lit = surface("Honey amber • diffuser",(.98,.41,.068),.14,.32,1.94)
dead = surface("Light pipe • asleep",(.059,.062,.064),.38,.47)
ink = surface("Dry transfer • silver",(.54,.56,.58),.1,.58)
sc.name = "Ayaori • Insert rack controls"
sc.cycles.samples = 8 if quick else 56
sc.cycles.filter_width = 1.3

def block(col, name, x, y, z, width, length, height, mat, radius=.025):
    ob = bar(col, name, 0, 0, z, width, length, height, mat, radius)
    ob.location.x, ob.location.y = x, y
    return ob

def pipe(col, name, points, radius, mat):
    curve = bpy.data.curves.new(name, 'CURVE')
    curve.dimensions = '3D'
    curve.bevel_depth = radius
    curve.bevel_resolution = 4
    curve.use_fill_caps = True
    tube = curve.splines.new('POLY')
    tube.points.add(len(points)-1)
    for pt, xyz in zip(tube.points, points):
        pt.co = (*xyz,1)
    ob = item(col,name,curve)
    curve.materials.append(mat)
    return ob

def power(on):
    col = group("Power • " + ("engaged" if on else "bypass"))
    turned(col,"Press-fit socket",[
        (.754,0,dark),(.803,.012,liner),(.808,.022,edge),(.792,.04,edge),
        (.773,.046,liner),(.744,.046,dark),(.732,.036,dark),(.698,.015,dark),
        (.653,.018,dark),(.644,.043,rubber)])
    lift = .0 if on else .069
    turned(col,"Backlit membrane",[
        (.59,.024,rubber),(.646,.035,rubber),(.665,.06,rubber),
        (.665,.112+lift,silicone),(.654,.15+lift,silicone),
        (.623,.184+lift,matte),(.572,.205+lift,matte),(.508,.214+lift,matte),
        (.498,.215+lift,matte)])
    z = .207 + lift
    stroke = lit if on else dim
    points = [(.265*sin(radians(40+280*i/80)), .265*cos(radians(40+280*i/80))-.032,z)
              for i in range(81)]
    pipe(col,"Standby • return",points,.044,stroke)
    pipe(col,"Standby • key",[(0,.357,z),(0,.007,z)],.046,stroke)
    return col

def switch(on):
    col = group("Sync latch • " + ("right" if on else "left"))
    block(col,"Socket",0,0,.026,2.38,1.256,.112,liner,.056)
    block(col,"Inset",0,0,.047,2.30,1.184,.098,dark,.048)
    block(col,"Slide bed",0,0,.068,2.14,1.006,.072,plate,.036)
    sign = 1 if on else -1
    x = sign*.485
    for i in (-1,1):
        block(col,"Guide",0,.45*i,.103,2.,.02,.016,liner,.007)
    # Backlit contact revealed by the sliding thumb.
    block(col,"Light well",-x,0,.117,.679,.225,.04,dark,.02)
    block(col,"Diffuser",-x,0,.129,.591,.128,.057,lit if on else dead,.026)
    block(col,"Elastomer boot",x,0,.151,1.068,1.026,.206,rubber,.1)
    block(col,"Chamfer",x,0,.236,1.019,.981,.18,edge,.09)
    block(col,"Thumb",x,0,.277,.967,.94,.171,matte,.081)
    for i in (-1,0,1):
        block(col,"Contact rib",x+i*.144,0,.358,.062,.546,.038,silicone,.018)
    return col

power_off, power_on, sync_off, sync_on = power(False),power(True),switch(False),switch(True)
items = [power_off,power_on,sync_off,sync_on]
def show(cols):
    for col in [panel,base,unit]+items:
        col.hide_render = col.hide_viewport = col not in cols
def camera(width, height, span, angle, target, azimuth=0):
    sc.render.resolution_x = width
    sc.render.resolution_y = height
    cam.data.ortho_scale = span
    a, b = radians(angle),radians(azimuth)
    cam.location = (target[0]+sin(b)*sin(a)*10, target[1]-cos(b)*sin(a)*10, target[2]+cos(a)*10)
    aim(cam,target)

if not quick:
    for button, name in zip(items,["power-off","power-on","sync-off","sync-on"]):
        show([button])
        wide = button in (sync_on,sync_off)
        camera(224 if wide else 160,128 if wide else 160,2.63 if wide else 1.91,9,(0,0,.138))
        sc.render.film_transparent = True
        photo(out / (name+".png"),31)

def place(col,x,y,scale):
    for obj in col.objects:
        obj.location = obj.location * scale
        obj.location.x += x
        obj.location.y += y
        obj.scale = (scale,scale,scale)

def ink_text(label,x,y,w):
    text = bpy.data.curves.new("Legend • "+label,"FONT")
    text.body = label
    text.size = w
    text.space_character = 1.17
    text.align_x = "CENTER"
    text.align_y = "CENTER"
    text.materials.append(ink)
    ob = item(panel,"Legend",text)
    ob.location = (x,y,.006)

show(items+[base,unit,panel])
place(power_on, -2.35,.67,.486)
place(power_off, -2.35,-.67,.486)
place(sync_on, 2.43,.67,.65)
place(sync_off, 2.43,-.67,.65)
block(panel, "Panel groove",-1.56,0,.001,.018,2.53,.014,dark,.005)
block(panel, "Panel groove",1.397,0,.001,.018,2.53,.014,dark,.005)
ink_text("FEEDBACK",0,-1.272,.163)
ink_text("SYNC",2.43,1.258,.162)
ink_text("PING PONG",2.43,-1.276,.162)
ink_text("INSERT",-2.35,1.255,.16)
ink_text("MONO",-2.35,-1.25,.16)
sc.render.film_transparent = False
camera(960 if quick else 1600,480 if quick else 800,7.15,26,(.095,0,.03),-9)
sc.frame_set(21)
if not quick:
    bpy.ops.wm.save_as_mainfile(filepath=str(out/"ayaori-controls.blend"),compress=True)
photo(out / ("controls-preview.png" if quick else "ayaori-rack-hardware.png"),21)
