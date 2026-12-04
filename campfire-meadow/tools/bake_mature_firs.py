"""Bake the Poly Haven Fir Tree 01 1K glTF into three real-time mature firs."""

import argparse
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import connected_components


FOLIAGE = 2
MATERIALS = 6
TEXTURE_SIZE = 512


def needle_sprays(centers: np.ndarray, random: np.random.Generator, spacing: float) -> tuple:
    """Preserve the source foliage distribution with small crossed photographic sprays."""
    _, cell = np.unique(np.floor(centers / spacing).astype(np.int32), return_inverse=True, axis=0)
    counts = np.bincount(cell)
    occupied = counts >= 5
    clusters = np.column_stack([np.bincount(cell, weights=axis) / counts for axis in centers.T])[occupied]
    counts = counts[occupied]
    width = np.clip(.5 * np.sqrt(counts * .00048 / (3 * .23)), .034, .25)
    turns = np.arctan2(clusters[:, 2], clusters[:, 0]) + random.uniform(-.85, .85, len(clusters))
    crops = np.array([(190, 34, 442, 327), (612, 128, 925, 396), (348, 398, 666, 759),
                      (637, 398, 929, 770), (458, 229, 652, 394)], dtype=np.float32) / 1024

    parts, triangles = [], []
    for layer in range(3):
        size = random.uniform(.88, 1.22, len(clusters)) * width
        angle = turns + layer * (np.pi / 3) + random.uniform(-.18, .18, len(clusters))
        right = np.column_stack((np.cos(angle), np.zeros(len(angle)), np.sin(angle)))
        side = np.column_stack((-right[:, 2], np.zeros(len(angle)), right[:, 0]))
        tilt = (1.21, -.43, .36)[layer] + random.uniform(-.24, .24, len(clusters))
        up = side * np.sin(tilt)[:, None] + np.array((0, 1, 0)) * np.cos(tilt)[:, None]
        normal = np.cross(right, up)
        origin = clusters + normal * (size * random.uniform(-.28, .28, len(clusters)))[:, None]
        right *= (size * (1.20 if layer == 0 else 1.0))[:, None]
        up *= (size * random.uniform(.71, 1.06, len(clusters)))[:, None]
        u0, v0, u1, v1 = crops[random.integers(0, len(crops), len(clusters))].T
        part = np.stack((np.column_stack((origin - right + up, normal, u0, v0)),
                         np.column_stack((origin + right + up, normal, u1, v0)),
                         np.column_stack((origin - right - up, normal, u0, v1)),
                         np.column_stack((origin + right - up, normal, u1, v1))), axis=1).reshape(-1, 8)
        index = (layer * len(part) + 4 * np.arange(len(clusters)))[:, None, None]
        faces = index + np.array(((0, 2, 1), (1, 2, 3)))
        parts.append(part)
        triangles.append(faces.reshape(-1, 3))
    return np.concatenate(parts).astype(np.float32), np.concatenate(triangles)


def thin_needles(vertices: np.ndarray, triangles: np.ndarray, budget: int, variant: int) -> tuple:
    """Retain whole 3D needles and recover subpixel crown coverage with local sprays."""
    if len(triangles) <= budget:
        return vertices, triangles

    edge_start = np.concatenate((triangles[:, 0], triangles[:, 1]))
    edge_end = np.concatenate((triangles[:, 1], triangles[:, 2]))
    graph = csr_matrix((np.ones(len(edge_start), dtype=np.uint8), (edge_start, edge_end)),
                       shape=(len(vertices), len(vertices)))
    _, group = connected_components(graph, directed=False)
    del graph, edge_start, edge_end
    face_group = group[triangles[:, 0]]
    group_sizes = np.bincount(face_group, minlength=int(group.max()) + 1)
    random = np.random.default_rng(32241 + variant)
    vertex_counts = np.bincount(group)
    needle_groups = group_sizes == 4
    centers = np.column_stack([np.bincount(group, weights=axis) / vertex_counts for axis in vertices[:, :3].T])
    sprays, spray_faces = needle_sprays(centers[needle_groups], random, (.30, .29, .25)[variant])
    present = np.flatnonzero(group_sizes)
    order = random.permutation(present)
    selected = order[np.cumsum(group_sizes[order]) <= budget]
    if not len(selected):
        raise ValueError("The needle geometry no longer consists of small individual meshes")
    keep = np.zeros(len(group_sizes), dtype=bool)
    keep[selected] = True
    reduced = triangles[keep[face_group]]
    kept, elements = np.unique(reduced, return_inverse=True)
    vertices = vertices[kept].copy()

    _, needles = np.unique(group[kept], return_inverse=True)
    counts = np.bincount(needles)
    centers = np.column_stack([np.bincount(needles, weights=axis) / counts for axis in vertices[:, :3].T])
    factor = min(1.46, (len(triangles) / len(reduced)) ** .15)
    vertices[:, :3] = centers[needles] + (vertices[:, :3] - centers[needles]) * factor
    return np.concatenate((vertices, sprays)), np.concatenate((elements.reshape(-1, 3), spray_faces + len(vertices)))


