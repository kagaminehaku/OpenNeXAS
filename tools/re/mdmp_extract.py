"""mdmp_extract.py: extract an analysable 32-bit PE image and resolved IAT table from a Windows full-memory minidump (.dmp).

Usage:
    python tools/re/mdmp_extract.py <dump.dmp> <out.exe> [--imports-out <imports.tsv>] [--module 0] [--verify-pages 50]
"""
import argparse
import os
import random
import struct
import sys
from collections import Counter


def align_up(v, a):
    return (v + a - 1) & ~(a - 1)


class Minidump:
    def __init__(self, path):
        self.path = path
        self.f = open(path, "rb")
        sig, ver, nstreams, stream_rva, checksum, ts, flags = struct.unpack("<4sIIIIII", self.f.read(28))
        if sig != b"MDMP":
            raise ValueError(f"Not a minidump: {sig!r}")
        self.flags = flags
        self.streams = {}
        self.f.seek(stream_rva)
        for _ in range(nstreams):
            stype, dsize, rva = struct.unpack("<III", self.f.read(12))
            self.streams[stype] = (rva, dsize)

        # Stream 4: ModuleList
        if 4 not in self.streams:
            raise ValueError("Minidump has no ModuleList stream (4)")
        self.f.seek(self.streams[4][0])
        nmods = struct.unpack("<I", self.f.read(4))[0]
        self.modules = []
        for _ in range(nmods):
            entry = self.f.read(108)
            base, size, csum, mts, name_rva = struct.unpack_from("<QIIII", entry, 0)
            cur = self.f.tell()
            self.f.seek(name_rva)
            nlen = struct.unpack("<I", self.f.read(4))[0]
            mname = self.f.read(nlen).decode("utf-16le", errors="replace")
            self.f.seek(cur)
            self.modules.append((base, size, mname))

        # Stream 9: Memory64List
        if 9 not in self.streams:
            raise ValueError("Minidump has no Memory64List stream (9)")
        self.f.seek(self.streams[9][0])
        nranges, base_data_rva = struct.unpack("<QQ", self.f.read(16))
        self.ranges = []
        off = base_data_rva
        for _ in range(nranges):
            saddr, dsize = struct.unpack("<QQ", self.f.read(16))
            self.ranges.append((saddr, dsize, off))
            off += dsize
        self.ranges.sort(key=lambda r: r[0])

    def close(self):
        self.f.close()

    def read_mem(self, va, size):
        out = bytearray(size)
        got = 0
        # Binary search starting range
        lo_i, hi_i = 0, len(self.ranges)
        while lo_i < hi_i:
            mid = (lo_i + hi_i) // 2
            if self.ranges[mid][0] + self.ranges[mid][1] <= va:
                lo_i = mid + 1
            else:
                hi_i = mid
        for i in range(lo_i, len(self.ranges)):
            saddr, dsize, foff = self.ranges[i]
            if saddr >= va + size:
                break
            lo = max(va, saddr)
            hi = min(va + size, saddr + dsize)
            if hi > lo:
                self.f.seek(foff + (lo - saddr))
                chunk = self.f.read(hi - lo)
                out[lo - va : hi - va] = chunk
                got += len(chunk)
        return bytes(out), got


