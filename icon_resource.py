"""Embed the SheetFit icon as standard Windows PE resources."""
import struct
import sys
from pathlib import Path


def align(value, boundary):
    return (value + boundary - 1) // boundary * boundary


def icon_resources(ico, rva):
    count, = struct.unpack_from("<H", ico, 4)
    group = bytearray(ico[:6])
    icons = {}
    for index in range(count):
        offset = 6 + index * 16
        size, start = struct.unpack_from("<II", ico, offset + 8)
        icon_id = index + 1
        icons[icon_id] = {1033: ico[start:start + size]}
        group += ico[offset:offset + 12] + struct.pack("<H", icon_id)

    data = bytearray()

    def add_directory(entries):
        offset = len(data)
        data.extend(struct.pack("<IIHHHH", 0, 0, 0, 0, 0, len(entries)))
        table = len(data)
        data.extend(bytes(8 * len(entries)))
        for index, (resource_id, value) in enumerate(entries.items()):
            if isinstance(value, dict):
                target = add_directory(value) | 0x80000000
            else:
                target = len(data)
                data.extend(struct.pack("<IIII", rva + target + 16, len(value), 0, 0))
                data.extend(value)
                data.extend(bytes(align(len(data), 4) - len(data)))
            struct.pack_into("<II", data, table + index * 8, resource_id, target)
        return offset

    add_directory({3: icons, 14: {101: {1033: group}}})
    return data


def attach_icon(image, ico):
    image = bytearray(image)
    pe, = struct.unpack_from("<I", image, 60)
    count, = struct.unpack_from("<H", image, pe + 6)
    optional_size, = struct.unpack_from("<H", image, pe + 20)
    optional = pe + 24
    section_alignment, file_alignment = struct.unpack_from("<II", image, optional + 32)
    image_size, headers_size = struct.unpack_from("<II", image, optional + 56)
    section = optional + optional_size + count * 40
    directory = optional + 112 + 2 * 8
    if (section + 40 > headers_size or any(image[section:section + 40])
            or any(image[directory:directory + 8])):
        raise ValueError("PE image needs an empty section header and resource directory")

    rva = align(image_size, section_alignment)
    resources = icon_resources(ico, rva)
    raw = align(len(image), file_alignment)
    raw_size = align(len(resources), file_alignment)
    image.extend(bytes(raw - len(image)))
    image.extend(resources)
    image.extend(bytes(raw_size - len(resources)))
    struct.pack_into("<8sIIIIIIHHI", image, section, b".rsrc", len(resources),
                     rva, raw_size, raw, 0, 0, 0, 0, 0x40000040)
    struct.pack_into("<H", image, pe + 6, count + 1)
    initialized_size, = struct.unpack_from("<I", image, optional + 8)
    struct.pack_into("<I", image, optional + 8, initialized_size + raw_size)
    struct.pack_into("<I", image, optional + 56, align(rva + len(resources), section_alignment))
    struct.pack_into("<I", image, optional + 64, 0)
    struct.pack_into("<II", image, directory, rva, len(resources))
    return image


if __name__ == "__main__":
    source, icon, target = map(Path, sys.argv[1:])
    target.write_bytes(attach_icon(source.read_bytes(), icon.read_bytes()))