def cylindrical_bark(positions: np.ndarray, normal: np.ndarray, triangles: np.ndarray) -> tuple:
    u = np.arctan2(positions[:, 2], positions[:, 0]) / (2 * np.pi) + .5
    vertices = np.column_stack((positions, normal, u, positions[:, 1] * .31))
    corners = u[triangles]
    seam = (np.ptp(corners, axis=1) > .5)[:, None] & (corners < .5)
    duplicates, replacement = np.unique(triangles[seam], return_inverse=True)
    triangles[seam] = len(vertices) + replacement
    wrapped = vertices[duplicates].copy()
    wrapped[:, 6] += 1
    return np.concatenate((vertices, wrapped)), triangles


def bake(source: Path, output: Path) -> None:
    model = json.loads(source.read_text(encoding="utf-8"))
    buffers = [np.memmap(source.parent / entry["uri"], mode="r", dtype="u1") for entry in model["buffers"]]

    def accessor(index: int) -> np.ndarray:
        elem = model["accessors"][index]
        view = model["bufferViews"][elem["bufferView"]]
        dtype = np.dtype({5123: "<u2", 5125: "<u4", 5126: "<f4"}[elem["componentType"]])
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[elem["type"]]
        return np.ndarray((elem["count"], width), dtype=dtype, buffer=buffers[view["buffer"]],
                          offset=view.get("byteOffset", 0) + elem.get("byteOffset", 0),
                          strides=(view.get("byteStride", width * dtype.itemsize), dtype.itemsize))

    output.mkdir(parents=True, exist_ok=True)
    mesh_path = output / "mature-firs.mesh"
    with mesh_path.with_suffix(".tmp").open("wb") as file:
        file.write(struct.pack("<4sI", b"FIR2", 3))
        for variant, name in enumerate(("a", "b", "c")):
            node = next(node for node in model["nodes"] if node["name"] == f"fir_tree_01_{name}_LOD0")
            parts = model["meshes"][node["mesh"]]["primitives"]
            file.write(struct.pack("<I", len(parts)))
            bounds = [model["accessors"][part["attributes"]["POSITION"]] for part in parts]
            ground = min(elem["min"][1] for elem in bounds)
            height = max(elem["max"][1] for elem in bounds) - ground
            for part in parts:
                material = part["material"]
                params = model["materials"][material]["pbrMetallicRoughness"]["baseColorTexture"]
                uv_map = params.get("extensions", {}).get("KHR_texture_transform", {})
                if uv_map.get("rotation", 0) != 0 or uv_map.get("texCoord", 0) != 0:
                    raise ValueError("Unexpected Fir Tree 01 UV transform")
                attrs = part["attributes"]
                positions = accessor(attrs["POSITION"])
                normal = accessor(attrs["NORMAL"])
                triangles = accessor(part["indices"]).reshape(-1, 3).astype(np.int32)
                if "TEXCOORD_0" in attrs:
                    vertices = np.column_stack((positions, normal, accessor(attrs["TEXCOORD_0"])))
                else:
                    # The third trunk is exported without UVs. A continuous bark wrap
                    # lets the captured texture follow the trunk around its silhouette.
                    vertices, triangles = cylindrical_bark(positions, normal, triangles)
                    uv_map = {}
                if material == FOLIAGE:
                    original = len(triangles)
                    vertices, triangles = thin_needles(vertices, triangles, (47000, 55000, 73000)[variant], variant)
                    print(f"Fir {name}: {original:,} to {len(triangles):,} foliage triangles", flush=True)
                vertices[:, 1] -= ground
                vertices[:, :3] /= height
                vertices[:, 6:] = vertices[:, 6:] * uv_map.get("scale", (1, 1)) + uv_map.get("offset", (0, 0))
                file.write(struct.pack("<III", material, len(vertices), triangles.size))
                file.write(vertices.astype("<f4", copy=False).tobytes())
                file.write(triangles.astype("<u4", copy=False).tobytes())
    mesh_path.with_suffix(".tmp").replace(mesh_path)

    def texture(params: dict) -> Image.Image:
        index = model["textures"][params["index"]]["source"]
        with Image.open(source.parent / model["images"][index]["uri"]) as image:
            return image.convert("RGB").resize((TEXTURE_SIZE, TEXTURE_SIZE), Image.Resampling.LANCZOS)

    atlas = Image.new("RGBA", (TEXTURE_SIZE, TEXTURE_SIZE * MATERIALS * 2))
    for layer, material in enumerate(model["materials"]):
        pbr = material["pbrMetallicRoughness"]
        color = texture(pbr["baseColorTexture"]).convert("RGBA")
        if layer == FOLIAGE:
            with Image.open(source.parent / "textures/fir_tree_01_twig_alpha_1k.png") as mask:
                color.putalpha(mask.convert("L").resize(color.size, Image.Resampling.LANCZOS))
        atlas.paste(color, (0, layer * TEXTURE_SIZE))
        linear = np.asarray(texture(material["normalTexture"]), dtype=np.float32) / 255
        encoded = np.where(linear <= .0031308, 12.92 * linear, 1.055 * linear ** (1 / 2.4) - .055)
        surface = Image.fromarray(np.rint(encoded * 255).astype(np.uint8), "RGB").convert("RGBA")
        surface.putalpha(texture(pbr["metallicRoughnessTexture"]).getchannel("G"))
        atlas.paste(surface, (0, (MATERIALS + layer) * TEXTURE_SIZE))
    atlas.save(output / "mature-firs.tga", orientation=1)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    bake(args.source, args.output)
