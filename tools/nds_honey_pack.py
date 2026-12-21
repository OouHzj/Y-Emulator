"""Y · 秋蜜木坊. Original seamless honey-pine boards and enamel dialogue trim.
Only game identifiers are used. No ROM, screenshot or game textures as inputs.
"""
from pathlib import Path
from math import sin, cos, pi, exp, sqrt
import struct
import zlib

ROM = 'D19B7555C847DD76'
FLOOR = (
    'B4438B403C3FF02B', 'E8FB5BF1206D4FCF', '16394E85B32369A7', 'A150BF9CD67E5A48',
    '1496E610525DB3FE', '8F097155D0E29D14', '224685E9005BB710', '99FD3153CC7C20A2',
    '6331656963C13A17', '0AB05EE7C04DA20E', 'B910A34238EAEF57', '5F753D8DBF0604EA',
    'A0C2599FA58B1AD4', '8C5CA02AD5FD8DB2', '0ACC47855859828F', 'E67C89F281CDC706',
    'F74AF6834A384FDF', '0FCF2F2D606A33D3', 'EEFF0527D71CD925', '7A136DC7A68467A6',
    '4E9C04079319A2C2', '1AE0940DA7C40D89', 'DDAA775E1D814CFD', '1B6B26C7D43AE582',
    '8535E8E8526ACEDE', 'BE4DC6EFDECB3810', 'C0A24BB1C24F3357', '9100BFD815F4CD0D',
    'D5054FD1DB00FC9A', '7554B9AAA1A2283C', '4F95B3FC29705F1A', '27502F723EDF24A5',
    'B22F2CB0A286A224', 'AB282E1A70958A60', '91E4C70882F4C333', '988A351223832268',
    'F4D3246D62697023', '9308FF938C90272C', '28B503C2DF60FF7F', 'B4F79B91CCCFF324',
    '08F30F45A0C8C646', '115B3689E8D17356', 'A7B4C17DA441C4EA', '4F681E363BE4D77D',
    'BB33827B437DF9A4', '0339EE8EC40157CF', '0ABF41FC6FE0471F', '305D8F7CE9E755D3',
)
CHAT = ('6F7D8FE7D7547475', '1958CB4AF1360490', 'EC8F14E8C5A26CAB',
        '20DB0E78ABDF02B5', 'A2A45E275FC98890', '97032723CDA33B1B',
        'E23498A575726608', 'E6E3560C146CAAA8')
NAME = ('7DB1613955C74307', '4C76A3E2A3B8209A', 'B33071FD4CC4C58D',
        '576CCADA5EDAD187', 'DD3ACB68731CF21A', 'AFDC09E005F3EEFD')


def shade(c, value):
    return tuple(max(0, min(255, int(a + b * value))) for a, b in zip(c, (.72, 1., .72)))


def timber(x, y):
    # Two planks per repeat, seams offset by a half-length and hidden joints.
    board, u = divmod(x, 96)
    v = (y + (187 if board else 0)) % 576
    t = 2 * pi * v / 576
    p = u + 8 * board
    # Latewood rings veer around an eye and open into cathedral arches.
    x0, y0 = (60, 371) if board else (30, 144)
    dy = v - y0
    dx = u - x0 + 2.5 * sin(t * 2)
    eye = (dx / 8.0)**2 + (dy / 18.0)**2
    bend = dx * 1.65 * exp(-eye * .19)
    arc = p + 3.8 * sin(t + .027 * p) + 1.8 * sin(3*t + .052*p)
    arc += .75 * sin(6*t + .19*p) + .35 * sin(13*t + .5*p) - bend
    latewood = (0.5 + .5 * cos(arc*.49 + sin(.3*arc)))**6
    fiber = (1.1 * sin(arc*1.7 + sin(t*7+p)) + .8 * sin(3.09*arc + sin(4*t)))
    lum = 3.2 * sin(.18*arc) + 4 * sin(.07*arc + t) - 12 * latewood + 2 * fiber
    lum += 4 * sin(.11 * p + t * 2) - 5 * board
    lum += 1.75 * sin(11.9*u + t*96) * sin(p + 3*t)
    lum += 2.7 * sin(t*3 - p*.021)
    if eye < 6:
        lum += (13*cos(12*sqrt(eye)) - 9) * exp(-eye*.67) - 23*exp(-eye*7)
    # Sunlit bevel and fine hairline cut, warm shadow and recessed pegs.
    if u < 6: lum += [-55, -28, 26, 20, 9, 4][u]
    if u > 89: lum -= [1, 3, 5, 7, 18, 36][u-90]
    if v < 6: lum += [-44, -23, 19, 10, 8, 4][v]
    if v > 570: lum -= [4, 9, 11, 19, 30][v-571]
    for px in (14,81):
        d=(u-px)**2+(v-14)**2
        if d<=9: lum += -50 if d<=4 else (10 if v>14 else -20)
    return shade((233,173,91),lum)


