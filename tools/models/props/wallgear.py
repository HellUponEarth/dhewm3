"""Equipment that hangs on walls: panel with a screen beside doors, ventilation heaters, emergency pull handle. They face -y."""
from kit import *
from office import rr, slab, frame_at, X, Y, Z
from vending import front_slab, hole, vents
from washroom import disc, screws
from furniture import bent, over, size, bezel, UV, GUI, lay, grille

PANEL = (GUI, (-5.95, -1.54, -8.68), (8.12, -1.54, -8.68), (8.12, -1.54, 4.91), (-5.95, -1.54, 4.91), UV); GLOW = 'textures/base_door/doorlight'
STRIP = [(-7.2, -.9, 0), (10.25, -.9, .76), (11.91, .83, .82), (11.91, 5.53, .94), (10.8, 8.0, 1)]
def panel_lit():
    yield PANEL
    for (x0, y0, u0), (x1, y1, u1) in zip(STRIP, STRIP[1:]): yield (GLOW, (x0, y0, 8.02), (x1, y1, 8.02), (x1, y1, 9.62), (x0, y0, 9.62), ((u0, 0), (u1, 0), (u1, 1), (u0, 1)))
def panel():
    """26 x 9.5 x 23 control panel; a light strip runs round its corner"""
    q = [(-13.5, 8), (-13.5, 3.5), (-12, .2), (-9.1, -1.3), (10.4, -1.3), (12.5, .8), (12.5, 5.6), (11.1, 8)]; P = []; lay2 = lambda k: [(x*k, 3+(y-3)*k) for x, y in q]
    for z0, z1, m in ((-11.5, 7.5, 'paint'), (10.1, 11.4, 'paint')): P.append(slab('body', q, z0, z1, m, .3, 3))
    P.append(slab('groove', [(-13.1, 8), (-13.1, 3.6), (-11.8, .6), (-9, -.8), (-7.7, -.8), (-7.6, -.4), (10.05, -.4), (11.4, 1.0), (11.4, 5.4), (10.3, 8)], 7.2, 10.3, 'dark', .05, 1)); P.append(slab('stop', [(-13.4, 8), (-13.4, 3.5), (-11.9, .3), (-9.05, -1.2), (-7.5, -1.2), (-7.5, 3), (-7.5, 8)], 7.4, 10.2, 'frame', .15))
    P += over(PANEL, bezel(*size(PANEL), 1.2, .5)); P += [slab('sole', [(x*.97, 3+(y-3)*.95) for x, y in q], -11.9, -11.4, 'rubber', .05, 1)]
    P += [front_slab('col', rr(-8.7, -9.9, -7.7, 6.2, .3), -1.6, -1.0, 'frame', .1)]+[front_slab('key', rr(-8.5, z, -7.9, z+1.1, .1), -1.75, -1.4, 'lamp' if i == 3 else 'dark', .05, 1) for i, z in enumerate((-8.8, -6.8, -4.8, -2.8, -.8, 1.2, 3.2))]; P += screws([(x, -1.3, z) for x in (-8.9, 9.8) for z in (-10.8, 6.9)], (0, -1, 0), .28)
    s = (Vector((12.5, 3.2, -11.5)), Vector((0, 1, 0)), Vector((0, 0, 19)), 4.8); P += lay(s, 0, 11.5, [slab('door', rr(-1.9, -5.6, 1.9, 5.6, .4), -.2, .28, 'frame', .12), slab('pull', rr(-1.1, -.4, 1.1, .4, .3), .2, .5, 'steel', .08)])+lay(s, 0, 3.2, [slab('v', rect(-1.7, -1.6+k*.8, 1.7, -1.25+k*.8), -.2, .15, 'dark', .04, 1) for k in range(5)])
    l = (Vector((-12.75, 1.85, -11.5)), Vector((.41, -.91, 0)), Vector((0, 0, 19)), 3.6); P += lay(l, 0, 9.5, [slab('strap', rr(-1.2, -7, 1.2, 7, .4), -.2, .22, 'frame', .1)]+[bolt((0, v, .2), Z, .4, .22) for v in (-5.8, 5.8)]+[slab('tag', rect(-.8, -1.8, .8, 1.8), .15, .3, 'accent', .03, 1)])
    P += vents(-5.4, 8.2, -11.2, 3, .55, -1.2, .4, .35, 'dark'); return join('techdrpanel1', P)

