"""Pack two Poly Haven Fir Sapling variants from the 1K glTF download."""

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
        dtype = np.dtype({5123: "<u2", 5125: "<u4", 5126: "<f4"}[elem["componentType"]])
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[elem["type"]]
        return np.ndarray((elem["count"], width), dtype=dtype, buffer=buffers[view["buffer"]],
                          offset=view.get("byteOffset", 0) + elem.get("byteOffset", 0),
                          strides=(view.get("byteStride", width * dtype.itemsize), dtype.itemsize))

    output.mkdir(parents=True, exist_ok=True)
    with (output / "fir-saplings.mesh").open("wb") as file:
        file.write(struct.pack("<4sI", b"FIR1", 2))
        for node_name in ("fir_sapling_b", "fir_sapling_c"):
            node = next(node for node in model["nodes"] if node["name"] == node_name)
            parts = sorted(model["meshes"][node["mesh"]]["primitives"], key=lambda part: part["material"])
            positions = [accessor(part["attributes"]["POSITION"]) for part in parts]
            ground = min(position[:, 1].min() for position in positions)
            height = max(position[:, 1].max() for position in positions) - ground
            for part, position in zip(parts, positions):
                attrs = part["attributes"]
                coords = (position - (0, ground, 0)) / height
                vertices = np.column_stack((coords, accessor(attrs["NORMAL"]), accessor(attrs["TEXCOORD_0"])))
                indices = accessor(part["indices"]).ravel().astype("<u4")
                file.write(struct.pack("<II", len(vertices), len(indices)))
                file.write(vertices.astype("<f4").tobytes())
                file.write(indices.tobytes())

    # Match the meadow branch atlas dimensions. glTF v=0 corresponds to the first row.
    width, height = 192, 224
    atlas = Image.new("RGBA", (width, height * 2))
    for layer, material in enumerate(model["materials"]):
        base = material["pbrMetallicRoughness"]["baseColorTexture"]["index"]
        path = source.parent / model["images"][model["textures"][base]["source"]]["uri"]
        with Image.open(path) as image:
            atlas.paste(image.convert("RGB").resize((width, height), Image.Resampling.LANCZOS), (0, layer * height))
    atlas.save(output / "fir-saplings.tga", orientation=1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    bake(args.source, args.output)
