"""Small PNG reader, shrinker and 3DS texture writer. Needs nothing installed."""
import struct
import zlib


class ImageError(Exception):
    pass


class Image:
    """RGBA pixels, one bytearray, top row first."""

    def __init__(self, width, height, data=None):
        self.width, self.height = width, height
        self.data = data if data is not None else bytearray(width * height * 4)

    def crop(self, x, y, width, height):
        out = Image(width, height)
        for row in range(height):
            start = ((y + row) * self.width + x) * 4
            out.data[row * width * 4:(row + 1) * width * 4] = self.data[start:start + width * 4]
        return out

    def bounds(self):
        """The box holding every visible pixel, as (x, y, width, height)."""
        alpha = self.data[3::4]
        rows = [y for y in range(self.height) if any(alpha[y * self.width:(y + 1) * self.width])]
        if not rows:
            return 0, 0, 1, 1
        columns = [x for x in range(self.width) if any(alpha[x::self.width])]
        return columns[0], rows[0], columns[-1] - columns[0] + 1, rows[-1] - rows[0] + 1

    def resized(self, width, height):
        """Averages every source pixel that each new pixel covers."""
        wide = _weights(self.width, width)
        tall = _weights(self.height, height)
        rows = []
        for y in range(self.height):
            base, row = y * self.width * 4, []
            for spans in wide:
                r = g = b = a = 0.0
                for x, share in spans:
                    i = base + x * 4
                    alpha = self.data[i + 3] * share
                    r += self.data[i] * alpha
                    g += self.data[i + 1] * alpha
                    b += self.data[i + 2] * alpha
                    a += alpha
                row.append((r, g, b, a))
            rows.append(row)
        out = Image(width, height)
        at = 0
        for spans in tall:
            for x in range(width):
                r = g = b = a = 0.0
                for y, share in spans:
                    pr, pg, pb, pa = rows[y][x]
                    r += pr * share
                    g += pg * share
                    b += pb * share
                    a += pa * share
                if a > 0:
                    out.data[at:at + 4] = bytes((min(255, round(r / a)), min(255, round(g / a)),
                                                 min(255, round(b / a)), min(255, round(a))))
                at += 4
        return out


def _weights(old, new):
    out, step = [], old / new
    for i in range(new):
        left, right, spans = i * step, (i + 1) * step, []
        x = int(left)
        while x < old and x < right - 1e-9:
            share = min(right, x + 1) - max(left, x)
            if share > 1e-9:
                spans.append((x, share / step))
            x += 1
        out.append(spans)
    return out


def read_png(path):
    with open(path, "rb") as handle:
        raw = handle.read()
    if raw[:8] != b"\x89PNG\r\n\x1a\n":
        raise ImageError("%s is not a PNG" % path)
    pos, packed, palette, clear, info = 8, [], b"", b"", None
    while pos + 8 <= len(raw):
        size, kind = struct.unpack(">I4s", raw[pos:pos + 8])
        body = raw[pos + 8:pos + 8 + size]
        pos += size + 12
        if kind == b"IHDR":
            info = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = body
        elif kind == b"tRNS":
            clear = body
        elif kind == b"IDAT":
            packed.append(body)
        elif kind == b"IEND":
            break
    if info is None:
        raise ImageError("%s has no header" % path)
    width, height, depth, color, _, _, interlaced = info
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(color)
    if depth != 8 or interlaced or channels is None:
        raise ImageError("%s uses a PNG style this tool can't read yet" % path)
    try:
        flat = zlib.decompress(b"".join(packed))
    except zlib.error as problem:
        raise ImageError("%s is damaged (%s)" % (path, problem))
    stride = width * channels
    if len(flat) < (stride + 1) * height:
        raise ImageError("%s is cut short" % path)
    out, above = Image(width, height), bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        line = _unfilter(flat[start], bytearray(flat[start + 1:start + 1 + stride]), above, channels)
        above = line
        at = y * width * 4
        end = at + width * 4
        if color == 6:
            out.data[at:end] = line
            continue
        out.data[at + 3:end:4] = b"\xff" * width
        if color == 2:
            for c in range(3):
                out.data[at + c:end:4] = line[c::3]
        elif color == 3:
            for x, index in enumerate(line):
                out.data[at + x * 4:at + x * 4 + 3] = palette[index * 3:index * 3 + 3]
                if index < len(clear):
                    out.data[at + x * 4 + 3] = clear[index]
        else:
            for c in range(3):
                out.data[at + c:end:4] = line[0::channels]
            if color == 4:
                out.data[at + 3:end:4] = line[1::2]
    return out