# Fingerprint, plank column, plank row, contact shadow, position along the edge.
# Only the visible BG1 samples are affected. Props and characters retain their layers.
EDGES = (
    ("F04124376A190CFF", 1, 10, "wall", 0),  # 13
    ("E3A927E60A475D2A", 2, 10, "wall", 1),  # 14
    ("24824A5B745885D3", 3, 10, "wall", 2),  # 15
    ("A208CFC2F9492106", 0,  9, "wall", 3),  # 16
    ("3A436CD181DD5A8C", 1,  9, "wall", 4),  # 17
    ("3DBAADBCD18CFF23", 2,  9, "wall", 5),  # 18
    ("D1E8AE2461A8FA8F", 3,  9, "wall", 6),  # 19
    ("C198727A92115CFF", 0, 10, "wall", 7),  # 20
    ("FA0C229D040A9C6A", 1, 10, "wall", 8),  # 21
    ("2F3F0BFC76B81D37", 2, 10, "wall", 9),  # 22
    ("E6808C426EB546DE", 3, 10, "wall", 10),  # 23
    ("DDC78D2C6E2E9B8A", 0,  0, "wall", 11),  # 24
    ("3A97299C394379EE", 1,  9, "right", 0),  # 29
    ("14C48359C47F1A82", 1, 10, "right", 1),  # 61
    ("3C7BA963ED4E80A6", 1, 11, "right", 2),  # 93
    ("7D7B4166BE555CC5", 1,  0, "right", 3),  # 125
    ("96467A7C17150746", 1,  1, "right", 4),  # 157
    ("88A649E14CF07BF1", 1,  2, "right", 5),  # 189
    ("985E279665CF7F67", 1,  3, "right", 6),  # 221
    ("8DFA3E08C3B22270", 1,  4, "right", 7),  # 253
    ("333D9C32833D9B97", 1,  5, "right", 8),  # 285
    ("8FD065AF1DA62C87", 1,  6, "right", 9),  # 317
    ("C94B56C421BDCD4E", 1,  7, "right", 10),  # 349
    ("F602DBD0C5C55087", 1,  8, "right", 11),  # 381
    ("3345AFFAC11DDACB", 1,  9, "right", 12),  # 413
    ("D283CBDE29E945D8", 0,  9, "bed_side", 0),  # 57
    ("DE9033FE5ED1F0BE", 0, 10, "bed_side", 1),  # 332
    ("26B97F467E612D00", 0, 11, "bed_side", 2),  # 364
    ("82B2F43E98E6E25F", 0,  0, "bed_side", 3),  # 396
    ("D696A5735D862F06", 0,  1, "bed_side", 4),  # 44
    ("E59A8ACF2BE20552", 0,  5, "bed_foot", 0),  # 172
    ("82E9ED300CE90166", 1,  5, "bed_foot", 1),  # 53
    ("02981378673EAC4C", 2,  5, "bed_foot", 2),  # 54
    ("C8B94C9EE52960CA", 3,  5, "bed_foot", 3),  # 55
    ("8E599341AFAB4234", 0,  2, "bed_foot", 4),  # 56
    ("145E46702E155BE2", 0,  6, "bin", 0),  # 84
    ("D965746E223BAFDF", 1,  6, "bin", 1),  # 85
    ("80A50B322FDA053C", 2,  6, "bin", 2),  # 86
    ("AB13A7FBD768AD97", 0,  7, "bin_bottom", 0),  # 116
    ("D82276485AD07954", 1,  7, "bin_bottom", 1),  # 117
    ("F95D40B975EEB3A5", 1, 10, "shelf_l", 0),  # 428
    ("8F42BBCEA5EFCC72", 2,  0, "shelf_r", 0),  # 433
    ("7202CF78ED7A9AD8", 1, 11, "shelf_base", 0),  # 460
    ("ABA42B1011F588AC", 2, 11, "shelf_base", 1),  # 461
    ("DDDC6FCA3BEC5A23", 3, 11, "shelf_base", 2),  # 462
    ("E324BF4DD4282748", 0,  1, "shelf_base", 3),  # 463
    ("CE3C8CAEF4667671", 1,  1, "shelf_base", 4),  # 464
    ("99F9F5E6FCC424CC", 2,  1, "shelf_base", 5),  # 465
    ("DB0364BECF76E91C", 0,  8, "under_desk", 0),  # 268
    ("DA76BB98B6D7E40D", 0, 10, "under_desk", 1),  # 148
    ("84931A27EB28A9A8", 2,  7, "desk_side", 0),  # 122
    ("88C1593E0A9C2479", 2,  8, "desk_side", 1),  # 154
    ("4F7E16A8122D7876", 0,  0, "desk_base", 0),  # 180
    ("73398C2E9AC49B52", 1,  0, "desk_base", 1),  # 181
    ("0058CA7625EC7C46", 2,  0, "desk_base", 2),  # 182
    ("0FDD459863912789", 3,  0, "desk_base", 3),  # 183
    ("B1E94DF972DB487B", 0,  9, "desk_base", 4),  # 184
    ("6091B9F8CA96DF10", 1,  9, "desk_base", 5),  # 185
    ("934F1C594CB6BF87", 2,  9, "desk_base", 6),  # 186
    ("4F065A8202924547", 1,  8, "door", 0),  # 212
    ("5DD04460F5913208", 0,  5, "door", 1),  # 213
)