def build_dll_exports(dmp, skip_base):
    """Map export VA -> (dll_name, export_name) for all 32-bit DLLs in the dump."""
    va_to_exp = {}
    mod_ranges = []
    for base, size, path in dmp.modules:
        if base >= 0x100000000 or base == skip_base:
            continue
        dll = os.path.basename(path)
        mod_ranges.append((base, base + size, dll))
        hdr, got = dmp.read_mem(base, min(size, 0x1000))
        if got < 0x100 or hdr[:2] != b"MZ":
            continue
        pe = struct.unpack_from("<I", hdr, 0x3C)[0]
        if pe + 24 > len(hdr) or hdr[pe : pe + 4] != b"PE\0\0":
            continue
        opt = pe + 24
        magic = struct.unpack_from("<H", hdr, opt)[0]
        if magic != 0x10B:  # PE32
            continue
        exp_rva, exp_sz = struct.unpack_from("<II", hdr, opt + 96)
        if not exp_rva or not exp_sz or exp_rva >= size:
            continue
        # Read export directory + referenced tables directly from module memory
        mod_mem, _ = dmp.read_mem(base, size)
        if exp_rva + 40 > len(mod_mem):
            continue
        (_, _, _, _, ord_base, n_funcs, n_names, funcs_rva, names_rva, ords_rva) = struct.unpack_from(
            "<IIIIIIIIII", mod_mem, exp_rva
        )
        if n_funcs > 0x10000 or n_names > 0x10000:
            continue
        ord_to_name = {}
        for i in range(n_names):
            if names_rva + i * 4 + 4 > len(mod_mem) or ords_rva + i * 2 + 2 > len(mod_mem):
                break
            nrva = struct.unpack_from("<I", mod_mem, names_rva + i * 4)[0]
            ord_idx = struct.unpack_from("<H", mod_mem, ords_rva + i * 2)[0]
            if nrva < len(mod_mem):
                end = mod_mem.find(b"\0", nrva)
                if end > nrva:
                    ord_to_name[ord_idx] = mod_mem[nrva:end].decode("ascii", errors="replace")
        for i in range(n_funcs):
            if funcs_rva + i * 4 + 4 > len(mod_mem):
                break
            frva = struct.unpack_from("<I", mod_mem, funcs_rva + i * 4)[0]
            if frva == 0:
                continue
            if exp_rva <= frva < exp_rva + exp_sz:
                continue  # forwarder string
            fname = ord_to_name.get(i, f"Ordinal_{ord_base + i}")
            va = base + frva
            if va not in va_to_exp or not fname.startswith("Ordinal_"):
                va_to_exp[va] = (dll, fname)
    return va_to_exp, mod_ranges


def follow_stub(dmp, va, va_to_exp, max_hops=3):
    """Follow simple API redirection stubs (jmp [x], jmp rel32, push imm32; ret, mov eax, imm32; jmp eax)."""
    cur = va
    for hop in range(1, max_hops + 1):
        code, got = dmp.read_mem(cur, 16)
        if got < 6:
            return None, 0
        nxt = None
        if code[0] == 0xFF and code[1] == 0x25:  # jmp dword ptr [imm32]
            ptr_va = struct.unpack_from("<I", code, 2)[0]
            val_b, g2 = dmp.read_mem(ptr_va, 4)
            if g2 == 4:
                nxt = struct.unpack("<I", val_b)[0]
        elif code[0] == 0xE9:  # jmp rel32
            rel = struct.unpack_from("<i", code, 1)[0]
            nxt = (cur + 5 + rel) & 0xFFFFFFFF
        elif code[0] == 0x68 and code[5] == 0xC3:  # push imm32; ret
            nxt = struct.unpack_from("<I", code, 1)[0]
        elif code[0] == 0xB8 and code[5] == 0xFF and code[6] == 0xE0:  # mov eax, imm32; jmp eax
            nxt = struct.unpack_from("<I", code, 1)[0]
        elif code[0] == 0x8B and code[1] == 0xFF and code[2] == 0x55 and code[3] == 0x8B:
            break
        if nxt is None or nxt == cur:
            break
        if nxt in va_to_exp:
            return va_to_exp[nxt], hop
        cur = nxt
    return None, 0


def parse_pe_sections(buf, base_off=0):
    pe = struct.unpack_from("<I", buf, base_off + 0x3C)[0]
    p = base_off + pe
    if p + 24 > len(buf) or buf[p : p + 4] != b"PE\0\0":
        return None
    nsec = struct.unpack_from("<H", buf, p + 6)[0]
    opt_sz = struct.unpack_from("<H", buf, p + 20)[0]
    sec_p = p + 24 + opt_sz
    secs = []
    for i in range(nsec):
        s = sec_p + i * 40
        if s + 40 > len(buf):
            return None
        name_raw = buf[s : s + 8]
        vsize, rva, rsize, roff, _, _, _, _, chars = struct.unpack_from("<IIIIIIHHI", buf, s + 8)
        secs.append((name_raw, rva, vsize, roff, rsize, chars))
    return pe, opt_sz, secs


