"""Bake roughness-dependent GGX reflection maps from the shipped HDR skies."""

import argparse
import struct
from pathlib import Path

import cv2
import numpy as np

from bake_sky import directions


def integrate(sky: np.ndarray, width: int, height: int, roughness: float) -> np.ndarray:
    normal = directions(height, width).reshape(-1, 3).astype(np.float32)
    tangent = np.stack((-normal[:, 2], np.zeros(len(normal)), normal[:, 0]), axis=1)
    tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
    bitangent = np.cross(normal, tangent)
    sample_count = 256
    index = np.arange(sample_count, dtype=np.uint32)
    reverse = sum(((index >> bit) & 1) << (7 - bit) for bit in range(8))
    azimuth = (index + .5) * (2 * np.pi / sample_count)
    uniform = (reverse + .5) / sample_count
    alpha2 = roughness ** 4
    half_cos = np.sqrt((1 - uniform) / (1 + (alpha2 - 1) * uniform))
    ray_cos = 2 * half_cos ** 2 - 1
    ray_sin = 2 * half_cos * np.sqrt(np.maximum(0, 1 - half_cos ** 2))
    use = ray_cos > 0
    weights = ray_cos[use].astype(np.float32)
    weights /= weights.sum()
    x = (ray_sin[use] * np.cos(azimuth[use])).astype(np.float32)
    z = (ray_sin[use] * np.sin(azimuth[use])).astype(np.float32)
    sampled = (normal[:, None, :] * ray_cos[use].astype(np.float32)[None, :, None] +
               tangent[:, None, :] * x[None, :, None] + bitangent[:, None, :] * z[None, :, None])
    u = (np.arctan2(sampled[:, :, 2], sampled[:, :, 0]) / (2 * np.pi) + .5) * sky.shape[1] - .5
    v = np.arccos(np.clip(sampled[:, :, 1], -1, 1)) * (sky.shape[0] / np.pi) - .5
    u = u.astype(np.float32)
    v = np.clip(v, 0, sky.shape[0] - 1).astype(np.float32)
    samples = cv2.remap(sky, u, v, cv2.INTER_LINEAR, borderMode=cv2.BORDER_WRAP)
    return np.einsum("npc,p->nc", samples, weights).reshape(height, width, 3)


def bake(assets: Path, name: str) -> None:
    payload = (assets / f"{name}-sky.hdrtex").read_bytes()
    width, height, azimuth, elevation = struct.unpack_from("<IIff", payload)
    image = np.frombuffer(payload, dtype="<f2", offset=16).reshape(height, width, 3).astype(np.float32)
    sky = cv2.resize(image, (512, 256), interpolation=cv2.INTER_AREA)

    # Use the same directional light split as the diffuse bake. Feather the
    # removed disk into the surrounding radiance to avoid a hole in reflections.
    if name not in ("storm", "dusk"):
        light = np.array([np.cos(elevation) * np.cos(azimuth), np.sin(elevation),
                          np.cos(elevation) * np.sin(azimuth)])
        alignment = directions(*sky.shape[:2]) @ light
        annulus = (alignment > np.cos(np.deg2rad(8))) & (alignment < np.cos(np.deg2rad(4)))
        inner, outer = np.cos(np.deg2rad(2)), np.cos(np.deg2rad(4))
        blend = np.clip((alignment - outer) / (inner - outer), 0, 1).astype(np.float32)[..., None]
        sky = sky * (1 - blend) + np.median(sky[annulus], axis=0) * blend

    layers = [struct.pack("<IIff", 128, 64, azimuth, elevation)]
    for level in range(6):
        w, h = 128 >> level, 64 >> level
        filtered = integrate(sky, w, h, level / 5) if level else cv2.resize(sky, (w, h), interpolation=cv2.INTER_AREA)
        layers.append(filtered.astype("<f2").tobytes())
    (assets / f"{name}-reflection.hdrtex").write_bytes(b"".join(layers))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    args = parser.parse_args()
    for preset in ("day", "sunset", "night", "storm"):
        bake(args.assets, preset)
    if (args.assets / "dusk-sky.hdrtex").is_file():
        bake(args.assets, "dusk")
