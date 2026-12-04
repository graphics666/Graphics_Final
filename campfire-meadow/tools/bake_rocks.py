"""Pack the Poly Haven Rock Moss Set 01 glTF into the meadow's mesh and material files."""

import argparse
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image


def bake(source: Path, output: Path) -> None:
    model = json.loads(source.read_text(encoding="utf-8"))
    buffers = [(source.parent / entry["uri"]).read_bytes() for entry in model["buffers"]]

    def accessor(index: int) -> np.ndarray:
        elem = model["accessors"][index]
        view = model["bufferViews"][elem["bufferView"]]
        formats = {5123: "<u2", 5125: "<u4", 5126: "<f4"}
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[elem["type"]]
        dtype = np.dtype(formats[elem["componentType"]])
        return np.ndarray((elem["count"], width), dtype=dtype,
                          buffer=buffers[view["buffer"]],
                          offset=view.get("byteOffset", 0) + elem.get("byteOffset", 0),
                          strides=(view.get("byteStride", width * dtype.itemsize), dtype.itemsize))

    output.mkdir(parents=True, exist_ok=True)
    with (output / "moss-rocks.mesh").open("wb") as file:
        file.write(struct.pack("<I", len(model["meshes"])))
        for mesh in model["meshes"]:
            primitive, = mesh["primitives"]
            attrs = primitive["attributes"]
            positions = accessor(attrs["POSITION"]).copy()
            lower, upper = positions.min(axis=0), positions.max(axis=0)
            positions -= ((lower[0] + upper[0]) * .5, lower[1], (lower[2] + upper[2]) * .5)
            positions /= max(upper[0] - lower[0], upper[2] - lower[2])
            indices = accessor(primitive["indices"]).ravel()
            vertices = np.column_stack((positions, accessor(attrs["NORMAL"]), accessor(attrs["TEXCOORD_0"])))
            expanded = vertices[indices].astype("<f4")
            file.write(struct.pack("<I", len(expanded)))
            file.write(expanded.tobytes())

    material, = model["materials"]
    diffuse = material["pbrMetallicRoughness"]["baseColorTexture"]["index"]
    normal = material["normalTexture"]["index"]
    roughness = next(i for i, entry in enumerate(model["images"]) if "rough" in entry["name"])
    images = [model["textures"][index]["source"] for index in (diffuse, normal)] + [roughness]
    with (output / "moss-rocks.ppm").open("wb") as file:
        file.write(b"P6\n1024 3072\n255\n")
        for index in images:
            path = source.parent / model["images"][index]["uri"]
            image = Image.open(path).convert("RGB")
            if image.size != (1024, 1024):
                raise ValueError(f"Expected a 1K texture, got {image.size} for {path}")
            file.write(image.tobytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    bake(args.source, args.output)
