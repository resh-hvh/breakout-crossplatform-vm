#!/usr/bin/env python3
"""Assemble the text format documented in docs/vm.md into a C99 header."""

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re


MAX_CODE = 4096
RAM_CELLS = 128
SCREEN_WIDTH = 40
SCREEN_HEIGHT = 25

OPCODES = {
    "YIELD": (0x00, ()),
    "PUSH": (0x01, ("word",)),
    "LOAD": (0x02, ("cell",)),
    "STORE": (0x03, ("cell",)),
    "GET": (0x04, ()),
    "SET": (0x05, ()),
    "DUP": (0x06, ()),
    "DROP": (0x07, ()),
    "ADD": (0x08, ()),
    "SUB": (0x09, ()),
    "MUL": (0x0A, ()),
    "DIV": (0x0B, ()),
    "MOD": (0x0C, ()),
    "EQ": (0x0D, ()),
    "LT": (0x0E, ()),
    "GT": (0x0F, ()),
    "JMP": (0x10, ("target",)),
    "JZ": (0x11, ("target",)),
    "JNZ": (0x12, ("target",)),
    "CALL": (0x13, ("target",)),
    "RET": (0x14, ()),
    "BTN": (0x15, ("button",)),
    "CLEAR": (0x16, ()),
    "PUT": (0x17, ()),
    "TEXT": (0x18, ("x", "y", "attr", "text")),
}

LIMITS = {
    "word": (-32768, 32767),
    "cell": (0, RAM_CELLS - 1),
    "button": (0, 3),
    "x": (0, SCREEN_WIDTH - 1),
    "y": (0, SCREEN_HEIGHT - 1),
    "attr": (0, 127),
}
WIDE_OPERANDS = {"word", "target"}
IDENTIFIER = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
INTEGER = re.compile(r"[+-]?(?:0[xX][0-9a-fA-F]+|[0-9]+)")
TOKEN = re.compile(r'\s*("(?:[^"\\]|\\.)*"|[^\s#"]+)(?=\s|#|$)')


class AssemblyError(ValueError):
    """An invalid instruction, symbol, or operand in the source file."""


@dataclass(frozen=True)
class Instruction:
    line: int
    offset: int
    name: str
    args: tuple
    payload: bytes


def tokenize(line):
    tokens = []
    position = 0
    while position < len(line):
        if not line[position:].strip() or line[position:].lstrip().startswith("#"):
            break
        match = TOKEN.match(line, position)
        if match is None:
            raise AssemblyError("invalid token or missing whitespace between tokens")
        tokens.append(match[1])
        position = match.end()
    return tokens


def integer(token):
    if not INTEGER.fullmatch(token):
        raise AssemblyError(f"expected integer literal, got {token!r}")
    base = 16 if token.lstrip("+-").lower().startswith("0x") else 10
    try:
        return int(token, base)
    except ValueError as error:
        raise AssemblyError(f"invalid integer {token!r}") from error


def define(symbols, name, value):
    if not IDENTIFIER.fullmatch(name):
        raise AssemblyError(f"invalid symbol name {name!r}")
    if name in symbols:
        raise AssemblyError(f"duplicate symbol {name!r}")
    symbols[name] = value


def text_payload(token):
    if not token.startswith('"'):
        raise AssemblyError("TEXT requires a double-quoted string")
    try:
        value = json.loads(token)
    except ValueError as error:
        raise AssemblyError("invalid TEXT string escape") from error
    if not 1 <= len(value) <= SCREEN_WIDTH:
        raise AssemblyError(f"TEXT requires 1 to {SCREEN_WIDTH} characters")
    if any(not 32 <= ord(character) <= 126 for character in value):
        raise AssemblyError("TEXT requires printable ASCII")
    return value.encode("ascii")