def find_detour_info(img, secs):
    """Parse Microsoft Detours .detour section header (signature 0x00727444) if present."""
    for name_raw, rva, vsize, _, _, _ in secs:
        if name_raw.rstrip(b"\0") == b".detour" and rva + 0x40 <= len(img):
            cb_hdr, sig = struct.unpack_from("<II", img, rva)
            if cb_hdr == 0x40 and sig == 0x00727444:
                fields = struct.unpack_from("<16I", img, rva)
                info = {
                    "detour_rva": rva,
                    "orig_imp_rva": fields[4],
                    "orig_imp_size": fields[5],
                    "orig_iat_rva": fields[8],
                    "orig_iat_size": fields[9],
                    "orig_size_of_image": fields[10],
                    "cb_pre_pe": fields[11],
                    "has_valid_pe": False,
                }
                # Check if embedded PE header at rva + 0x40 is intact
                hdr_off = rva + 0x40
                if hdr_off + 0x40 <= len(img) and img[hdr_off : hdr_off + 2] == b"MZ":
                    pe_rel = struct.unpack_from("<I", img, hdr_off + 0x3C)[0]
                    if 0 < pe_rel < 0x400 and hdr_off + pe_rel + 4 <= len(img):
                        if img[hdr_off + pe_rel : hdr_off + pe_rel + 4] == b"PE\0\0":
                            info["has_valid_pe"] = True
                            info["pe_off"] = hdr_off
                return info
    return None


def parse_import_dir(img, imp_rva, imp_size, image_base):
    """Parse standard PE import directory into {iat_va: (dll, func_name)} and max referenced RVA."""
    slots = {}
    max_rva = imp_rva + imp_size
    if imp_rva == 0 or imp_rva + 20 > len(img):
        return slots, max_rva
    for o in range(0, max(imp_size, 0x400), 20):
        if imp_rva + o + 20 > len(img):
            break
        oft, ts, fwd, name_rva, ft = struct.unpack_from("<IIIII", img, imp_rva + o)
        if not any((oft, ts, fwd, name_rva, ft)):
            break
        if name_rva >= len(img) or ft >= len(img):
            continue
        end = img.find(b"\0", name_rva)
        if end < 0:
            continue
        dll = img[name_rva:end].decode("ascii", errors="replace")
        max_rva = max(max_rva, end + 1)
        thunk_rva = oft if oft and oft < len(img) else ft
        slot_rva = ft
        while thunk_rva + 4 <= len(img) and slot_rva + 4 <= len(img):
            val = struct.unpack_from("<I", img, thunk_rva)[0]
            if val == 0:
                break
            if val & 0x80000000:
                fname = f"Ordinal_{val & 0xFFFF}"
            elif val + 2 < len(img):
                hend = img.find(b"\0", val + 2)
                if hend > val + 2:
                    fname = img[val + 2 : hend].decode("ascii", errors="replace")
                    max_rva = max(max_rva, hend + 1)
                else:
                    fname = f"Unknown_{val:x}"
            else:
                fname = f"Unknown_{val:x}"
            slots[image_base + slot_rva] = (dll, fname)
            thunk_rva += 4
            slot_rva += 4
        max_rva = max(max_rva, thunk_rva + 4)
    return slots, max_rva


def find_iat_by_code_scan(img, code_lo, code_hi, image_base):
    """Fallback IAT discovery: count FF 15 / FF 25 [X] indirect targets in code."""
    targets = Counter()
    for i in range(code_lo, min(code_hi, len(img) - 6)):
        if img[i] == 0xFF and img[i + 1] in (0x15, 0x25):
            t = struct.unpack_from("<I", img, i + 2)[0]
            if image_base <= t < image_base + len(img):
                targets[t] += 1
    if not targets:
        return 0, 0
    buckets = Counter()
    for t, c in targets.items():
        buckets[t & ~0xFFF] += c
    best_page = buckets.most_common(1)[0][0]
    page_slots = sorted(t for t in targets if (t & ~0xFFF) == best_page)
    return page_slots[0] - image_base, (page_slots[-1] - page_slots[0]) + 4


