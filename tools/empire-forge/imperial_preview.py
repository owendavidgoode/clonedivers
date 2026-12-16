"""Orthographic depth-buffer renders from serialized Stingray mesh groups."""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from imperial_pack import VC, KEYS, groups, keys, rig, u
import imperial_art as art


def triangles(parts: tuple, magazine: tuple | None = None) -> tuple:
    raw, _, gpu = parts
    matrices, anchors = rig(raw)
    result, paints = [], []

    def collect(x, data, transform, cell):
        meshes = VC.pointers(x,100)
        layouts = VC.pointers(x,92)
        for mi in VC.lod_descriptors(x)[0]:
            at = meshes[mi]
            if u(x,at+36) not in (9,265):
                continue
            la = layouts[u(x,at+60)]
            nv, stride = u(x,la+352), u(x,la+356)
            pos = np.ndarray((nv,3),"<f4",data,u(x,la+416)+(4 if stride==40 else 0),(stride,4))
            idx = np.frombuffer(data,"<u2",u(x,la+392),u(x,la+424))
            ma = u(x,52)
            frame = np.frombuffer(x,"<f4",16,ma+16+64*(u(x,ma)+u(x,at+48))).reshape(4,4)
            frame = frame @ transform
            xyz = pos @ frame[:3,:3]+frame[3,:3]
            for slot,base,_,first,n,_ in groups(x,at):
                pts = xyz[idx[first:first+n].astype(int)+base].reshape(-1,3,3)
                result.append(pts)
                key = keys(x,at)[slot]
                paints.extend([5 if cell else list(KEYS.values()).index(key) if key in KEYS.values() else 4]*len(pts))

    collect(raw,gpu,np.eye(4),False)
    if magazine:
        collect(magazine[0],magazine[2],matrices[anchors["attach_mag"]],True)
    return np.concatenate(result), np.asarray(paints)


def render(geometry: tuple, width: int, height: int, view: tuple) -> Image.Image:
    faces, paint = geometry
    normal = np.cross(faces[:,1]-faces[:,0],faces[:,2]-faces[:,0])
    normal /= np.maximum(1e-12,np.linalg.norm(normal,axis=1,keepdims=True))
    camera = np.array(view,dtype=float)
    camera /= np.linalg.norm(camera)
    right = np.cross([0,0,1],camera)
    right /= np.linalg.norm(right)
    down = np.cross(right,camera)
    pts = faces @ np.stack([right,down,camera]).T
    xy = pts[:,:,:2]
    center = (xy.max((0,1))+xy.min((0,1)))*.5
    scale = min((width-48)/np.ptp(xy[:,:,0]),(height-24)/np.ptp(xy[:,:,1]))
    xy[:] = (xy-center)*scale + [width/2,height/2]
    colors = np.array([[49,54,61],[90,101,113],[185,191,197],[245,68,30],[71,79,88],[103,128,144]])
    light = np.array([.44,-.32,.84])
    diffuse = np.maximum(0,normal@light)
    half = light+camera
    spec = np.maximum(0,normal@(half/np.linalg.norm(half)))**20
    rgb = np.clip(colors[paint]*(.47+.76*diffuse[:,None])+spec[:,None]*76,0,255).astype("u1")
    image = np.full((height,width,3),[226,229,230],dtype="u1")
    depth = np.full((height,width),-np.inf)
    for tri, color in zip(pts,rgb,strict=True):
        (ax,ay,az),(bx,by,bz),(cx,cy,cz) = tri
        det = (bx-ax)*(cy-ay)-(by-ay)*(cx-ax)
        if abs(det)<1e-6:
            continue
        x0,y0 = np.ceil(tri[:,:2].min(0)).astype(int)
        x1,y1 = np.floor(tri[:,:2].max(0)).astype(int)+1
        if x0>=x1 or y0>=y1:
            continue
        x = np.arange(x0,x1)-ax
        y = np.arange(y0,y1)[:,None]-ay
        b = (x*(cy-ay)-y*(cx-ax))/det
        c = (y*(bx-ax)-x*(by-ay))/det
        z = az+(bz-az)*b+(cz-az)*c
        local = depth[y0:y1,x0:x1]
        mask = (b>=0)&(c>=0)&(b+c<=1)&(z>local)
        local[mask] = z[mask]
        image[y0:y1,x0:x1][mask] = color
    return Image.fromarray(image)


def preview(target: int, parts: tuple, cell: tuple | None, path: Path) -> None:
    name, model, _ = art.TARGETS[target]
    geometry = triangles(parts, cell)
    sheet = Image.new("RGB",(1800,1300),(226,229,230))
    draw = ImageDraw.Draw(sheet)
    draw.rectangle((0,0,1800,100),fill="#202831")
    draw.rectangle((0,0,16,100),fill="#e34520")
    draw.text((52,23),model,font=ImageFont.truetype("arialbd.ttf",44),fill="white")
    draw.text((1740,33),name,anchor="rt",font=ImageFont.truetype("arial.ttf",33),fill="white")
    for i,view in enumerate(((1,0,0),(-1,.52,.45))):
        shot = render(geometry,3420,1030,view)
        sheet.paste(shot.resize((1710,515),Image.Resampling.LANCZOS),(45,125+i*555))
    draw.line((48,662,1752,662),fill="#acb4ba",width=2)
    if target == art.GL:
        draw.text((1740,615),"Separate native animated part shown at rest",anchor="rt",
                  font=ImageFont.truetype("arial.ttf",22),fill="#37414b")
    draw.text((52,1240),f"EMPIRE   /   1052      +      {target:016X}      /      LOD 0      /      STATIC GEOMETRY",
              font=ImageFont.truetype("arial.ttf",23),fill="#37414b")
    sheet.save(path)
