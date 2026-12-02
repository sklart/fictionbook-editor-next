"""Prepare the supplied character for the winter scene's offline AWM pipeline."""

import argparse
import hashlib
import io
import json
import math
import struct
import zlib
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter


SOURCE_SHA256 = "b2618af5cdff66ef8f9b574af6150801f6dcdebd91a303caaa210b5486e7c91a"
OBJECT_FLAGS = {"Robes": 0, "Gift sack": 512, "Frost staff": 1024}
MAX_AWM_SIZE = 8 * 1024 * 1024
Y_FLOOR = -0.0027753710746765137


class Model:
    def __init__(self, path):
        blob = path.read_bytes()
        if hashlib.sha256(blob).hexdigest() != SOURCE_SHA256:
            raise ValueError("Unexpected source hash")
        magic, version, total, json_size, json_type = struct.unpack_from("<4sIII4s", blob)
        if (magic, version, total, json_type) != (b"glTF", 2, len(blob), b"JSON"):
            raise ValueError("Invalid GLB header")
        cursor = 20 + json_size
        bin_size, bin_type = struct.unpack_from("<I4s", blob, cursor)
        if bin_type != b"BIN\0" or cursor + 8 + bin_size != len(blob):
            raise ValueError("Invalid GLB data")
        self.gltf = json.loads(blob[20:cursor])
        self.binary = memoryview(blob)[cursor + 8:]

    def view(self, index):
        entry = self.gltf["bufferViews"][index]
        start = entry.get("byteOffset", 0)
        return self.binary[start:start + entry["byteLength"]]

    def read(self, index, dimension):
        entry = self.gltf["accessors"][index]
        code = {5123: "H", 5125: "I", 5126: "f"}[entry["componentType"]]
        layout = struct.Struct("<" + code * dimension)
        view = entry["bufferView"]
        offset = entry.get("byteOffset", 0)
        stride = self.gltf["bufferViews"][view].get("byteStride", layout.size)
        data = self.view(view)
        return [layout.unpack_from(data, offset + i * stride) for i in range(entry["count"])]

    def image(self, texture_info):
        texture = self.gltf["textures"][texture_info["index"]]
        image = self.gltf["images"][texture["source"]]
        with Image.open(io.BytesIO(self.view(image["bufferView"]))) as decoded:
            return decoded.convert("RGB")


def srgb(linear):
    return 12.92 * linear if linear <= 0.0031308 else 1.055 * linear ** (1 / 2.4) - 0.055


def linearize(encoded):
    return encoded / 12.92 if encoded <= 0.04045 else ((encoded + 0.055) / 1.055) ** 2.4


def boot_leather_mask(model, albedo):
    body = next(node for node in model.gltf["nodes"] if node["extras"]["Part"] == "Robes")
    primitive = model.gltf["meshes"][body["mesh"]]["primitives"][0]
    attributes = primitive["attributes"]
    positions = model.read(attributes["POSITION"], 3)
    uv = model.read(attributes["TEXCOORD_0"], 2)
    indices = [entry[0] for entry in model.read(primitive["indices"], 1)]
    width, height = albedo.size
    coverage = Image.new("L", albedo.size)
    draw = ImageDraw.Draw(coverage)
    for i in range(0, len(indices), 3):
        face = indices[i:i + 3]
        if max(positions[index][1] for index in face) <= 0.34:
            draw.polygon([(uv[index][0] * width, uv[index][1] * height) for index in face], fill=255)
    coverage = coverage.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(2))
    red, green, _ = albedo.split()
    dark = albedo.convert("L").point(lambda v: min(255, max(0, (90 - v) * 6)))
    muted = ImageChops.subtract(red, green).point(lambda v: min(255, max(0, (32 - v) * 16)))
    return ImageChops.multiply(ImageChops.multiply(coverage, dark), muted)


def enhance_boots(atlas, normal):
    # Lift the dark leather and use the original normal map to bring out creases and seams.
    slant_u = normal.getchannel("R").point(lambda v: round(128 + (v - 128) * 0.26))
    slant_v = normal.getchannel("G").point(lambda v: round(128 - (v - 128) * 0.31))
    relief = ImageChops.add(slant_u, slant_v, offset=-128)
    lifted = atlas.filter(ImageFilter.UnsharpMask(radius=1.6, percent=125, threshold=2))
    channels = [ImageChops.add(channel.point(lambda v: min(255, round(v * 1.22 + 7))),
                              relief, offset=-128) for channel in lifted.split()]
    return Image.merge("RGB", channels)


def enhance_surface_details(atlas, normal):
    # Keep only local normal-map relief so broad lighting still comes from OpenGL.
    slope = ImageChops.add(normal.getchannel("R"), ImageChops.invert(normal.getchannel("G")),
                          scale=2)
    detail = ImageChops.subtract(slope, slope.filter(ImageFilter.GaussianBlur(7)), offset=128)
    detail = detail.point(lambda v: 128 + max(-20, min(20, round((v - 128) * 0.95))))
    sharpened = atlas.filter(ImageFilter.UnsharpMask(radius=2, percent=140, threshold=3))
    return Image.merge("RGB", [ImageChops.add(channel, detail, offset=-128)
                              for channel in sharpened.split()])


