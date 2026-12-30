"""Reads Godot 3 text files (.tres and .tscn) into plain Python values."""
import re


class ParseError(Exception):
    pass


class Call:
    """A constructor such as Vector2( 1, 2 ) or ExtResource( 3 )."""
    __slots__ = ("name", "args")

    def __init__(self, name, args):
        self.name = name
        self.args = args

    def __repr__(self):
        return "%s%r" % (self.name, tuple(self.args))


class Section:
    """One [header key=value] block and the properties below it."""

    def __init__(self, tag, attrs):
        self.tag = tag
        self.attrs = attrs
        self.props = {}


_SKIP = re.compile(r"(?:\s+|;[^\n]*)*")
_NUMBER = re.compile(r"[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?")
_WORD = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
_PROP = re.compile(r'(?:"((?:[^"\\]|\\.)*)"|([^\s=\[\]"][^=\n\[\]"]*?))\s*=')
_ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "b": "\b", "f": "\f"}
_CONSTANTS = {"true": True, "false": False, "null": None, "nil": None,
              "inf": float("inf"), "nan": float("nan")}


class Reader:
    def __init__(self, text):
        self.text = text
        self.pos = 0

    def fail(self, message):
        line = self.text.count("\n", 0, self.pos) + 1
        raise ParseError("line %d: %s" % (line, message))

    def skip(self):
        self.pos = _SKIP.match(self.text, self.pos).end()

    def peek(self):
        self.skip()
        return self.text[self.pos:self.pos + 1]

    def expect(self, char):
        if self.peek() != char:
            self.fail("expected %r, found %r" % (char, self.text[self.pos:self.pos + 12]))
        self.pos += 1

    def string(self):
        self.expect('"')
        out = []
        while True:
            if self.pos >= len(self.text):
                self.fail("text is missing its closing quote")
            char = self.text[self.pos]
            self.pos += 1
            if char == '"':
                return "".join(out)
            if char == "\\":
                code = self.text[self.pos:self.pos + 1]
                self.pos += 1
                if code == "u":
                    digits = self.text[self.pos:self.pos + 4]
                    try:
                        out.append(chr(int(digits, 16)))
                    except ValueError:
                        self.fail("bad \\u code")
                    self.pos += 4
                else:
                    out.append(_ESCAPES.get(code, code))
            else:
                out.append(char)

    def items(self, closer):
        """Comma separated values up to the closing character."""
        out = []
        while self.peek() != closer:
            value = self.value()
            if self.peek() == ":":          # only inside Object( ... )
                self.pos += 1
                value = (value, self.value())
            out.append(value)
            if self.peek() == ",":
                self.pos += 1
            elif self.peek() != closer:
                self.fail("expected ',' or %r" % closer)
        self.pos += 1
        return out

    def value(self):
        char = self.peek()
        if char == '"':
            return self.string()
        if char == "[":
            self.pos += 1
            return self.items("]")
        if char == "{":
            self.pos += 1
            out = {}
            while self.peek() != "}":
                key = self.value()
                self.expect(":")
                value = self.value()
                try:
                    out[key] = value
                except TypeError:
                    out[repr(key)] = value
                if self.peek() == ",":
                    self.pos += 1
                elif self.peek() != "}":
                    self.fail("expected ',' or '}'")
            self.pos += 1
            return out
        match = _NUMBER.match(self.text, self.pos)
        if match:
            self.pos = match.end()
            raw = match.group()
            return float(raw) if any(c in raw for c in ".eE") else int(raw)
        if self.text.startswith("-inf", self.pos):
            self.pos += 4
            return float("-inf")
        match = _WORD.match(self.text, self.pos)
        if not match:
            self.fail("unexpected %r" % self.text[self.pos:self.pos + 12])
        self.pos = match.end()
        word = match.group()
        if word in _CONSTANTS:
            return _CONSTANTS[word]
        if self.peek() == "(":
            self.pos += 1
            return Call(word, self.items(")"))
        return Call(word, [])

    def header(self):
        self.expect("[")
        self.skip()
        match = _WORD.match(self.text, self.pos)
        if not match:
            self.fail("bad section header")
        self.pos = match.end()
        attrs = {}
        while self.peek() != "]":
            key = _WORD.match(self.text, self.pos)
            if not key:
                self.fail("bad section header")
            self.pos = key.end()
            self.expect("=")
            attrs[key.group()] = self.value()
        self.pos += 1
        return Section(match.group(), attrs)


def parse(text):
    """Returns the list of sections in a .tres or .tscn file."""
    reader = Reader(text)
    sections = []
    while reader.peek():
        if reader.peek() == "[":
            sections.append(reader.header())
            continue
        if not sections:
            reader.fail("this is not a Godot text file")
        match = _PROP.match(reader.text, reader.pos)
        if not match:
            reader.fail("expected a property")
        reader.pos = match.end()
        name = match.group(1) if match.group(1) is not None else match.group(2)
        sections[-1].props[name] = reader.value()
    if not sections or sections[0].tag not in ("gd_resource", "gd_scene"):
        raise ParseError("this is not a Godot text file")
    return sections
