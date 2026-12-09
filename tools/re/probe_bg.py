"""Headless probe: run the Majikoi opening through nexas_core.dll (no audio is ever read) and log
where the 1600x1200 #BG001.bmp sprite is drawn, frame by frame."""
import ctypes, os, sys

dll_dir, game_dir, save_dir = sys.argv[1], sys.argv[2], sys.argv[3]
max_ms = int(sys.argv[4]) if len(sys.argv) > 4 else 400000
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
core.nexas_game_pointer.argtypes = [ctypes.c_void_p, ctypes.c_int32, ctypes.c_float, ctypes.c_float, ctypes.c_int32]
core.nexas_game_draw.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.POINTER(Item)), ctypes.POINTER(ctypes.c_char_p),
                                 ctypes.POINTER(ctypes.c_int32)]
core.nexas_game_destroy.argtypes = [ctypes.c_void_p]

g = core.nexas_game_create()
os.makedirs(save_dir, exist_ok=True)
if core.nexas_game_open(g, game_dir.encode(), save_dir.encode(), os.path.join(save_dir, "settings.json").encode()) != 0:
    sys.exit("open failed")

items = ctypes.POINTER(Item)()
strings = ctypes.c_char_p()
size = ctypes.c_int32()
last = None
seen_at = None
for ms in range(0, max_ms, 16):
    core.nexas_game_step(g, 16)
    # A click each second, but none while the house picture is up (so nothing is skipped).
    if ms % 1000 == 0 and seen_at is None:
        for t in (0, 1, 2):
            core.nexas_game_pointer(g, t, 320, 475, 0)
    n = core.nexas_game_draw(g, ctypes.byref(items), ctypes.byref(strings), ctypes.byref(size))
    found = None
    for i in range(n):
        it = items[i]
        if int(it.w) == 1600 and int(it.h) == 1200:
            found = (round(it.x), round(it.y), round(it.opacity, 3))
            break
    if found is not None and seen_at is None:
        seen_at = ms
    if found != last:
        print(ms, found)
        last = found
    if ms > max_ms - 32:
        break
core.nexas_game_destroy(g)
