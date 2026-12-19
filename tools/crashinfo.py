"""crashinfo.py - read a Kenshi/RE_Kenshi minidump without a debugger.

    py tools\\crashinfo.py path\\to\\crashDump.dmp

Prints the exception code, the faulting module + offset (comparable with the
"RVA = 0x..." comments in KenshiLib headers), and return-address-looking
values on the faulting thread's stack, each mapped to module+offset.
"""
import struct, sys

def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u64(b, o): return struct.unpack_from('<Q', b, o)[0]

def main(path):
    b = open(path, 'rb').read()
    if b[:4] != b'MDMP': sys.exit('not a minidump')
    nstreams, rva = u32(b, 8), u32(b, 12)
    streams = {}
    for i in range(nstreams):
        t, size, loc = struct.unpack_from('<III', b, rva + i * 12)
        streams[t] = (loc, size)

    def mstr(r):
        n = u32(b, r)
        return b[r + 4:r + 4 + n].decode('utf-16le', 'replace')

    mods = []
    if 4 in streams:
        loc, _ = streams[4]
        for i in range(u32(b, loc)):
            m = loc + 4 + i * 108
            base, size = u64(b, m), u32(b, m + 8)
            mods.append((base, size, mstr(u32(b, m + 20)).split('\\')[-1]))

    def where(a):
        for base, size, name in mods:
            if base <= a < base + size: return '%s+0x%X' % (name, a - base)
        return None

    thread_id = None
    if 6 in streams:
        loc, _ = streams[6]
        thread_id = u32(b, loc)
        code, flags = u32(b, loc + 8), u32(b, loc + 12)
        addr = u64(b, loc + 24)
        nparams = u32(b, loc + 32)
        params = [u64(b, loc + 40 + 8 * k) for k in range(min(nparams, 3))]
        print('exception 0x%08X at 0x%X = %s' % (code, addr, where(addr)))
        if code == 0xC0000005 and len(params) >= 2:
            print('  access violation: %s address 0x%X' % (('read', 'write', '?', '?', '?', '?', '?', '?', 'exec')[params[0]] if params[0] < 9 else params[0], params[1]))

    # Stack scan of the faulting thread (no unwinding, just values that land in code).
    if 3 in streams and thread_id is not None:
        loc, _ = streams[3]
        for i in range(u32(b, loc)):
            t = loc + 4 + i * 48
            if u32(b, t) != thread_id: continue
            start, ssize, srva = u64(b, t + 24), u32(b, t + 32), u32(b, t + 36)
            stack = b[srva:srva + ssize]
            print('stack scan (thread %d, %d bytes):' % (thread_id, ssize))
            shown = 0
            for o in range(0, len(stack) - 8, 8):
                w = where(u64(stack, o))
                if w and not w.lower().startswith(('ntdll', 'kernel')):
                    print('  +0x%04X  %s' % (o, w)); shown += 1
                    if shown >= 40: break

if __name__ == '__main__':
    main(sys.argv[1])
