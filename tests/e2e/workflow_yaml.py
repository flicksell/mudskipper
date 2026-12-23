"""Reads the part of YAML that this repository's workflows are written in, with nothing but the
standard library. What it does not know (anchors, tags, several documents, keys that are no plain
word) is an error, not a guess: a check of a workflow must not pass over what GitHub would run."""

import re


class Unsupported(ValueError):
    pass


class Text(str):
    """A scalar, with the number of the line it starts at."""

    line = 0


def _text(value, line):
    text = Text(value)
    text.line = line
    return text


_KEY = re.compile(r"""(?:"([^"\\]*)"|'([^']*)'|([A-Za-z_][\w .()/-]*?|\d[\w.-]*))\s*:(?=\s|$)""")


class _Reader:
    def __init__(self, source):
        if "\t" in source:
            raise Unsupported("a tab")
        self.lines = source.replace("\r\n", "\n").split("\n")
        self.at = 0

    def fail(self, what):
        raise Unsupported(f"line {self.at + 1}: {what}")

    # ------------------------------------------------------------ blocks

    def skip(self):
        while self.at < len(self.lines) and re.fullmatch(r"\s*(#.*)?", self.lines[self.at]):
            self.at += 1

    def indent(self):
        """The indentation of the next line that says something; -1 at the end."""
        self.skip()
        if self.at == len(self.lines):
            return -1
        line = self.lines[self.at]
        if re.match(r"(---|\.\.\.|%)", line):
            self.fail("several documents or a directive")
        return len(line) - len(line.lstrip(" "))

    def node(self, indent):
        line = self.lines[self.at][indent:]
        if re.match(r"-(\s|$)", line):
            return self.sequence(indent)
        if _KEY.match(line):
            return self.mapping(indent)
        return self.inline(indent, indent)

    def sequence(self, indent):
        items = []
        while self.indent() == indent and re.match(r"-(\s|$)", self.lines[self.at][indent:]):
            line = self.lines[self.at]
            rest = line[indent + 1 :]
            if re.fullmatch(r"\s*(#.*)?", rest):
                self.at += 1
                below = self.indent()
                items.append(self.node(below) if below > indent else None)
                continue
            # What follows the dash is a node of its own, as deep as it starts.
            inner = indent + 1 + len(rest) - len(rest.lstrip(" "))
            self.lines[self.at] = " " * inner + line[inner:]
            items.append(self.node(inner))
        if self.indent() > indent:
            self.fail("text that belongs to nothing")
        return items

    def mapping(self, indent):
        found = {}
        while self.indent() == indent:
            line = self.lines[self.at]
            match = _KEY.match(line[indent:])
            if not match:
                self.fail("no key")
            key = next(group for group in match.groups() if group is not None)
            if key in found:
                self.fail(f"`{key}` twice")
            found[key] = self.value(indent, indent + match.end())
        if self.indent() > indent:
            self.fail("text that belongs to nothing")
        return found

    def value(self, indent, column):
        """What follows a key: on its line from `column`, or below it."""
        rest = self.lines[self.at][column:].strip()
        if rest and not rest.startswith("#"):
            return self.inline(indent, column)
        self.at += 1
        below = self.indent()
        if below > indent:
            return self.node(below)
        if below == indent and re.match(r"-(\s|$)", self.lines[self.at][indent:]):
            return self.sequence(indent)  # a list may be as deep as its key
        return None

    # ------------------------------------------------------------ scalars and flow

    def inline(self, indent, column):
        line = self.lines[self.at]
        while column < len(line) and line[column] == " ":
            column += 1
        start = line[column]
        if start in "|>":
            return self.block(indent, line[column:])
        if start in "&*!%@`":
            self.fail(f"a value that starts with `{start}`")
        if start in "[{\"'":
            value, column = self.flow(column)
            if not re.fullmatch(r"\s*|\s+#.*", self.lines[self.at][column:]):
                self.fail("text after a value")
            self.at += 1
            return value
        number = self.at + 1
        value = re.split(r"\s#", line[column:], maxsplit=1)[0].strip()
        self.at += 1
        # A plain text goes on in deeper lines.
        while self.at < len(self.lines) and self.indent() > indent:
            more = re.split(r"\s#", self.lines[self.at], maxsplit=1)[0].strip()
            if _KEY.match(more):
                self.fail("a key inside a text")
            value += " " + more
            self.at += 1
        if re.search(r":(\s|$)", value):
            self.fail("`: ` in a plain text")
        return _text(value, number)

    def block(self, indent, header):
        if not re.fullmatch(r"[|>][+-]?\s*(#.*)?", header):
            self.fail("a block with an indentation of its own")
        number = self.at + 1
        self.at += 1
        body = []
        while self.at < len(self.lines):
            line = self.lines[self.at]
            if line.strip() and len(line) - len(line.lstrip(" ")) <= indent:
                break
            body.append(line)
            self.at += 1
        depth = min((len(line) - len(line.lstrip(" ")) for line in body if line.strip()), default=0)
        return _text("\n".join(line[depth:] for line in body), number)

    def flow(self, column):
        """The value in brackets, braces or quotes at `column`; and where it ends."""
        line = self.lines[self.at]
        number = self.at + 1
        if line[column] == "'":
            match = re.compile(r"'((?:[^']|'')*)'").match(line, column)
            if not match:
                self.fail("a quoted text over several lines")
            return _text(match[1].replace("''", "'"), number), match.end()
        if line[column] == '"':
            match = re.compile(r'"((?:[^"\\]|\\.)*)"').match(line, column)
            if not match:
                self.fail("a quoted text over several lines")
            if re.search(r'\\[^"\\ntr/]', match[1]):
                self.fail("an escaped character")  # `\\x24{{` would be an expression
            escapes = {"n": "\n", "t": "\t", "r": "\r"}
            text = re.sub(r"\\(.)", lambda found: escapes.get(found[1], found[1]), match[1])
            return _text(text, number), match.end()
        if line[column] in "[{":
            return self.collection(column)
        match = re.compile(r"[^,\[\]{}#&*!|>%@`\s](?:[^,\[\]{}#]|(?<=\S)#)*").match(line, column)
        if not match:
            self.fail("a value this does not read")
        return _text(match[0].strip(), number), match.end()

    def collection(self, column):
        mapping = self.lines[self.at][column] == "{"
        end = "}" if mapping else "]"
        found = {} if mapping else []
        column = self.space(column + 1)
        while self.lines[self.at][column] != end:
            if mapping:
                match = _KEY.match(self.lines[self.at], column)
                if not match:
                    self.fail("no key")
                key = next(group for group in match.groups() if group is not None)
                if key in found:
                    self.fail(f"`{key}` twice")
                found[key], column = self.flow(self.space(match.end()))
            else:
                value, column = self.flow(column)
                found.append(value)
            column = self.space(column)
            if self.lines[self.at][column] == ",":
                column = self.space(column + 1)
            elif self.lines[self.at][column] != end:
                self.fail(f"no `,` or `{end}`")
        return found, column + 1

    def space(self, column):
        """The next column that holds something, which may be on a line below."""
        while True:
            line = self.lines[self.at]
            while column < len(line) and line[column] == " ":
                column += 1
            if column < len(line) and line[column] != "#":
                return column
            self.at += 1
            column = 0
            if self.at == len(self.lines):
                self.at -= 1
                self.fail("a list that does not end")


def read(source):
    """The YAML text `source` as dictionaries, lists and Text; None for nothing."""
    reader = _Reader(source)
    depth = reader.indent()
    if depth < 0:
        return None
    if depth > 0:
        reader.fail("an indented document")
    found = reader.node(0)
    if reader.indent() >= 0:
        reader.fail("text that belongs to nothing")
    return found
