"""Conservative CPU frustum check for X-Ray world-space bounds.

``visible`` answers whether an axis-aligned bounding box may intersect the
view frustum. Bounds are six floats ``(min_x, min_y, min_z, max_x, max_y,
max_z)``; view and projection are sixteen floats each, row-major X-Ray
row-vector matrices (``v' = v * M``, translation in elements 12-14).

Each of the eight corners is transformed in double precision through view
then projection into homogeneous D3D clip space (``-w <= x <= w``,
``-w <= y <= w``, ``0 <= z <= w``). The box is reported visible unless one
clip plane rejects all eight corners beyond a conservative tolerance: the
maximum signed inside distance per plane must reach ``-0.0001`` absolute
clip units.
"""
import math

TOLERANCE = 0.0001
_FLOAT32_MAX = 3.4028234663852886e+38


def _values(sequence, count, name):
    if isinstance(sequence, (str, bytes)):
        raise ValueError(f'{name} requires {count} floats')
    try:
        items = list(sequence)
    except TypeError:
        raise ValueError(f'{name} requires {count} floats') from None
    if len(items) != count:
        raise ValueError(f'{name} requires {count} floats')
    checked = []
    for item in items:
        if isinstance(item, bool) or not isinstance(item, (int, float)):
            raise ValueError(f'{name} requires finite float32 values')
        value = float(item)
        if not math.isfinite(value) or abs(value) > _FLOAT32_MAX:
            raise ValueError(f'{name} requires finite float32 values')
        checked.append(value)
    return checked


def _transform(point, matrix):
    x, y, z = point
    return (
        x * matrix[0] + y * matrix[4] + z * matrix[8] + matrix[12],
        x * matrix[1] + y * matrix[5] + z * matrix[9] + matrix[13],
        x * matrix[2] + y * matrix[6] + z * matrix[10] + matrix[14],
        x * matrix[3] + y * matrix[7] + z * matrix[11] + matrix[15],
    )


def visible(bounds, view, projection):
    """Return True when the bounds may intersect the frustum."""
    limit = _values(bounds, 6, 'bounds')
    view_m = _values(view, 16, 'view')
    proj_m = _values(projection, 16, 'projection')
    for axis in range(3):
        if limit[axis] > limit[axis + 3]:
            raise ValueError('bounds minimum exceeds maximum')
    planes = [float('-inf')] * 6
    for ix in range(2):
        x = limit[0 if ix == 0 else 3]
        for iy in range(2):
            y = limit[1 if iy == 0 else 4]
            for iz in range(2):
                z = limit[2 if iz == 0 else 5]
                vx, vy, vz, vw = _transform((x, y, z), view_m)
                cx = vx * proj_m[0] + vy * proj_m[4] + vz * proj_m[8] + vw * proj_m[12]
                cy = vx * proj_m[1] + vy * proj_m[5] + vz * proj_m[9] + vw * proj_m[13]
                cz = vx * proj_m[2] + vy * proj_m[6] + vz * proj_m[10] + vw * proj_m[14]
                cw = vx * proj_m[3] + vy * proj_m[7] + vz * proj_m[11] + vw * proj_m[15]
                for i, distance in enumerate((cx + cw, cw - cx, cy + cw, cw - cy, cz, cw - cz)):
                    if distance > planes[i]:
                        planes[i] = distance
    return all(best >= -TOLERANCE for best in planes)
