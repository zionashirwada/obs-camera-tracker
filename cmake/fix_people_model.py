import pathlib
import sys

GRAPH, INITIALIZER, VALUE_INFO = 7, 5, 13
TENSOR_NAME, VALUE_NAME = 8, 1
WEIGHTS = b"/model/decoder/decoder/integral/Identity_output_0"
PRODUCTS = {b"/model/decoder/decoder/integral%s/MatMul_output_0" % suffix for suffix in (b"", b"_1", b"_2")}
SECOND_DIMENSION_OF_ONE = b"\x08\x01"


def read_number(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 127) << shift
        shift += 7
        if byte < 128:
            return value, at


def write_number(value):
    result = bytearray()
    while value > 127:
        result.append(value & 127 | 128)
        value >>= 7
    result.append(value)
    return bytes(result)


def fields(data):
    at = 0
    while at < len(data):
        start = at
        tag, at = read_number(data, at)
        kind, content = tag & 7, None
        if kind == 2:
            size, at = read_number(data, at)
            content = data[at : at + size]
            at += size
        elif kind == 0:
            _, at = read_number(data, at)
        else:
            at += {1: 8, 5: 4}[kind]
        yield tag >> 3, content, data[start:at]


def block(field, content):
    return write_number(field << 3 | 2) + write_number(len(content)) + content


def name(content, field):
    return next((bytes(text) for number, text, _ in fields(content) if number == field), b"")


def fixed_graph(graph):
    result, changes = [], 0
    for field, content, whole in fields(graph):
        if field == INITIALIZER and name(content, TENSOR_NAME) == WEIGHTS:
            whole = block(field, bytes(content) + SECOND_DIMENSION_OF_ONE)
            changes += 1
        elif field == VALUE_INFO and name(content, VALUE_NAME) in PRODUCTS:
            whole = b""
            changes += 1
        result.append(whole)
    if changes != 1 + len(PRODUCTS):
        sys.exit(f"expected {1 + len(PRODUCTS)} places to fix in the people model, found {changes}")
    return b"".join(result)


source, target = map(pathlib.Path, sys.argv[1:])
model = memoryview(source.read_bytes())
target.write_bytes(
    b"".join(block(field, fixed_graph(content)) if field == GRAPH else bytes(whole) for field, content, whole in fields(model))
)
