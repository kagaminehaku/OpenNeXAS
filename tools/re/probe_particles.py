"""probe_particles.py <dll dir> <game dir> <save dir> <script> <function> <name part> [frames]:
headless (no audio is ever read): starts a script function through nexas_core.dll and prints, every
20 frames, how many sprites drawn use a texture whose name holds <name part>, with a few positions."""
import ctypes, json, os, sys

dll_dir, game_dir, save_dir, script, function, part = sys.argv[1:7]
frames = int(sys.argv[7]) if len(sys.argv) > 7 else 180
click = int(sys.argv[8]) if len(sys.argv) > 8 else 0  # click every N frames (0: never)
os.add_dll_directory(dll_dir)
core = ctypes.CDLL(os.path.join(dll_dir, "nexas_core.dll"))


class Item(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int32), ("texture", ctypes.c_int32), ("length", ctypes.c_int32), ("flags", ctypes.c_int32),
                ("sx", ctypes.c_float), ("sy", ctypes.c_float), ("sw", ctypes.c_float), ("sh", ctypes.c_float),
                ("x", ctypes.c_float), ("y", ctypes.c_float), ("w", ctypes.c_float), ("h", ctypes.c_float),
                ("opacity", ctypes.c_float), ("angle", ctypes.c_float), ("ox", ctypes.c_float), ("oy", ctypes.c_float),
                ("color", ctypes.c_uint32), ("color2", ctypes.c_uint32), ("color3", ctypes.c_uint32),
                ("outline", ctypes.c_float),
                ("clip_x", ctypes.c_float), ("clip_y", ctypes.c_float), ("clip_w", ctypes.c_float), ("clip_h", ctypes.c_float),
                ("aux", ctypes.c_int32), ("aux2", ctypes.c_int32), ("quad", ctypes.c_float * 8)]


core.nexas_game_create.restype = ctypes.c_void_p
core.nexas_game_open.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]
core.nexas_game_step.argtypes = [ctypes.c_void_p, ctypes.c_int32]
core.nexas_game_call.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
core.nexas_game_call.restype = ctypes.c_char_p
core.nexas_game_texture.argtypes = [ctypes.c_void_p, ctypes.c_int32]
core.nexas_game_texture.restype = ctypes.c_char_p
core.nexas_game_pointer.argtypes = [ctypes.c_void_p, ctypes.c_int32, ctypes.c_float, ctypes.c_float, ctypes.c_int32]
core.nexas_game_draw.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.POINTER(Item)), ctypes.POINTER(ctypes.c_char_p),
                                 ctypes.POINTER(ctypes.c_int32)]

g = core.nexas_game_create()
os.makedirs(save_dir, exist_ok=True)
if core.nexas_game_open(g, game_dir.encode(), save_dir.encode(), os.path.join(save_dir, "settings.json").encode()) != 0:
    sys.exit("open failed")
for _ in range(10):
    core.nexas_game_step(g, 16)
print(core.nexas_game_call(g, json.dumps({"Op": "StartScript", "File": script, "Function": int(function)}).encode()).decode())
items = ctypes.POINTER(Item)()
strings = ctypes.c_char_p()
size = ctypes.c_int32()
names = {}
first_hit = None
for f in range(frames):
    core.nexas_game_step(g, 16)
    if click and f % click == 0 and not first_hit:
        for t in (0, 1, 2):
            core.nexas_game_pointer(g, t, 400, 300, 0)
    n = core.nexas_game_draw(g, ctypes.byref(items), ctypes.byref(strings), ctypes.byref(size))
    hits = []
    for i in range(n):
        it = items[i]
        if it.texture not in names:
            t = core.nexas_game_texture(g, it.texture)
            names[it.texture] = t.decode('utf-8', 'replace') if t else ''
        if part in names[it.texture]:
            hits.append((round(it.x), round(it.y), round(it.opacity, 2), round(it.angle, 1)))
    if hits and first_hit is None:
        first_hit = f
    if (first_hit is not None and (f - first_hit) % 20 == 0) or f == frames - 1:
        print(f, len(hits), hits[:4])
    if first_hit is not None and f - first_hit > 300:
        break
    if f == frames - 1:
        print('drawn:', sorted({names[items[i].texture] for i in range(n)})[:20])
        print(core.nexas_game_call(g, json.dumps({"Op": "State"}).encode()).decode()[:400])