def heater():
    """111 x 12 x 51 ventilation unit: bulging hatch, louvres below, small control unit on the left"""
    P = []; b = plate('body', [(.3, -25.5), (-5.1, -25.5), (-8.7, -23), (-8.7, 23), (-5.5, 26), (.3, 26)], -52.4, 52.4, 'paint'); cut(b, hole(rr(-43.5, -23.2, 42.5, -6.6, 1.6), -12, -5.2), hole(rr(-44, 11, -25.6, 23, 1), -12, -7.6), hole(rr(-41.4, -2, -28.4, 6, .8), -12, -6.6)); P.append(bevel(b, .3, 3, 25))
    for s in (-1, 1): c = plate('cheek', [(.3, -25), (-7.6, -25), (-10, -22.6), (-10, 23.6), (-7.6, 26), (.3, 26)], *sorted((s*52.2, s*55.2)), 'frame'); P.append(bevel(c, .4, 3, 25)); P += [bolt((s*55.1, -5, z), (s, 0, 0), .8, .5) for z in (-19, 0, 19)]+[front_slab('bracket', rect(s*49.4-1, z, s*49.4+1, z+6.4, .3), -9.2, -8.5, 'steel', .15) for z in (-3, 14)]+[front_slab('rail', rr(s*50.2-.6, -2, s*50.2+.6, 19, .4), -9.5, -8.9, 'steel', .15), front_slab('plaque', rect(s*47.6-1.7, -16.5, s*47.6+1.7, -9.5, .3), -9.0, -8.5, 'accent', .08, 1)]
    P.append(plate('dark', rect(-5.3, -23.4, -3, -6.4), -43.6, 42.6, 'dark')); f = front_slab('ventrim', rr(-45, -24.0, 44, -5.4, 2.2), -9.3, -8.2, 'frame', .3, 3); cut(f, hole(rr(-43.2, -22.5, 42.2, -6.9, 1.2), -12, -5)); P.append(f); P += [bevel(plate('louvre', [(-5.4, z+.4), (-8.6, z-1.2), (-8.9, -.9+z), (-8.7, z-.5), (-5.4, z+1.1)], -43, 42, 'paint'), .08, 1, 20) for z in [-20.8+i*2.3 for i in range(6)]]+[front_slab('stay', rect(x-.6, -22.8, x+.6, -6.6), -9.0, -6, 'frame', .12, 1) for x in (-22, 0, 21)]
    # hatch
    h = loft('house', [[(x, y, z) for x, z in rr(-17.5+d, -4.0+d, 42.5-d, 24.6-d, 3)] for y, d in ((-8.2, 0), (-10.6, 0), (-11.4, 1.1))], 'frame'); cut(h, hole(rr(-14.3, -1.0, 39.3, 21.6, 1.8), -14, -9.6)); P.append(bevel(h, .18, 2, 25)); P += [front_slab('bar', rr(-12, z-.9, 37, z+.9, .5), -11.75, -11.0, 'steel', .18) for z in (23.0, -2.4)]
    up = loft('leaf', [[(x, y, z) for x, z in rect(-13.4+d, 7.2+d, 38.4-d, 21.0-d, 1.8)] for y, d in ((-9.4, 0), (-11.0, 0), (-11.5, .6))], 'paint'); lo = loft('leaf', [[(x, y, z) for x, z in rect(-13.4+d, -.4+d, 38.4-d, 6.7-d, 1.4)] for y, d in ((-9.4, 0), (-10.9, 0), (-11.3, .5))], 'paint')
    cut(up, *[loft('c', [[(cx+s*(x*.7-z*.7), y, 14.2+x*.7+z*.7) for x, z in rect(-4.2, -.42, 4.2, .42)] for y in (-13, -11.0)], 'dark') for cx in (12.5,) for s in (1, -1)]); cut(lo, hole(rr(8.8, 2.2, 16.2, 4.6, .4), -13, -10.5)); P += [bevel(up, .16, 2, 25), bevel(lo, .16, 2, 25), front_slab('grab', rr(9.4, 3.9, 15.6, 4.7, .3), -11.4, -10.4, 'steel', .1)]
    P += [front_slab('band', [(x+c*(z-14.1)**2*.03, z) for z in (8.4, 11, 14.1, 17, 19.8)]+[(x+3+c*(z-14.1)**2*.03, z) for z in (19.8, 17, 14.1, 11, 8.4)], -11.62, -11.3, 'lamp', .04, 1) for x, c in ((1.5, 1), (20.5, -1))]
    for a in (-9.4, 19.4): P += [front_slab('hazard', [(a+k*3.4, .7), (a+1.7+k*3.4, .7), (a+3.6+k*3.4, 5.5), (a+1.9+k*3.4, 5.5)], -11.42, -11.1, 'lamp', .03, 1) for k in range(4)]
    P += screws([(x, -11.4, z) for x in (-10.8, 36) for z in (9.6, 18.8)], (0, -1, 0), .5)+[bolt((x, -8.65, z), (0, -1, 0), .7, .4) for x in (-49.8, -22) for z in (10, -4) if x < -40 or z > 0]
    # control unit and latch
    u = front_slab('unit', rr(-43, 11.8, -26.6, 22.4, .9), -9.8, -7.5, 'frame', .25, 3); cut(u, hole(rr(-41.4, 13, -28.2, 17.2, .5), -12, -8.9)); P.append(u); P += [front_slab('flap', rr(-40.8, 13.4, -28.8, 16.8, .4), -9.2, -8.8, 'dark', .1), front_slab('screen', rect(-41, 18.2, -33.6, 21.2), -10.0, -9.6, 'lamp', .06, 1)]+[bevel(cyl('knob', (x, -9.7, 19.7), (0, -1, 0), .9, .8, 24, 'dark'), .12, 2) for x in (-31.6, -28.9)]
    P += [front_slab('well', rr(-41, -1.6, -28.8, 5.6, .6), -6.9, -6.4, 'dark', .05, 1), bent('lever', [(-39.8, -7, 2.6), (-39.8, -9.2, 2.6), (-30, -9.2, 2.6), (-30, -7, 2.6)], .75, .9, 'steel', 18)]+[front_slab('tick', rect(-38+k*3.1, 7.4, -36.4+k*3.1, 7.9), -8.95, -8.6, 'lamp', .02, 1) for k in range(3)]; return join('heater', P)

