#!/usr/bin/env python3
"""LZ4 blocks (github.com/lz4/lz4, doc/lz4_Block_format.md) for nugget's lz4_decompress_block, which the game unpacks with.

compress(data) -> bytes; `python3 lz4pack.py --test` checks a round trip through the decoder below.
"""
import sys

MIN, WINDOW, DEPTH = 4, 65535, 64


def _length(n, out):  # the 15-and-up tail of a length
    n -= 15
    while n >= 255: out.append(255); n -= 255
    out.append(n)


def compress(data):
    data, n, out = bytes(data), len(data), bytearray()
    head, chain = {}, [0] * len(data)  # hash chains over 4-byte keys
    lit = i = 0
    end = n - 12  # the format: the last match starts 12 bytes before the end at the latest, the last 5 are literals

    def insert(j):
        k = data[j:j + 4]
        chain[j] = head.get(k, -1)
        head[k] = j

    def best(j):
        cand, got, at, tries = head.get(data[j:j + 4], -1), 0, 0, DEPTH
        while cand >= 0 and j - cand <= WINDOW and tries:
            m = 4
            while j + m < n - 5 and data[cand + m] == data[j + m]: m += 1
            if m > got: got, at = m, cand
            cand, tries = chain[cand], tries - 1
        return got, at

    while i < end:
        got, at = best(i)
        if got >= MIN:  # lazy: a longer match one byte on wins
            later, at2 = best(i + 1) if i + 1 < end else (0, 0)
            if later > got + 1:
                insert(i); i += 1; got, at = later, at2
        if got < MIN:
            insert(i); i += 1
            continue
        lits, ml = i - lit, got - MIN
        out.append(min(lits, 15) << 4 | min(ml, 15))
        if lits >= 15: _length(lits, out)
        out += data[lit:i]
        out += (i - at).to_bytes(2, "little")
        if ml >= 15: _length(ml, out)
        for j in range(i, min(i + got, end)): insert(j)
        i = lit = i + got
    lits = n - lit
    out.append(min(lits, 15) << 4)
    if lits >= 15: _length(lits, out)
    out += data[lit:]
    return bytes(out)


def decompress(src):  # as lz4_decompress_block
    out, i = bytearray(), 0
    while i < len(src):
        token = src[i]; i += 1
        n = token >> 4
        if n == 15:
            while True:
                b = src[i]; i += 1; n += b
                if b != 255: break
        out += src[i:i + n]; i += n
        if i >= len(src): break
        off = src[i] | src[i + 1] << 8; i += 2
        n = token & 15
        if n == 15:
            while True:
                b = src[i]; i += 1; n += b
                if b != 255: break
        for _ in range(n + 4): out.append(out[-off])
    return bytes(out)


if __name__ == "__main__" and sys.argv[1:] == ["--test"]:
    import random
    random.seed(1)
    cases = [b"", b"a", b"abcd" * 100, bytes(random.randrange(4) for _ in range(5000)), bytes(70000) + b"xyz" * 9, bytes(range(256)) * 300]
    for c in cases: assert decompress(compress(c)) == c, len(c)
    print("lz4pack ok")