def parse(source):
    symbols = {}
    instructions = []
    offset = 0
    for line_no, line in enumerate(source.splitlines(), start=1):
        try:
            tokens = tokenize(line)
            if tokens and tokens[0].endswith(":"):
                define(symbols, tokens.pop(0)[:-1], ("label", offset))
            if not tokens:
                continue
            name, *args = tokens
            if name == ".equ":
                if len(args) != 2:
                    raise AssemblyError("usage: .equ NAME INTEGER")
                define(symbols, args[0], ("constant", integer(args[1])))
                continue
            if name not in OPCODES:
                raise AssemblyError(f"unknown opcode {name!r}")
            _, kinds = OPCODES[name]
            if len(args) != len(kinds):
                raise AssemblyError(f"{name} requires {len(kinds)} operand(s)")
            payload = text_payload(args[-1]) if name == "TEXT" else b""
            instructions.append(Instruction(line_no, offset, name, tuple(args), payload))
            offset += 1 + sum(2 if kind in WIDE_OPERANDS else 1 for kind in kinds)
            offset += len(payload)
            if offset > MAX_CODE:
                raise AssemblyError(f"program exceeds {MAX_CODE} bytes")
        except AssemblyError as error:
            raise AssemblyError(f"line {line_no}: {error}") from error
    if not instructions:
        raise AssemblyError("program has no instructions")
    return symbols, instructions


def resolve(token, kind, symbols, boundaries):
    if kind == "target":
        symbol = symbols.get(token)
        if symbol is None or symbol[0] != "label" or symbol[1] not in boundaries:
            raise AssemblyError(f"expected an instruction label, got {token!r}")
        return symbol[1]

    if IDENTIFIER.fullmatch(token):
        symbol = symbols.get(token)
        if symbol is None or symbol[0] != "constant":
            raise AssemblyError(f"unknown constant {token!r}")
        value = symbol[1]
    else:
        value = integer(token)
    minimum, maximum = LIMITS[kind]
    if not minimum <= value <= maximum:
        raise AssemblyError(f"{kind} operand {value} is outside {minimum}..{maximum}")
    return value


def assemble(source):
    symbols, instructions = parse(source)
    boundaries = {instruction.offset for instruction in instructions}
    code = bytearray()
    for instruction in instructions:
        try:
            opcode, kinds = OPCODES[instruction.name]
            if instruction.name == "CALL" and instruction.offset + 3 not in boundaries:
                raise AssemblyError("CALL requires a following instruction for its return address")
            encoded = bytearray([opcode])
            for token, kind in zip(instruction.args, kinds):
                if kind == "text":
                    if encoded[1] + len(instruction.payload) > SCREEN_WIDTH:
                        raise AssemblyError("TEXT extends beyond the right screen edge")
                    encoded.append(len(instruction.payload))
                    encoded.extend(instruction.payload)
                    continue
                value = resolve(token, kind, symbols, boundaries)
                if kind in WIDE_OPERANDS:
                    encoded.extend((value & 0xFFFF).to_bytes(2, byteorder="little"))
                else:
                    encoded.append(value)
            code.extend(encoded)
        except AssemblyError as error:
            raise AssemblyError(f"line {instruction.line}: {error}") from error
    return bytes(code)


def make_header(code):
    lines = [
        "/* Generated by tools/asm.py. */",
        "#ifndef BREAKOUT_BYTECODE_H",
        "#define BREAKOUT_BYTECODE_H",
        "",
        "#include <stdint.h>",
        "",
        f"#define BREAKOUT_BYTECODE_SIZE {len(code)}u",
        "static const uint8_t breakout_bytecode[BREAKOUT_BYTECODE_SIZE] = {",
    ]
    for offset in range(0, len(code), 12):
        values = ", ".join(f"0x{value:02X}" for value in code[offset:offset + 12])
        lines.append(f"    {values},")
    lines.extend(("};", "", "#endif", ""))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        code = assemble(args.source.read_text(encoding="utf-8"))
    except (AssemblyError, OSError, UnicodeError) as error:
        parser.exit(1, f"{args.source}: {error}\n")
    try:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(make_header(code).encode("ascii"))
    except OSError as error:
        parser.exit(1, f"{args.output}: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