def make_atlas(model):
    material = model.gltf["materials"][0]
    pbr = material["pbrMetallicRoughness"]
    albedo = model.image(pbr["baseColorTexture"])
    normal = model.image(material["normalTexture"])
    orm = model.image(material["occlusionTexture"])
    if albedo.size != (2048, 2048) or normal.size != albedo.size or orm.size != albedo.size:
        raise ValueError("Unexpected atlas sizes")
    # Keep the sRGB albedo and apply restrained lighting in linear colour space.
    # Only use the blue normal component to avoid baking a directional seam into the atlas.
    occlusion, roughness, metallic = orm.split()
    relief = normal.getchannel("B")
    modulation = ImageChops.multiply(
        occlusion.point(lambda v: round(219 + v * 36 / 255)),
        relief.point(lambda v: round(232 + v * 23 / 255)),
    )
    finish = ImageChops.multiply(roughness.point(lambda v: 255 - v),
                                 metallic.point(lambda v: round(v * 0.10)))
    modulation = ImageChops.add(modulation, finish)
    table = [bytes(round(srgb(linearize(value / 255) * shade / 255) * 255)
                   for shade in range(256)) for value in range(256)]
    shading = modulation.tobytes()
    encoded = [Image.frombytes("L", albedo.size, bytes(table[value][shade]
               for value, shade in zip(channel.tobytes(), shading))) for channel in albedo.split()]
    atlas = Image.merge("RGB", encoded)
    detailed = Image.composite(enhance_boots(atlas, normal), enhance_surface_details(atlas, normal),
                               boot_leather_mask(model, albedo))
    # Quantize by at most two sRGB levels to retain the 2K atlas within AWM.
    encoded = [channel.point(lambda value: min(255, ((value + 2) // 4) * 4))
               for channel in detailed.split()]
    image = Image.merge("RGB", encoded)
    png = io.BytesIO()
    image.save(png, format="PNG", optimize=True)
    return png.getvalue()


def mesh_part(model, node, primitive):
    if primitive.get("mode", 4) != 4 or any(k in node for k in ("matrix", "rotation", "scale")):
        raise ValueError("Unexpected primitive or transform in the supplied model")
    attributes = primitive["attributes"]
    positions = model.read(attributes["POSITION"], 3)
    normals = model.read(attributes["NORMAL"], 3)
    uv = model.read(attributes["TEXCOORD_0"], 2) if "TEXCOORD_0" in attributes else [(0, 0)] * len(positions)
    indices = [entry[0] for entry in model.read(primitive["indices"], 1)]
    if not (3 <= len(positions) <= 65535 and len(positions) == len(normals) == len(uv)
            and 3 <= len(indices) <= 300000 and len(indices) % 3 == 0 and max(indices) < len(positions)):
        raise ValueError("Mesh exceeds AWM limits or has invalid indices")
    material = model.gltf["materials"][primitive["material"]]
    pbr = material["pbrMetallicRoughness"]
    r, g, b, a = pbr.get("baseColorFactor", [1, 1, 1, 1])
    rgba = [round(srgb(channel) * 255) for channel in (r, g, b)] + [round(a * 255)]
    textured = "baseColorTexture" in pbr
    flags = OBJECT_FLAGS[node["extras"]["Part"]] | (2 if material.get("doubleSided") else 0)
    clearcoat = material.get("extensions", {}).get("KHR_materials_clearcoat", {}).get("clearcoatFactor", 0)
    if clearcoat:
        flags |= 2 << 7
    elif pbr.get("metallicFactor", 0) > 0.4:
        flags |= (1 if pbr.get("roughnessFactor", 1) < 0.4 else 3) << 7
    tx, ty, tz = node.get("translation", [0, 0, 0])
    vertices = bytearray()
    for (x, y, z), normal, texcoord in zip(positions, normals, uv):
        length = math.hypot(*normal)
        vertices += struct.pack("<8f4B", x + tx, y + ty - Y_FLOOR, z + tz,
                                *(value / length for value in normal), *texcoord, *rgba)
    header = struct.pack("<IIIIf", len(positions), len(indices), int(textured), flags, 0.5)
    return header + vertices + struct.pack(f"<{len(indices)}H", *indices), len(indices) // 3


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("glb", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    model = Model(args.glb)
    atlas = make_atlas(model)
    parts = []
    counts = {}
    for node in model.gltf["nodes"]:
        part_name = node["extras"]["Part"]
        for primitive in model.gltf["meshes"][node["mesh"]]["primitives"]:
            part, triangles = mesh_part(model, node, primitive)
            parts.append(part)
            counts[part_name] = counts.get(part_name, 0) + triangles
    if counts != {"Robes": 44973, "Gift sack": 5296, "Frost staff": 5776}:
        raise ValueError("Unexpected object triangle counts")
    if len(parts) > 32 or len(atlas) > 4 * 1024 * 1024:
        raise ValueError(f"Resource exceeds AWM limits: {len(parts)} parts, {len(atlas)} texture bytes")
    raw = struct.pack("<4sIII", b"AWM1", 1, len(parts), len(atlas)) + atlas + b"".join(parts)
    packaged = struct.pack("<4sI", b"AWZ1", len(raw)) + zlib.compress(raw, 9)
    if max(len(raw), len(packaged)) > MAX_AWM_SIZE:
        raise ValueError("Resource exceeds AWM size limit")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(packaged)
    print(f"{sum(counts.values())} triangles, {len(parts)} parts, "
          f"{len(atlas)} texture bytes, {len(raw)} unpacked bytes, {len(packaged)} resource bytes")


if __name__ == "__main__":
    main()
