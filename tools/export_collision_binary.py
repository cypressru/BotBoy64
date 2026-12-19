#!/usr/bin/env python3
"""
Write collision data out as binary .col files so it lives in the DFS
filesystem instead of the ELF.

.col format, all big-endian (N64):
  4 bytes   magic "COL1"
  4 bytes   triangle count (uint32)
  N * 36    triangles, 9 floats each
"""

import os
import re
import glob
import struct

MODELS_DIR = "src/models"
ASSETS_DIR = "assets"

def parse_collision_header(filepath):
    """Parse a collision .h file and extract triangles."""
    with open(filepath, 'r') as f:
        content = f.read()

    basename = os.path.basename(filepath)
    if basename.endswith('_collision.h'):
        model_name = basename[:-12]
    else:
        model_name = basename.replace('.h', '')

    # { x0, y0, z0,  x1, y1, z1,  x2, y2, z2 }
    triangles = []
    tri_pattern = r'\{\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?\s*\}'

    for match in re.finditer(tri_pattern, content):
        tri = tuple(float(match.group(i)) for i in range(1, 10))
        triangles.append(tri)

    return model_name, triangles

def write_collision_binary(filepath, triangles):
    """Write triangles to binary .col file (big-endian for N64)."""
    with open(filepath, 'wb') as f:
        # ASCII, same in either endianness
        f.write(b'COL1')
        # Big-endian for the N64
        f.write(struct.pack('>I', len(triangles)))
        # 9 floats each
        for tri in triangles:
            for val in tri:
                f.write(struct.pack('>f', val))

def main():
    print("Collision Binary Exporter (N64 Big-Endian)")
    print("=" * 50)

    pattern = os.path.join(MODELS_DIR, "*_collision.h")
    collision_files = sorted(glob.glob(pattern))

    # assets/ has _collision.h files too
    assets_pattern = os.path.join(ASSETS_DIR, "*_collision.h")
    collision_files.extend(sorted(glob.glob(assets_pattern)))

    # And .original backups left by the chunker
    original_pattern = os.path.join(MODELS_DIR, "*_collision.h.original")
    original_files = {os.path.basename(f).replace('.original', ''): f
                      for f in glob.glob(original_pattern)}

    os.makedirs(ASSETS_DIR, exist_ok=True)

    exported = []
    total_triangles = 0

    for filepath in collision_files:
        basename = os.path.basename(filepath)

        model_name, triangles = parse_collision_header(filepath)

        if not triangles:
            # Chunked files can have an empty current version, prefer the .original
            if basename in original_files:
                model_name, triangles = parse_collision_header(original_files[basename])

        # Chunk files still get an empty .col, otherwise the runtime can't find them
        is_chunk = '_chunk' in model_name if model_name else '_chunk' in basename
        if not triangles and not is_chunk:
            continue

        output_path = os.path.join(ASSETS_DIR, f"{model_name}.col")
        write_collision_binary(output_path, triangles)

        file_size = os.path.getsize(output_path)
        print(f"  {model_name}: {len(triangles)} tris ({file_size} bytes)")
        exported.append(model_name)
        total_triangles += len(triangles)

    total_size = sum(os.path.getsize(os.path.join(ASSETS_DIR, f"{name}.col"))
                     for name in exported)

    print(f"\n{'=' * 50}")
    print(f"Exported {len(exported)} collision files")
    print(f"Total: {total_triangles} triangles, {total_size:,} bytes ({total_size / 1024:.1f} KB)")
    print(f"Output directory: {ASSETS_DIR}/")

if __name__ == "__main__":
    main()
