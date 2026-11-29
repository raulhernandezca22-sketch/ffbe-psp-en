"""Lector mínimo de archivos CPK de CRI (los paquetes donde FFBE guarda sus gráficos).

Solo Python estándar. Soporta tablas @UTF cifradas o no, índice TOC con nombres
y archivos comprimidos con CRILAYLA.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path


def _decrypt_utf(data: bytes) -> bytes:
    out = bytearray(data)
    m, t = 0x655F, 0x4115
    for i in range(len(out)):
        out[i] ^= m & 0xFF
        m = (m * t) & 0xFFFF
    return bytes(out)


def read_utf(packet: bytes) -> list[dict]:
    """Decodifica una tabla @UTF y devuelve sus filas como diccionarios."""
    if packet[:4] != b'@UTF':
        packet = _decrypt_utf(packet)
        if packet[:4] != b'@UTF':
            raise ValueError('tabla @UTF no reconocida')
    _, rows_off, strings_off, data_off, _, n_cols, row_len, n_rows = struct.unpack_from('>HHIIIHHI', packet, 8)
    base = 8
    strings = packet[base + strings_off: base + data_off]

    def string(offset: int) -> str:
        end = strings.find(b'\0', offset)
        return strings[offset:end].decode('utf-8', 'replace')

    readers = {0: ('>B', 1), 1: ('>b', 1), 2: ('>H', 2), 3: ('>h', 2), 4: ('>I', 4), 5: ('>i', 4),
               6: ('>Q', 8), 7: ('>q', 8), 8: ('>f', 4), 9: ('>d', 8)}

    def value(kind: int, pos: int):
        if kind in readers:
            fmt, size = readers[kind]
            return struct.unpack_from(fmt, packet, pos)[0], size
        if kind == 0xA:
            return string(struct.unpack_from('>I', packet, pos)[0]), 4
        if kind == 0xB:
            off, size = struct.unpack_from('>II', packet, pos)
            start = base + data_off + off
            return packet[start:start + size], 8
        raise ValueError(f'tipo de columna desconocido {kind:#x}')

    columns = []
    pos = base + 24
    for _ in range(n_cols):
        flags = packet[pos]
        name = string(struct.unpack_from('>I', packet, pos + 1)[0])
        pos += 5
        storage, kind = flags & 0xF0, flags & 0x0F
        constant = None
        if storage in (0x30, 0x70):
            constant, size = value(kind, pos)
            pos += size
        columns.append((name, storage, kind, constant))

    rows = []
    for r in range(n_rows):
        pos = base + rows_off + r * row_len
        row = {}
        for name, storage, kind, constant in columns:
            if storage == 0x50:
                row[name], size = value(kind, pos)
                pos += size
            elif storage in (0x30, 0x70):
                row[name] = constant
            else:
                row[name] = None
        rows.append(row)
    return rows


def crilayla(data: bytes) -> bytes:
    """Descompresor CRILAYLA (formato de compresión de CRI)."""
    if data[:8] != b'CRILAYLA':
        return data
    size, header_off = struct.unpack_from('<II', data, 8)
    result = bytearray(size + 0x100)
    result[:0x100] = data[header_off + 0x10: header_off + 0x110]
    state = {'pos': len(data) - 0x100 - 1, 'pool': 0, 'left': 0}

    def bits(count: int) -> int:
        out = 0
        produced = 0
        while produced < count:
            if state['left'] == 0:
                state['pool'] = data[state['pos']]
                state['left'] = 8
                state['pos'] -= 1
            take = min(state['left'], count - produced)
            out = (out << take) | ((state['pool'] >> (state['left'] - take)) & ((1 << take) - 1))
            state['left'] -= take
            produced += take
        return out

    output_end = 0x100 + size - 1
    written = 0
    levels = (2, 3, 5, 8)
    while written < size:
        if bits(1):
            ref = output_end - written + bits(13) + 3
            length = 3
            for i, width in enumerate(levels):
                part = bits(width)
                length += part
                if part != (1 << width) - 1:
                    break
            else:
                while True:
                    part = bits(8)
                    length += part
                    if part != 255:
                        break
            for _ in range(length):
                result[output_end - written] = result[ref]
                ref -= 1
                written += 1
        else:
            result[output_end - written] = bits(8)
            written += 1
    return bytes(result)


@dataclass
class CpkEntry:
    path: str
    offset: int
    size: int
    extract_size: int


class Cpk:
    def __init__(self, path: Path):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        if self.data[:4] != b'CPK ':
            raise ValueError(f'{path} no es un CPK')
        header = read_utf(self._packet(0))[0]
        self.entries: list[CpkEntry] = []
        toc = header.get('TocOffset') or 0
        if not toc:
            raise ValueError(f'{path} no tiene índice TOC con nombres')
        content = header.get('ContentOffset') or 0
        base = min(toc, 0x800)
        if content and content < base:
            base = content
        for row in read_utf(self._packet(toc)):
            name = '/'.join(x for x in (row.get('DirName') or '', row.get('FileName') or '') if x)
            self.entries.append(CpkEntry(name, row['FileOffset'] + base, row['FileSize'],
                                         row.get('ExtractSize') or row['FileSize']))

    def _packet(self, offset: int) -> bytes:
        size = struct.unpack_from('<Q', self.data, offset + 8)[0]
        return self.data[offset + 16: offset + 16 + size]

    def read(self, entry: CpkEntry) -> bytes:
        raw = self.data[entry.offset: entry.offset + entry.size]
        if entry.extract_size > entry.size or raw[:8] == b'CRILAYLA':
            raw = crilayla(raw)
        return raw
