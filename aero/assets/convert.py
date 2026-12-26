# Usage: python convert.py <fr24-3d-models folder>   (needs numpy, pillow)
import io, json, os, struct, sys
import numpy as np
from PIL import Image
LEN = dict(b738=39.5, a320=37.6, b773=73.9, b744=70.7, a380=72.7, atr42=22.7,
           b788=56.7, a333=63.7, b752=47.3, crj900=36.2)
for name, length in LEN.items():
    d = open(f'{sys.argv[1]}/models/{name}.glb', 'rb').read()
    n = struct.unpack('<I', d[12:16])[0]
    j, body = json.loads(d[20:20 + n]), d[20 + n:]
    def view(i):
        v = j['bufferViews'][i]
        return body[v['byteOffset']:v['byteOffset'] + v['byteLength']]
    def acc(i):
        a = j['accessors'][i]
        dt = {5123: '<u2', 5125: '<u4', 5126: '<f4'}[a['componentType']]
        k = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]
        size = np.dtype(dt).itemsize * k
        step = a.get('byteStride') or size
        raw = view(a['bufferView'])[a.get('byteOffset', 0):]
        buf = b''.join(raw[x * step:x * step + size] for x in range(a['count']))
        return np.frombuffer(buf, dt).reshape(a['count'], k)
    groups, images = {}, {}
    def walk(node, parent):
        nd = j['nodes'][node]
        m = parent @ np.array(nd.get('matrix', np.eye(4).ravel())).reshape(4, 4).T
        for mesh in nd.get('meshes', []):
            for p in j['meshes'][mesh]['primitives']:
                pos = acc(p['attributes']['POSITION']) @ m[:3, :3].T + m[:3, 3]
                uvk = p['attributes'].get('TEXCOORD_0')
                uv = acc(uvk) if uvk else np.zeros((len(pos), 2))
                col = j['materials'][p['material']].get('values', {}).get('diffuse')
                if isinstance(col, str):
                    key = j['textures'][col]['source']
                else:
                    key = tuple(int(255 * c) for c in (col or [.7, .7, .7])[:3])
                idx = acc(p['indices']).ravel()
                groups.setdefault(key, []).append(np.hstack([pos, uv])[idx])
        for c in nd.get('children', []):
            walk(c, m)
    for r in j['scenes'][j['scene']]['nodes']:
        walk(r, np.eye(4))
    g = {k: np.vstack(v).astype('<f4') for k, v in groups.items()}
    all_ = np.vstack(list(g.values()))[:, :3]
    ext = all_.max(0) - all_.min(0)
    mid = (all_.max(0) + all_.min(0)) / 2
    up = int(np.argmin(ext))
    a, b = [i for i in range(3) if i != up]
    # the span axis is the one the model is mirror-symmetric about
    def asym(i):
        h = np.histogram(all_[:, i] - mid[i], bins=40, range=(-ext[i] / 2, ext[i] / 2))[0]
        return np.abs(h - h[::-1]).sum()
    side, fwd = (a, b) if asym(a) < asym(b) else (b, a)
    # the tail fin is the highest part, so it marks the rear
    top = all_[all_[:, up] > all_.min(0)[up] + 0.8 * ext[up]]
    sf = -1.0 if top[:, fwd].mean() > mid[fwd] else 1.0
    R = np.zeros((3, 3))
    R[0, fwd], R[1, up] = sf, 1
    R[2] = np.cross(R[0], R[1])
    s = length / ext[fwd]
    out = (all_ - mid) @ R.T * s
    front = out[(np.abs(out[:, 0] - 0.27 * length) < 0.04 * length) & (np.abs(out[:, 2]) < 0.08 * length)]
    yc = (front[:, 1].max() + front[:, 1].min()) / 2
    keys = list(g)
    f = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), name + '.acm'), 'wb')
    f.write(struct.pack('<I', len(keys)))
    for k in keys:
        if isinstance(k, tuple):
            im = Image.new('RGB', (4, 4), k)
        else:
            i = list(j['images'].values())[0] if isinstance(k, int) else j['images'][k]
            im = Image.open(io.BytesIO(view(i['extensions']['KHR_binary_glTF']['bufferView']))).convert('RGB')
            im.thumbnail((1024, 1024))
        v = g[k].copy()
        v[:, :3] = (v[:, :3] - mid) @ R.T * s - [0, yc, 0]
        f.write(struct.pack('<III', im.width, im.height, len(v)))
        f.write(im.tobytes())
        f.write(v.astype('<f4').tobytes())
    print(name, len(keys), sum(len(v) for v in g.values()) // 3, 'tris', np.round(out.max(0) - out.min(0), 1), 'side', side)
