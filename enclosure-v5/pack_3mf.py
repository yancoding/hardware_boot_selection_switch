"""Write a single plate of multipart, coloured meshes without slicer presets."""

import re
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

import numpy as np


_TYPES = b"""<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
  <Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>
  <Default Extension="config" ContentType="application/xml"/>
</Types>"""

_RELS = b"""<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="model" Target="/3D/3dmodel.model"
    Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>
</Relationships>"""


def _metadata(parent, key, value):
    ET.SubElement(parent, "metadata", key=key, value=str(value))


def _add_mesh(parent, name, mesh):
    vertices, triangles = np.asarray(mesh.vertices), np.asarray(mesh.faces)
    if (vertices.ndim != 2 or vertices.shape[1] != 3 or len(vertices) < 4
            or not np.isfinite(vertices).all() or triangles.ndim != 2
            or triangles.shape[1] != 3 or len(triangles) < 4
            or not np.issubdtype(triangles.dtype, np.integer)
            or triangles.min() < 0 or triangles.max() >= len(vertices)
            or not mesh.is_volume):
        raise ValueError(f"{name}: expected a closed, outward-facing triangle mesh")

    geometry = ET.SubElement(parent, "mesh")
    points = ET.SubElement(geometry, "vertices")
    for x, y, z in vertices:
        ET.SubElement(points, "vertex", x=f"{x:.10g}", y=f"{y:.10g}", z=f"{z:.10g}")
    faces = ET.SubElement(geometry, "triangles")
    for i, j, k in triangles:
        ET.SubElement(faces, "triangle", v1=str(i), v2=str(j), v3=str(k))


def write_3mf(path, objects, colors):
    """Export [(object_name, [(part_name, trimesh, slot), ...]), ...].

    All coordinates are in the same print-bed frame, in millimetres. Filament
    numbers start at 1 and refer to the supplied list of #RRGGBB colours.
    """
    if not objects or not colors:
        raise ValueError("A plate needs objects and at least one colour")
    model = ET.Element("model", {
        "unit": "millimeter", "xml:lang": "en-US",
        "xmlns": "http://schemas.microsoft.com/3dmanufacturing/core/2015/02",
    })
    ET.SubElement(model, "metadata", name="Application").text = "Pico enclosure packer"
    resources = ET.SubElement(model, "resources")
    materials = ET.SubElement(resources, "basematerials", id="1")
    for slot, color in enumerate(colors, 1):
        if not re.fullmatch(r"#[0-9a-fA-F]{6}", color):
            raise ValueError(f"Filament {slot}: expected #RRGGBB")
        ET.SubElement(materials, "base", name=f"Filament {slot}", displaycolor=color.upper())

    build = ET.SubElement(model, "build")
    # Model metadata is optional. The standard Core model is independently
    # printable and retains its groups and colours in other 3MF readers.
    settings = ET.Element("config")
    plate = ET.Element("plate")
    _metadata(plate, "plater_id", 1)
    _metadata(plate, "plater_name", "Pico")
    next_id = 2
    for obj_name, parts in objects:
        if not parts:
            raise ValueError(f"{obj_name}: empty object")
        # Core requires component references to point to earlier resources.
        obj_id = str(next_id + len(parts))
        obj = ET.SubElement(settings, "object", id=obj_id)
        _metadata(obj, "name", obj_name)
        _metadata(obj, "extruder", parts[0][2])
        components = ET.Element("components")
        for name, mesh, slot in parts:
            if not isinstance(slot, (int, np.integer)) or not 1 <= slot <= len(colors):
                raise ValueError(f"{name}: invalid filament number {slot}")
            part_id = str(next_id)
            next_id += 1
            part = ET.SubElement(resources, "object", id=part_id, name=name,
                                 type="model", pid="1", pindex=str(slot - 1))
            _add_mesh(part, name, mesh)
            ET.SubElement(components, "component", objectid=part_id)
            volume = ET.SubElement(obj, "part", id=part_id, subtype="normal_part")
            _metadata(volume, "name", name)
            _metadata(volume, "extruder", slot)

        ET.SubElement(resources, "object", id=obj_id, name=obj_name, type="model").append(components)
        next_id += 1
        ET.SubElement(build, "item", objectid=obj_id)
        instance = ET.SubElement(plate, "model_instance")
        _metadata(instance, "object_id", obj_id)
        _metadata(instance, "instance_id", 0)
        _metadata(instance, "identify_id", obj_id)
    settings.append(plate)

    # Fixed ZIP timestamps make repeated exports reproducible.
    with ZipFile(path, "w") as archive:
        for filename, data in (
            ("[Content_Types].xml", _TYPES),
            ("_rels/.rels", _RELS),
            ("3D/3dmodel.model", ET.tostring(model, encoding="utf-8", xml_declaration=True)),
            ("Metadata/model_settings.config", ET.tostring(settings, encoding="utf-8", xml_declaration=True)),
        ):
            archive.writestr(ZipInfo(filename), data, compress_type=ZIP_DEFLATED)
