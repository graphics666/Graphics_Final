"""Pack the Poly Haven Rock Moss Set 01 glTF into the meadow's mesh and material files."""

import argparse
import json
from pathlib import Path
import struct

import cv2
import numpy as np


def bake_materials(paths: list[Path], output: Path) -> None:
    layers = []
    for path in paths:
        image = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
        if image is None:
            raise ValueError(f"Cannot read {path}")
        if image.dtype == np.uint16:
            image = np.rint(image / 257.0).astype(np.uint8)
        if image.ndim == 2:
            image = np.repeat(image[..., None], 3, axis=2)
        else:
            image = image[..., 2::-1]
        layers.append(image)

    width = layers[0].shape[1]
    if (width % 4 or width * len(layers) > 8192 or
            any(layer.shape != (width, width, 3) for layer in layers)):
        raise ValueError("Rock textures must be square and share the same resolution")

    # Extend the UV islands so filtered samples don't pull black from the atlas gutters.
    occupied = np.max(layers[0], axis=2) > 5
    if not occupied.any():
        raise ValueError("Rock albedo has no valid atlas pixels")
    distance, labels = cv2.distanceTransformWithLabels(
        (~occupied).astype(np.uint8), cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL
    )
    gutter = (~occupied) & (distance < width / 64)
    sources = np.empty(int(labels.max()) + 1, dtype=np.intp)
    sources[labels[occupied]] = np.flatnonzero(occupied)
    indices = sources[labels[gutter]]
    output.mkdir(parents=True, exist_ok=True)
    with (output / "moss-rocks.ppm").open("wb") as file:
        file.write(f"P6\n{width} {width * len(layers)}\n255\n".encode("ascii"))
        for layer in layers:
            padded = layer.copy()
            padded[gutter] = layer.reshape(-1, 3)[indices]
            file.write(padded.tobytes())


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
    bake_materials([source.parent / model["images"][index]["uri"] for index in images], output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?", help="Rock Moss Set 01 glTF")
    parser.add_argument("output", type=Path)
    parser.add_argument("--maps", type=Path, nargs=4, metavar=("DIFFUSE", "NORMAL_GL", "ROUGHNESS", "AO"),
                        help="Rebake just the atlas from the original texture maps")
    args = parser.parse_args()
    if args.maps and not args.source:
        bake_materials(args.maps, args.output)
    elif args.source and not args.maps:
        bake(args.source, args.output)
    else:
        parser.error("Supply either the source glTF or the four --maps textures")