def find_msvc_oep(img, text_lo, text_hi, image_base, resolved_iat):
    """Detect MSVC WinMainCRTStartup / mainCRTStartup via GetStartupInfo -> SEH prologue -> call cookie; jmp tmain."""
    startup_slots = [
        va for va, (dll, fn, _) in resolved_iat.items()
        if fn in ("GetStartupInfoW", "GetStartupInfoA")
    ]
    for slot in startup_slots:
        pat = b"\xff\x15" + struct.pack("<I", slot)
        pos = img.find(pat, text_lo, text_hi)
        while pos >= 0:
            # Walk back up to 0x80 bytes for MSVC SEH prologue: 6a <sz> 68 <imm32> e8 <rel32>
            for back in range(pos - 8, max(text_lo, pos - 0x80), -1):
                if img[back] == 0x6A and img[back + 2] == 0x68 and img[back + 7] == 0xE8:
                    tmain_va = image_base + back
                    # Search for: e8 <rel32> e9 <rel32 -> tmain_va>
                    for p in range(text_lo + 5, text_hi - 5):
                        if img[p] == 0xE9 and img[p - 5] == 0xE8:
                            rel = struct.unpack_from("<i", img, p + 1)[0]
                            if (image_base + p + 5 + rel) == tmain_va:
                                return (p - 5), f"call 0x{image_base + p + struct.unpack_from('<i', img, p - 4)[0]:x}; jmp 0x{tmain_va:x}"
            pos = img.find(pat, pos + 1, text_hi)
    return 0, None