def margin(x, y, col, row, edge, pos):
    # Soft contact shadows fade to zero at the join with the unshaded planks.
    # The wider umbra falls slightly below and to the right of each object.
    def occlusion(distance):
        t = max(0., 1. - distance / 48.)
        return t*t*(.32 + .68*exp(-distance / 20.))

    u = 48*pos+x
    shadow = 0.
    if edge == "wall":
        shadow = 43*occlusion(y)
    elif edge == "right":
        shadow = 36*occlusion(47-x) + (43*occlusion(y) if pos == 0 else 0.)
    elif edge == "bed_side":
        shadow = 46*occlusion(x) + (43*occlusion(y) if pos == 0 else 0.)
    elif edge == "bed_foot":
        shadow = 50*occlusion(sqrt(y*y+max(0, u-192)**2))
        shadow += 22*occlusion(max(0., sqrt((u-49)**2+(y-44)**2)-42.))
    elif edge == "bin":
        shadow = 31*occlusion(max(0., sqrt((u-49)**2+(y+4)**2)-42.))
        if pos == 0:
            shadow += 26*occlusion(x)
    elif edge == "bin_bottom":
        shadow = 29*occlusion(y)*occlusion(max(0, abs(u-49)-26))
        if pos == 0:
            shadow += 26*occlusion(x)
    elif edge in ("shelf_l", "shelf_r"):
        shadow = 43*occlusion(y) + 44*occlusion(x if edge == "shelf_r" else 47-x)
    elif edge == "shelf_base":
        shadow = 51*occlusion(sqrt(y*y+max(0, 48-u, u-240)**2))
    elif edge == "under_desk":
        shadow = 44. if pos else 28*occlusion(x)
    elif edge == "desk_side":
        shadow = 41*occlusion(x)
    elif edge == "desk_base":
        shadow = 51*occlusion(sqrt(y*y+max(0, u-288)**2))
        if pos == 0:
            shadow += 26*occlusion(x)
    elif edge == "door":
        shadow = 42*occlusion(47-x if pos else x)
    else:
        raise ValueError(edge)
    return shade(timber(col*48+x, row*48+y), -shadow)


