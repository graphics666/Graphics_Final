"""Convert the CC0 JangaFX Small Camp Fire ZIP to the renderer's streamed volume."""

import argparse
import ctypes
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import numpy as np
import openvdb


def bake(source: Path, output: Path) -> None:
    origin = (11, 11, 0)
    # OpenVDB is Z-up. The renderer uses Y-up and x-fastest texture storage.
    shape = (136, 136, 196)
    step = .0197
    floor = .085
    half = shape[0] * step / 2
    bounds = (-half, floor, -half, half, floor + shape[2] * step, half)
    fade = 16

    api = ctypes.WinDLL("cabinet.dll", use_last_error=True)
    handle = ctypes.c_void_p()
    api.CreateCompressor.argtypes = (ctypes.c_ulong, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p))
    api.CloseCompressor.argtypes = (ctypes.c_void_p,)
    api.Compress.argtypes = (
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
        ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t),
    )
    if not api.CreateCompressor(4, None, ctypes.byref(handle)):  # COMPRESS_ALGORITHM_XPRESS_HUFF
        raise ctypes.WinError(ctypes.get_last_error())

    try:
        with ZipFile(source) as archive, TemporaryDirectory() as temporary:
            frames = sorted(name for name in archive.namelist() if name.lower().endswith(".vdb"))
            if len(frames) != 200:
                raise ValueError("Expected the 200-frame Small Camp Fire ZIP")
            temp_frame = Path(temporary) / "frame.vdb"
            buffer = ctypes.create_string_buffer(4 * int(np.prod(shape)))

            def read_frame(index: int) -> np.ndarray:
                temp_frame.write_bytes(archive.read(frames[index]))
                grids = {grid.name: grid for grid in openvdb.readAll(str(temp_frame))[0]}
                values = []
                for name, reference in (("density", .009), ("flames", .41)):
                    volume = np.zeros(shape, dtype=np.float32)
                    grids[name].copyToArray(volume, origin)
                    values.append(np.clip(volume.transpose(1, 2, 0) / reference, 0, 1))
                return np.stack(values, axis=-1)

            output.parent.mkdir(parents=True, exist_ok=True)
            pending = output.with_suffix(".tmp")
            with pending.open("wb") as file:
                # Header followed by a directory of compressed frame lengths.
                count = len(frames) - fade
                header = struct.pack("<8sIIIIf6f", b"MDFIRE1", shape[0], shape[2], shape[1],
                                     count, 30000 / 1001, *bounds)
                file.write(header)
                file.write(bytes(count * 4))
                lengths = []
                for index in range(fade, len(frames)):
                    values = read_frame(index)
                    if index >= count:
                        seam = index - count
                        blend = (seam + 1) / fade
                        values = values * (1 - blend) + read_frame(seam) * blend
                    data = np.rint(np.sqrt(values) * 255).astype(np.uint8).tobytes()
                    length = ctypes.c_size_t()
                    if not api.Compress(handle, data, len(data), buffer, len(buffer), ctypes.byref(length)):
                        raise ctypes.WinError(ctypes.get_last_error())
                    file.write(buffer.raw[:length.value])
                    lengths.append(length.value)
                file.seek(len(header))
                file.write(struct.pack(f"<{count}I", *lengths))
            pending.replace(output)
    finally:
        api.CloseCompressor(handle)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    bake(args.source, args.output)