def heater2():
    """112 x 9 x 25 low ventilation unit: smooth cover with long slots, dark duct below"""
    P = []; b = plate('body', [(.2, -20.7), (-6.5, -20.7), (-8.3, -18.1), (-8.3, -2.7), (-6.5, 0), (.2, 0)], -53.6, 53.6, 'paint'); cut(b, *[hole(rr(-9, z-.75, 44, z+.75, .7, 4), -12, -6.6) for z in (-15.6, -13.0, -10.4)], hole(rr(-41, -9, -27, -2.9, .6), -12, -7.4)); P.append(bevel(b, .3, 3, 22)); P.append(plate('dark', rect(-6.7, -17, -5, -9), -10, 45, 'dark'))
    for s in (-1, 1):
        c = plate('cheek', [(0, -22), (-7, -22), (-9, -20), (-9, -1), (-7, 1), (0, 1)], *sorted((s*53.2, s*56)), 'frame'); P.append(bevel(c, .35, 3, 25)); P += [bolt((s*55.9, -4.5, z), (s, 0, 0), .7, .4) for z in (-18, -3)]+[front_slab('clamp', rr(s*50-1.5, -14.5, s*50+1.5, -6.5, .5), -9.0, -8.1, 'frame', .2), bolt((s*50, -8.95, -10.5), (0, -1, 0), .7, .35)]
    P += [front_slab('plate', rr(-9.6, -7.9, 43.8, -2.9, .4), -8.75, -8.1, 'frame', .15), front_slab('window', rr(1.4, -7.1, 34, -3.7, .3), -8.9, -8.6, 'dark', .08, 1)]+[front_slab('code', rect(x, -7.1, x+.6, -5.6), -8.85, -8.6, 'dark', .02, 1) for x in (-8.4, -7.4, -6.2, -5.4, 38, 39, 40.2, 41.4)]
    u = front_slab('unit', rr(-41.8, -14.8, -29.6, -3.4, .8), -9.0, -7.2, 'frame', .22, 3); cut(u, hole(rr(-39.2, -7.6, -33, -4.8, .4), -12, -8.4)); P += [u, front_slab('glass', rect(-39, -7.4, -33.2, -5), -8.6, -8.3, 'lamp', .02, 1)]+[front_slab('btn', rr(-39.4+k*2.6, -11, -37.6+k*2.6, -9.4, .2), -9.3, -8.8, 'accent' if k == 2 else 'dark', .08, 1) for k in range(3)]
    P += [bent('pipe', [(-41, -7.6, -17.0), (-41, -9.0, -17.0), (-22, -9.0, -17.0), (-22, -7.6, -17.0)], .8, 1.1, 'steel', 18), front_slab('arrow', [(-19.6, -11.4), (-17.2, -11.4), (-17.2, -9.6), (-13.4, -12.6), (-17.2, -15.6), (-17.2, -13.8), (-19.6, -13.8)], -8.5, -8.1, 'lamp', .04, 1)]+[front_slab('nick', rr(-25.6, z, -15.4, z+.9, .4), -8.42, -8.1, 'dark', .04, 1) for z in (-4.8, -7.4)]
    d = plate('duct', [(.2, -24.2), (-1.4, -24.2), (-6.9, -20.8), (.2, -20.5)], -49, 49, 'dark'); P.append(bevel(d, .2, 2, 25)); P += [bevel(plate('hanger', [(.2, -24.0), (-2.6, -24.0), (-7.6, -20.8), (-7.6, -20.2), (.2, -20.2)], x-1.4, x+1.4, 'frame'), .2, 2, 25) for x in (-26, 0, 26)]; P += [bevel(cyl('screw', (x, -8.3, z), (0, -1, 0), .5, .25, 18, 'steel'), .08, 1) for x in (-46.4, 47) for z in (-16.6, -4.2)]; return join('heater2', P)