def _unfilter(kind, line, above, step):
    if kind == 0:
        return line
    for i in range(len(line)):
        left = line[i - step] if i >= step else 0
        up = above[i]
        if kind == 1:
            guess = left
        elif kind == 2:
            guess = up
        elif kind == 3:
            guess = (left + up) >> 1
        elif kind == 4:
            corner = above[i - step] if i >= step else 0
            p = left + up - corner
            a, b, c = abs(p - left), abs(p - up), abs(p - corner)
            guess = left if a <= b and a <= c else up if b <= c else corner
        else:
            raise ImageError("unknown PNG row type %d" % kind)
        line[i] = (line[i] + guess) & 255
    return line


class Atlas:
    """Packs many small pictures into one square texture."""
    GAP = 2

    def __init__(self):
        self.entries = []

    def add(self, name, image, solid=False):
        """solid pictures (ground tiles) get their edges repeated to hide seams."""
        self.entries.append((name, image, solid))

    def pack_sheets(self, size, most):
        """For the sharper art: as many sheets of this size as it takes. Returns them and {name: (sheet, x, y)}."""
        waiting, sheets, spots = sorted(self.entries, key=lambda e: (-e[1].height, e[0])), [], {}
        while waiting:
            if len(sheets) == most:
                raise ImageError("the sharper art doesn't fit")
            page, late, x, y, tall = Atlas(), [], self.GAP, self.GAP, 0
            places = {}
            for entry in waiting:
                name, image, _ = entry
                if x + image.width + self.GAP > size:
                    x, y, tall = self.GAP, y + tall + self.GAP, 0
                if x + image.width + self.GAP > size or y + image.height + self.GAP > size:
                    late.append(entry)
                    continue
                places[name] = (x, y)
                page.entries.append(entry)
                x += image.width + self.GAP
                tall = max(tall, image.height)
            if not places:
                raise ImageError("%s is too big" % late[0][0])
            for name, (x, y) in places.items():
                spots[name] = (len(sheets), x, y)
            sheets.append(page.draw(size, places))
            waiting = late
        return sheets, spots

    def pack(self):
        size = 64
        while size <= 1024:
            spots = self._place(size)
            if spots is not None:
                break
            size *= 2
        else:
            raise ImageError("the art doesn't fit in one texture")
        return self.draw(size, spots), spots

    def draw(self, size, spots):
        sheet = Image(size, size)
        for name, image, solid in self.entries:
            x, y = spots[name]
            edge = range(-1, 1) if solid else (0,)
            low, high = (-1, 1) if edge != (0,) else (0, 0)
            for row in range(low, image.height + high):
                source = min(max(row, 0), image.height - 1) * image.width * 4
                line = image.data[source:source + image.width * 4]
                if solid:
                    line = line[:4] + line + line[-4:]
                at = ((y + row) * size + x + low) * 4
                sheet.data[at:at + len(line)] = line
        return sheet

    def _place(self, size):
        gap, x, y, tall, spots = self.GAP, self.GAP, self.GAP, 0, {}
        for name, image, _ in sorted(self.entries, key=lambda e: (-e[1].height, e[0])):
            if x + image.width + gap > size:
                x, y, tall = gap, y + tall + gap, 0
            if x + image.width + gap > size or y + image.height + gap > size:
                return None
            spots[name] = (x, y)
            x += image.width + gap
            tall = max(tall, image.height)
        return spots


def to_3ds(image):
    """The 3DS reads textures as 8x8 blocks in a zigzag order, colors reversed."""
    order = [(sum(((i >> (2 * b)) & 1) << b for b in range(3)),
              sum(((i >> (2 * b + 1)) & 1) << b for b in range(3))) for i in range(64)]
    out, data, width = bytearray(), image.data, image.width
    for top in range(0, image.height, 8):
        for left in range(0, width, 8):
            for x, y in order:
                i = ((top + y) * width + left + x) * 4
                out += data[i:i + 4][::-1]
    return bytes(out)
