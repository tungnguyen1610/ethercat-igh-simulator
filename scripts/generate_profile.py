#!/usr/bin/env python3
"""Generate the selected drive wire layout from ESI; never edit generated C."""
import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path


def number(value):
    value = value.strip()
    return int(value[2:], 16) if value.lower().startswith('#x') else int(value, 0)


def generate(source):
    root = ET.parse(source).getroot()
    dev = root.find('.//Devices/Device')
    typ = dev.find('Type')
    lines = ['/* Generated from example drive ESI: Rx 0x1605, Tx 0x1a06. */',
             '#include "ecsim/profile.h"']
    for key, value in [('vendor', root.findtext('Vendor/Id')),
                       ('product', typ.get('ProductCode')),
                       ('revision', typ.get('RevisionNo'))]:
        lines.append(f'const uint32_t ec_{key} = 0x{number(value):08x}u;')
    types = {'SINT': 2, 'INT': 3, 'DINT': 4, 'USINT': 5, 'UINT': 6, 'UDINT': 7}
    sizes = []
    for direction, tag, index in [('rx', 'RxPdo', 0x1605), ('tx', 'TxPdo', 0x1a06)]:
        pdo = next(p for p in dev.findall(tag) if number(p.findtext('Index')) == index)
        entries = pdo.findall('Entry')
        assert len(entries) <= 16
        lines.append(f'const uint16_t ec_{direction}_index = 0x{index:04x};')
        lines.append(f'const size_t ec_{direction}_count = {len(entries)};')
        lines.append(f'const struct ec_pdo_entry ec_{direction}_entries[] = {{')
        bits = 0
        for e in entries:
            i, sub, width = (number(e.findtext('Index')), number(e.findtext('SubIndex', '0')),
                             number(e.findtext('BitLen')))
            assert width in (8, 16, 32), 'Unsupported PDO entry width'
            bits += width
            lines.append(f'    {{0x{i:04x}, {sub}, {width}, {types[e.findtext("DataType", "USINT")]}, '
                         + json.dumps(e.findtext('Name', 'Padding')) + '},')
        lines.append('};')
        assert bits % 8 == 0
        sizes.append(bits // 8)
    sms = dev.findall('Sm')
    assert len(sms) == 4
    lines.append('const struct ec_sm_profile ec_sms[4] = {')
    for i, sm in enumerate(sms):
        size = number(sm.get('DefaultSize')) if i < 2 else sizes[i - 2]
        lines.append(f'    {{0x{number(sm.get("StartAddress")):04x}, {size}, '
                     f'0x{number(sm.get("ControlByte")):02x}}},')
    lines.append('};')
    return '\n'.join(lines) + '\n'


def junction_identity(source):
    root = ET.parse(source).getroot()
    typ = root.find('.//Devices/Device/Type')
    return [('junction_vendor', root.findtext('Vendor/Id')),
            ('junction_product', typ.get('ProductCode')),
            ('junction_revision', typ.get('RevisionNo'))]


if __name__ == '__main__':
    output = generate(sys.argv[1])
    if len(sys.argv) > 3:
        output += ''.join(
            f'const uint32_t ec_{key} = 0x{number(value):08x}u;\n'
            for key, value in junction_identity(sys.argv[3]))
    Path(sys.argv[2]).write_text(output)