def handle():
    """14 x 4 x 27 emergency pull handle: orange hood above, bar in a deep recess below"""
    P = [front_slab('plate', rr(-7.0, -13.3, 7.2, 13.5, 1.0), -.7, .02, 'dark', .2, 2)]
    hood = loft('hood', [[(x, y, z) for x, z in q] for y, q in ((-.4, [(-6.4, 3.0), (-5.0, 3.0), (6.4, 3.0), (6.9, 3.6), (6.9, 11.8), (5.6, 13.1), (-5.6, 13.1), (-6.8, 11.8), (-6.8, 3.6)]), (-3.0, [(-6.0, 3.0), (-4.6, 3.0), (5.2, 3.0), (5.9, 3.8), (5.9, 10.4), (5.0, 11.3), (-4.8, 11.3), (-5.8, 10.4), (-6.0, 3.8)]), (-3.8, [(-5.2, 3.6), (-4.4, 3.6), (4.4, 3.6), (4.9, 4.2), (4.9, 9.2), (4.2, 9.9), (-4.2, 9.9), (-4.9, 9.2), (-5.2, 4.2)]))], 'paint'); cut(hood, hole(rr(-.9, 7.2, .9, 9.2, .2), -6, -3.2), hole(rr(-4.3, 7.5, -2.3, 8.5, .45), -6, -3.3), hole(rr(2.4, 7.5, 3.9, 8.5, .45), -6, -3.3)); P += [bevel(hood, .22, 3, 22), front_slab('card', rr(-2.9, 3.95, 2.9, 6.6, .25), -3.98, -3.7, 'lamp', .06, 1)]
    P.append(front_slab('tri', [(-1.5, 5.9), (1.5, 5.9), (0, 4.5)], -4.05, -3.9, 'accent', .03, 1)); P.append(front_slab('btn', rr(-.6, 7.5, .6, 8.9, .15), -3.6, -3.1, 'dark', .08, 1))
    f = front_slab('frame', rr(-6.4, -11.8, 6.4, 2.6, 1.0), -3.4, -.3, 'frame', .4, 3); cut(f, loft('c', [[(x*k, y, -4.4+(z+4.4)*k) for x, z in rr(-3.9, -9.6, 3.9, .6, .7)] for y, k in ((-6, 1.18), (-3.4, 1.06), (-.8, .86))], 'dark')); P += [f, front_slab('pit', rect(-4.6, -10.4, 4.6, 1.4), -1.0, -.5, 'rubber', .02, 1)]
    P += [bevel(cyl('bar', (-4.7, -2.6, -5.6), X, .85, 9.4, 28, 'accent'), .1, 2)]+[bevel(cyl('collar', (x, -2.6, -5.6), X, 1.15, .9, 28, 'steel'), .12, 2) for x in (-4.6, 3.7)]+[bevel(plate('arm', [(-.9, -.8), (-2.2, -.6), (-3.4, -5.2), (-3.3, -6.6), (-1.9, -6.6), (-.9, -2.6)], *sorted((s*4.3, s*5.2)), 'steel'), .14, 2, 25) for s in (-1, 1)]
    P += [front_slab('rib', rr(s*5.7-.35, -9.6, s*5.7+.35, .4, .3), -3.65, -3.2, 'steel', .12) for s in (-1, 1)]+[bolt((x, -3.35, z), (0, -1, 0), .42, .3) for x in (-5.6, 5.6) for z in (-10.8, 1.7)]+[bolt((x, -.65, z), (0, -1, 0), .32, .25, 'steel', 'socket') for x in (-6.3, 6.5) for z in (-12.7,)]; return join('pullhandle', P)

