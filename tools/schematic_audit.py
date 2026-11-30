"""Trích các net nối với chân linh kiện từ schematic KiCad một trang, không sửa file gốc."""
import argparse
import hashlib
import json
import math
import pathlib
import re


def children(node, key):
    return [v for v in node if isinstance(v, list) and v and v[0] == key]


def parse(text):
    stack = []
    root = None
    for token in re.findall(r'"(?:\\.|[^"\\])*"|[^\s()]+|[()]', text):
        if token == '(':
            node = []
            if stack:
                stack[-1].append(node)
            else:
                root = node
            stack.append(node)
        elif token == ')':
            stack.pop()
        else:
            stack[-1].append(token[1:-1] if token.startswith('"') else token)
    return root


def extract(path):
    raw = path.read_bytes()
    root = parse(raw.decode('utf-8'))
    libs = {v[1]: v for v in children(children(root, 'lib_symbols')[0], 'symbol')}
    wires = []
    points = set()
    labels = {}
    def point(values):
        return tuple(round(float(v), 5) for v in values[:2])
    for wire in children(root, 'wire'):
        a, b = [point(v[1:]) for v in children(children(wire, 'pts')[0], 'xy')]
        wires.append((a, b))
        points.update((a, b))
    for kind in ('label', 'global_label', 'hierarchical_label'):
        for label in children(root, kind):
            p = point(children(label, 'at')[0][1:])
            labels[p] = label[1]
            points.add(p)
    pins = []
    for inst in children(root, 'symbol'):
        props = {v[1]: v[2] for v in children(inst, 'property')}
        at = children(inst, 'at')[0]
        x, y, angle = map(float, at[1:4])
        mirror = children(inst, 'mirror')
        lib = libs[children(inst, 'lib_id')[0][1]]
        for unit in children(lib, 'symbol'):
            for pin in children(unit, 'pin'):
                px, py = map(float, children(pin, 'at')[0][1:3])
                if mirror:
                    if mirror[0][1] == 'x': py = -py
                    else: px = -px
                r = math.radians(angle)
                p = (round(x + px*math.cos(r) - py*math.sin(r), 5),
                     round(y - px*math.sin(r) - py*math.cos(r), 5))
                points.add(p)
                pins.append(dict(ref=props['Reference'], value=props['Value'],
                                 pin=children(pin, 'number')[0][1],
                                 name=children(pin, 'name')[0][1], xy=p))
    parent = {p: p for p in points}
    def find(p):
        while parent[p] != p:
            parent[p] = parent[parent[p]]
            p = parent[p]
        return p
    def union(a, b): parent[find(a)] = find(b)
    # Nối các đầu dây / chân / nhãn nằm trên cùng một đoạn dây. Chỗ hai dây cắt nhau
    # mà không có junction thì không tạo điểm nối mới. File này chỉ có dây ngang/dọc.
    for a, b in wires:
        for p in points:
            if (a[0] == b[0] == p[0] and min(a[1], b[1]) <= p[1] <= max(a[1], b[1])) or (
                a[1] == b[1] == p[1] and min(a[0], b[0]) <= p[0] <= max(a[0], b[0])):
                union(a, p)
    named = {}
    for p, name in labels.items():
        if name in named: union(p, named[name])
        else: named[name] = p
    nets = {}
    for p, name in labels.items(): nets.setdefault(find(p), set()).add(name)
    for pin in pins:
        pin['nets'] = sorted(nets.get(find(pin['xy']), []))
    expected = {'PA0':'MQ2_ADC', 'PA2':'MCU_TX_ESP_RX', 'PA3':'ESP_TX_MCU_RX',
                'PB6':'I2C1_SCL', 'PB7':'I2C1_SDA', 'PB10':'I2C2_SCL',
                'PB11':'I2C2_SDA', 'PA8':'DHT_DATA_PA8',
                'PB12':'LED_OUT_EN_PB12', 'PB13':'LED_IN_EN_PB13'}
    actual = {p['name']: p['nets'] for p in pins if p['ref'] in ('J2', 'J3')}
    for pin, net in expected.items():
        if actual.get(pin) != [net]:
            raise ValueError(f'Pin mismatch {pin}: {actual.get(pin)}; expected {net}')
    return dict(source=str(path), sha256=hashlib.sha256(raw).hexdigest(),
                expected_mcu_mapping=expected, mapping_verified=True, pins=pins,
                note='Connectivity extraction only; not KiCad ERC or physical assembly verification.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('schematic', type=pathlib.Path)
    parser.add_argument('--output', type=pathlib.Path)
    args = parser.parse_args()
    result = json.dumps(extract(args.schematic), indent=2)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(result+'\n', encoding='utf-8')
    else:
        print(result)