def main():
    ap = argparse.ArgumentParser(description="Extract analysable PE and resolved IAT from Windows full-memory minidump.")
    ap.add_argument("dump", help="Input .dmp file (read-only)")
    ap.add_argument("out_exe", help="Output PE path")
    ap.add_argument("--imports-out", default="", help="Output TSV path for resolved IAT entries")
    ap.add_argument("--module", type=int, default=0, help="Module index in ModuleList (default 0)")
    ap.add_argument("--verify-pages", type=int, default=50, help="Random 4KB pages to verify byte-for-byte")
    args = ap.parse_args()

    dmp = Minidump(args.dump)
    try:
        base, size, mod_path = dmp.modules[args.module]
        print(f"Module {args.module}: {mod_path} @ 0x{base:08x}, size 0x{size:x} ({size} bytes)")
        img, got = dmp.read_mem(base, size)
        if got != size:
            print(f"WARNING: read {got}/{size} bytes of module image", file=sys.stderr)

        parsed = parse_pe_sections(img, 0)
        if not parsed:
            raise ValueError("Invalid PE header in module image")
        pe_off, opt_sz, orig_secs = parsed

        detour = find_detour_info(img, orig_secs)
        if detour:
            print(
                f"Detours header found at RVA 0x{detour['detour_rva']:x}: "
                f"orig_imp=0x{detour['orig_imp_rva']:x} (0x{detour['orig_imp_size']:x}), "
                f"orig_iat=0x{detour['orig_iat_rva']:x} (0x{detour['orig_iat_size']:x}), "
                f"embedded_pe_valid={detour['has_valid_pe']}"
            )
            if not detour["has_valid_pe"]:
                print("Section table decision: .detour embedded NT header is zeroed; rebuilding clean sections from dump + IAT/Import boundaries.")
        else:
            print("Section table decision: no .detour header; keeping dump sections.")

        # Determine IAT and Import Directory RVAs
        if detour and detour["orig_iat_rva"]:
            iat_rva = detour["orig_iat_rva"]
            iat_size = detour["orig_iat_size"]
            imp_rva = detour["orig_imp_rva"]
            imp_size = detour["orig_imp_size"]
        else:
            sec0_rva, sec0_vsize = orig_secs[0][1], orig_secs[0][2]
            iat_rva, iat_size = find_iat_by_code_scan(img, sec0_rva, sec0_rva + sec0_vsize, base)
            imp_rva, imp_size = 0, 0
            print(f"Code-scan IAT: RVA 0x{iat_rva:x}, size 0x{iat_size:x}")

        oft_slots, max_imp_rva = parse_import_dir(img, imp_rva, imp_size, base)

        # Build DLL export map from all 32-bit modules in dump
        va_to_exp, mod_ranges = build_dll_exports(dmp, base)
        print(f"Indexed {len(va_to_exp)} exports across {len(mod_ranges)} 32-bit DLLs in dump")

        # Resolve every non-zero IAT slot
        resolved = {}
        n_resolved = 0
        n_unresolved = 0
        how_counts = Counter()
        for off in range(0, iat_size, 4):
            slot_va = base + iat_rva + off
            ptr = struct.unpack_from("<I", img, iat_rva + off)[0]
            if ptr == 0:
                continue
            dll, fname, how = None, None, None
            if ptr in va_to_exp:
                dll, fname = va_to_exp[ptr]
                how = "dll-export"
            else:
                res, hops = follow_stub(dmp, ptr, va_to_exp, max_hops=3)
                if res:
                    dll, fname = res
                    how = f"stub-hop-{hops}"
            if slot_va in oft_slots:
                odll, ofn = oft_slots[slot_va]
                if dll is None:
                    dll, fname, how = odll, ofn, "orig-import-dir"
                else:
                    # Prefer original import name if DLL export matched an alias/forwarder in KERNELBASE/ntdll
                    dll, fname, how = odll, ofn, how + "+oft"
            if dll is None:
                dll, fname, how = "UNRESOLVED", f"0x{ptr:08x}", "UNRESOLVED"
                n_unresolved += 1
            else:
                n_resolved += 1
            how_counts[how] += 1
            resolved[slot_va] = (dll, fname, how)

        total_slots = n_resolved + n_unresolved
        pct = 100.0 * n_resolved / total_slots if total_slots else 0.0
        print(f"IAT resolution: {n_resolved}/{total_slots} resolved ({pct:.1f}%), {n_unresolved} UNRESOLVED — {dict(how_counts)}")

        # Build clean section table covering full image with raw_off == RVA (FileAlignment = SectionAlignment = 0x1000)
        new_secs = []
        sec0_name, sec0_rva, sec0_vsize, _, _, sec0_chars = orig_secs[0]
        sec0_end = align_up(sec0_rva + sec0_vsize, 0x1000)

        if iat_rva > sec0_rva and iat_rva < sec0_end:
            # Split merged first section at IAT (.text -> .rdata) and after ImportDir/strings (.rdata -> .data)
            rdata_rva = iat_rva & ~0xFFF
            rdata_end = align_up(max(max_imp_rva, rdata_rva + iat_size), 0x1000)
            if rdata_end >= sec0_end:
                rdata_end = sec0_end
            new_secs.append((b".text", sec0_rva, rdata_rva - sec0_rva, 0x60000020))  # CODE | RX
            new_secs.append((b".rdata", rdata_rva, rdata_end - rdata_rva, 0x40000040))  # INITIALIZED_DATA | R
            if sec0_end > rdata_end:
                new_secs.append((b".data", rdata_end, sec0_end - rdata_end, 0xC0000040))  # INITIALIZED_DATA | RW
            rest_start = 1
        else:
            rest_start = 0

        extra_idx = 0
        for name_raw, rva, vsize, _, _, chars in orig_secs[rest_start:]:
            sz = align_up(vsize, 0x1000)
            if rva + sz > size:
                sz = size - rva
            clean_name = name_raw.rstrip(b"\0")
            if not clean_name or any(b < 0x20 or b >= 0x7F or b == 0x20 for b in clean_name):
                clean_name = f".pack{extra_idx}".encode("ascii")
                extra_idx += 1
            # Normalize characteristics: code RX, data RW
            is_code = bool(chars & 0x20000000) and clean_name == b".text"
            new_chars = 0x60000020 if is_code else 0xC0000040
            if clean_name == b".rsrc":
                new_chars = 0x40000040
            new_secs.append((clean_name[:8], rva, sz, new_chars))

        # Ensure contiguous non-overlapping coverage (trim any overlap to next section's RVA)
        for i in range(len(new_secs) - 1):
            nm, rva, sz, ch = new_secs[i]
            nxt_rva = new_secs[i + 1][1]
            if rva + sz > nxt_rva:
                new_secs[i] = (nm, rva, nxt_rva - rva, ch)

        # Find OEP in .text
        text_lo = new_secs[0][1]
        text_hi = text_lo + new_secs[0][2]
        oep_rva, oep_note = find_msvc_oep(img, text_lo, text_hi, base, resolved)
        if oep_rva:
            print(f"OEP detected: RVA 0x{oep_rva:08x} (VA 0x{base + oep_rva:08x}) — {oep_note}")
        else:
            print("OEP: not detected, leaving AddressOfEntryPoint = 0")

        # Assemble output image (copy full memory image, patch PE headers in page 0 only)
        out = bytearray(img)
        opt = pe_off + 24
        # NumberOfSections
        struct.pack_into("<H", out, pe_off + 6, len(new_secs))
        # AddressOfEntryPoint
        struct.pack_into("<I", out, opt + 16, oep_rva)
        # BaseOfCode / BaseOfData
        struct.pack_into("<I", out, opt + 20, new_secs[0][1])
        if len(new_secs) > 1:
            struct.pack_into("<I", out, opt + 24, new_secs[1][1])
        # ImageBase, SectionAlignment = 0x1000, FileAlignment = 0x1000
        struct.pack_into("<I", out, opt + 28, base)
        struct.pack_into("<II", out, opt + 32, 0x1000, 0x1000)
        # SizeOfImage, SizeOfHeaders
        struct.pack_into("<II", out, opt + 56, align_up(size, 0x1000), 0x1000)
        # CheckSum = 0
        struct.pack_into("<I", out, opt + 64, 0)
        # DataDirectory[1] Import & DataDirectory[12] IAT
        if imp_rva and imp_size:
            struct.pack_into("<II", out, opt + 96 + 1 * 8, imp_rva, imp_size)
        if iat_rva and iat_size:
            struct.pack_into("<II", out, opt + 96 + 12 * 8, iat_rva, iat_size)

        # Write section table (clear old area first)
        sec_table_off = opt + opt_sz
        if sec_table_off + len(new_secs) * 40 > 0x1000:
            raise ValueError("Section table exceeds header page 0x1000")
        out[sec_table_off:0x1000] = b"\0" * (0x1000 - sec_table_off)
        print("Output sections:")
        for idx, (nm, rva, sz, ch) in enumerate(new_secs):
            s = sec_table_off + idx * 40
            nm8 = nm.ljust(8, b"\0")[:8]
            out[s : s + 8] = nm8
            struct.pack_into("<IIIIIIHHI", out, s + 8, sz, rva, sz, rva, 0, 0, 0, 0, ch)
            print(f"  [{idx}] {nm.decode():8s} VA=0x{base+rva:08x} RVA=0x{rva:08x} Size=0x{sz:08x} Chars=0x{ch:08x}")

        os.makedirs(os.path.dirname(os.path.abspath(args.out_exe)), exist_ok=True)
        with open(args.out_exe, "wb") as wf:
            wf.write(out)
        print(f"Wrote {args.out_exe} ({len(out)} bytes)")

        if args.imports_out:
            os.makedirs(os.path.dirname(os.path.abspath(args.imports_out)), exist_ok=True)
            with open(args.imports_out, "w", encoding="utf-8", newline="\n") as tf:
                tf.write("iat_va\tdll\tname\thow\n")
                for va in sorted(resolved):
                    dll, fname, how = resolved[va]
                    tf.write(f"0x{va:08x}\t{dll}\t{fname}\t{how}\n")
            print(f"Wrote {args.imports_out} ({len(resolved)} entries)")

        # Verify random 4KB pages against dump byte-for-byte
        if args.verify_pages > 0:
            rng = random.Random(20261217)
            npages = size // 0x1000
            picks = rng.sample(range(1, npages), min(args.verify_pages, npages - 1))
            mismatches = 0
            for pg in picks:
                rva = pg * 0x1000
                dmp_pg, _ = dmp.read_mem(base + rva, 0x1000)
                if out[rva : rva + 0x1000] != dmp_pg:
                    mismatches += 1
            print(f"Page verification: {len(picks) - mismatches}/{len(picks)} random 4KB pages identical to dump (seed 20261217)")
            if mismatches:
                sys.exit(2)
    finally:
        dmp.close()


if __name__ == "__main__":
    main()