SIGN = (GUI, (-55.39, -8.9, -7.96), (55.39, -8.9, -7.96), (55.39, -11.72, 3.06), (-55.39, -11.72, 3.06), UV)
def sign_screen(): yield SIGN
def marquee():
    """128 x 12 x 26.5 running-text display over a door"""
    sec = [(0, -13.5), (-5.3, -12.4), (-7.7, -10.8), (-8.6, -8.7), (-11.5, 3.9), (-11.6, 5.1), (-8.9, 11), (0, 13)]; P = [plate('back', rect(-2, -13.2, 0, 12.8), -62, 62, 'dark')]; b = plate('body', sec, -59.6, 59.6, 'paint'); w, h = size(SIGN); c = over(SIGN, [slab('c', rect(-w/2, -h/2, w/2, h/2), -1.2, 4, 'dark', .02, 1)]); cut(b, *c); P.append(bevel(b, .25, 2, 20)); P += over(SIGN, bezel(w, h, 1.3, .7))
    for s in (-1, 1):
        e = plate('end', [(y*1.02, z*1.0) for y, z in sec], *sorted((s*59.2, s*64)), 'frame'); P.append(bevel(e, .5, 3, 20)); P += [bolt((s*63.9, y, z), (s, 0, 0), .8, .5) for y, z in ((-3, -9), (-3, 9), (-8, 2))]+[bevel(plate('strap', [(y*1.045, z*1.02) for y, z in sec], *sorted((s*x, s*(x+3.4))), 'dark'), .25, 2, 20) for x in (55.8,)]
    top = (Vector((0, -10.25, 5.1)), Vector((1, 0, 0)), Vector((0, 2.7, 5.9)), 118)
    for x in (-39, 39): P += lay(top, x, 3.2, [slab('hatch', rr(-9, -2.2, 9, 2.2, .7), -.2, .35, 'frame', .12)]+[slab('v', rr(-7.6+k*1.5, -1.3, -6.8+k*1.5, 1.3, .3), .2, .5, 'dark', .05, 1) for k in range(11)])
    P += lay(top, 0, 3.2, [slab('plate', rr(-14, -1.9, 14, 1.9, .5), -.2, .3, 'dark', .1), slab('mark', rect(-12.6, -.3, 12.6, .3), .2, .36, 'accent', .03, 1)]); low = (Vector((0, -5.3, -12.4)), Vector((1, 0, 0)), Vector((0, -2.4, 1.6)), 118); P += lay(low, 0, 1.4, [slab('g', rr(-50+k*6.25, -.45, -45.6+k*6.25, .45, .4), -.2, .2, 'dark', .08, 1) for k in range(17)])
    P += screws([(x, -.2, 13.05) for x in (-50, 50)], (0, 0, 1), .5); return join('marquee', P)