def trim(index, x, y, plaque):
    # A modular 9-slice border. Use the native lemon paper behind all glyphs.
    side = index in (6, 7)
    if index in (2,5,7): x=47-x
    if index in (3,4,5): y=47-y
    corner = index in (0,2,3,5)
    distance = min(x,y) if corner else (x if side else y)
    cocoa = (103,58,38)
    copper = (180,102,52)
    gold = (255,204,92)
    cream = (255,245,183)
    sea = (30,104,104) if not plaque else (126,68,75)
    light = (61,159,133) if not plaque else (188,93,82)
    paper = (255,247,113)
    rails = (cocoa,cocoa,copper,gold,cream,gold,copper,cocoa,sea,sea,light,sea,sea,
             cocoa,copper,gold,cream,(239,184,58),(252,221,88))
    c = rails[distance] if distance < len(rails) else paper
    if corner:
        # Each end is capped by a diamond pin with four small enamel leaves.
        dx, dy = x-19, y-19
        radius = abs(dx)+abs(dy)
        if radius<=18:
            c = cocoa if radius>=16 else gold if radius>=13 else sea
            if dx*dx+dy*dy < 31: c = copper
            if (dx+1)**2+(dy+1)**2 < 18: c = cream
            if abs(dx)<=1 and abs(dy)<=1: c=gold
        if (x-34)**2 + (y-18)**2 <= 8 or (x-18)**2+(y-34)**2 <= 8: c = copper
        if (x-32)**2 + (y-32)**2 < 9: c = (222,152,49)
    elif distance in (9,10,11) and (y if side else x)%24 in (10,11,12,13):
        c=gold
    return c


def png(pixel):
    def chunk(tag, data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    body=bytearray()
    for y in range(48):
        body.append(0)
        for x in range(48):
            body.extend((*pixel(x,y),255))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',48,48,8,6,0,0,0))+
            chunk(b'IDAT',zlib.compress(bytes(body),9))+chunk(b'IEND',b''))


def create(root):
    assets={}
    for i,key in enumerate(FLOOR):
        x0,y0=(i%4)*48,(i//4)*48
        assets[key]=png(lambda x,y: timber(x+x0, y+y0))
    for key, col, row, edge, pos in EDGES:
        assets[key]=png(lambda x,y: margin(x, y, col, row, edge, pos))
    for line in (CHAT, NAME):
        for i,key in enumerate(line):
            assets[key]=png(lambda x,y: trim(i,x,y,line is NAME))
    path=Path(root)/ROM
    path.mkdir(parents=True,exist_ok=True)
    assert len(assets) == 62 + len(EDGES)
    files={k+'.png':v for k,v in assets.items()}
    files['tiles.txt']=(''.join(k+'\n' for k in assets)).encode('ascii')
    for name,data in files.items():
        f=path/name
        if f.exists() and f.read_bytes()!=data:
            raise FileExistsError(f)
    for name,data in files.items():
        f=path/name
        if not f.exists():
            with f.open('xb') as stream:stream.write(data)
    print(len(assets),'tiles',sum(len(v) for v in files.values()),'bytes',path)


if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    create(parser.parse_args().directory)