def comrack():
    """24 x 28 x 94 open equipment rack: two empty shelves below five instruments"""
    from consoles import keys, knobs, toggles, readout, gauge, faders, base, corners
    P = []; y0, y1 = -13.6, 14.0; F = (Vector((0, y0+.3, 0)), Vector((1, 0, 0)), Vector((0, 0, 94)), 23); at = lambda u, v, m: lay(F, u, v, m)
    for sx in (-1, 1):
        for y, s in ((y0, 1), (y1, -1)):
            p = slab('post', [(sx*x, y+s*d) for x, d in ((11.7, 0), (11.7, 2.4), (10.8, 2.4), (10.8, .9), (9.6, .9), (9.6, 0))], 0, 94, 'frame', .12); P.append(p); P += [cyl('hole', (sx*10.2, y-s*.02, 6+k*1.75), (0, s, 0), .3, .05, 10, 'rubber') for k in range(0, 50, 1) if k < 16 or s < 0]
    for z, t in ((0, 4.9), (18.2, 1.9), (33.1, 1.2), (91.6, 2.4)): P.append(slab('shelf', rect(-11.6, y0+.15, 11.6, y1-.15), z, z+t, 'paint', .2)); P += [front_slab('edge', rect(-9.4, z+.4, 9.4, z+t-.4), y0-.05, y0+.3, 'frame', .08, 1)] if t > 1.5 else []
    P += [slab('tray', rr(-10, -12, 10, 12.4, .6), z, z+.14, 'rubber', .04, 1) for z in (4.9, 20.1)]+[bevel(loft('brace', [[(sx*11.35, y, z) for y, z in q] for sx in (s, s*.985)], 'steel'), .05, 1) for s in (-1, 1) for a, b in ((5.2, 18), (20.4, 32.9)) for q in ([(y0+2, a), (y0+3, a), (y1-2, b), (y1-3, b)],)]
    rows = [(34.4, 45.6), (46.3, 56.9), (57.6, 64.7), (65.4, 72.0), (72.7, 90.9)]
    for i, (a, b) in enumerate(rows):
        P.append(bevel(loft('unit', [[(x, y, z) for x, z in rect(-9.55, a, 9.55, b, .3)] for y in (y0+.5, y1-1.2)], 'dark'), .15, 2)); P += [slab('side', rect(sx*10.4-.5, y0+2.6, sx*10.4+.5, y1-2.6), a+.2, b-.2, 'paint', .1, 1) for sx in (-1, 1)]; m = (a+b)/2
        P += [front_slab('ear', rect(sx*9-.55, a+.2, sx*9+.55, b-.2, .2), y0+.1, y0+.8, 'frame', .08, 1) for sx in (-1, 1)]+[bolt((sx*9, y0+.1, z), (0, -1, 0), .22, .14, 'steel', 'socket') for sx in (-1, 1) for z in (a+1, b-1)]
        P += [front_slab('rear', rect(-8.6, a+.6+k*1.3, 8.6, a+1.2+k*1.3), y1-1.3, y1-.95, 'frame', .06, 1) for k in range(int((b-a-1)/1.3))]
    a = lambda u, v, m: P.extend(at(u, v, moved(m, Matrix.Translation((0, 0, -.2)))))
    a(-4.6, 85.6, readout(6.4, 5.4, 1, 6)); a(3.0, 85.6, readout(6.4, 5.4, 2, 6)); a(-4.6, 78.6, knobs(7, 5.4, 3, 2)); a(3.8, 79.6, toggles(7.4, 3, 6)); a(3.8, 75.4, keys(7.4, 3.6, 8, 3, 3, .2)); a(-4.6, 74.4, [base(7, 1.6)])
    a(-5.0, 68.7, readout(6.2, 4.6, 5, 5)); a(3.4, 68.7, grille(8.6, 4.6, 6)); a(-5.8, 61.1, gauge(2.3)); a(-.6, 61.1, gauge(2.3)); a(5.2, 61.1, knobs(5.8, 4.6, 3, 2)); a(-3.4, 51.6, keys(9.4, 8, 8, 6, 9, .25)); a(5.2, 53.6, gauge(2.0)); a(5.2, 48.8, toggles(5.4, 2.6, 4)); a(-4.4, 40.6, readout(7.4, 6.6, 7, 7)); a(4.6, 42.2, faders(7.2, 4.6, 6)); a(4.6, 37.6, keys(7.2, 2.6, 8, 2, 4, .3)); a(-4.4, 35.7, [base(7.4, 1.2)])
    P += [hose('lead', [(x, 9, 34), (x+1, 11, 27), (x-1, 10.6, 22), (x+.5, 8, 20.6)], .35, 'rubber', 10) for x in (-6, -4.6, 3)]; return join('comrack', P)
