#!/usr/bin/env python3
"""Generates the Spire sample game's level files (docs/games/Spire.md) into demos/spire/:

  scenes/main.vtscene          the level, the menus and the HUD
  assets/shapes/Spire.obj/.mtl the tower wall, pillar, ground, beacon and crate meshes (UVs in metres)
  assets/shapes/bricks.png     the brick height map (relief: cone step mapping, the material default)
  assets/curves/*.vtcurve      the handrail (CurveSweep) and the target rail (PathFollower)
  assets/animations/*.vtanim   moving platforms, the lift stone, the beacon

The level is data like any scene made in the editor; it is generated only so that its numbers stay readable
and adjustable here. Run with: python3 -I tools/spire/build_spire.py
"""

import json
import math
import os
import struct
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "demos", "spire")

SHAPES = "assets/shapes/Spire"
MESH_WALL = SHAPES + "/Wall.0"
MESH_PILLAR = SHAPES + "/Pillar.1"
MESH_GROUND = SHAPES + "/Ground.2"
MESH_CYLINDER = SHAPES + "/Cylinder.3"
MESH_CRATE = SHAPES + "/Crate.4"
MAT_BRICK = SHAPES + "/Brick"
MAT_STONE = SHAPES + "/Stone"
MAT_PAVING = SHAPES + "/Paving"
MAT_WOOD = SHAPES + "/Wood"
MAT_BEACON = SHAPES + "/Beacon"
MAT_LEDGE = SHAPES + "/Ledge"
CURVE_HANDRAIL = "assets/curves/Handrail.vtcurve"
CURVE_RAIL = "assets/curves/Rail.vtcurve"
ANIM_PLATFORM_A = "assets/animations/PlatformA.vtanim"
ANIM_PLATFORM_B = "assets/animations/PlatformB.vtanim"
ANIM_LIFT = "assets/animations/LiftStone.vtanim"
ANIM_BEACON = "assets/animations/Beacon.vtanim"

WALL_RADIUS = 11.0     # inner face of the tower wall
WALL_THICKNESS = 1.0
WALL_HEIGHT = 36.0
PILLAR_RADIUS = 2.5
PILLAR_HEIGHT = 44.0
CROWN_TOP = 44.5       # the beacon platform's top


def r6(v):
    return round(v, 5)


def yaw(angle):
    """Rotation about +Y (x, y, z, w)."""
    return [0.0, r6(math.sin(angle / 2)), 0.0, r6(math.cos(angle / 2))]


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [r6(aw * bx + ax * bw + ay * bz - az * by), r6(aw * by - ax * bz + ay * bw + az * bx),
            r6(aw * bz + ax * by - ay * bx + az * bw), r6(aw * bw - ax * bx - ay * by - az * bz)]


def axis_angle(axis, angle):
    n = math.sqrt(sum(c * c for c in axis))
    s = math.sin(angle / 2) / n
    return [r6(axis[0] * s), r6(axis[1] * s), r6(axis[2] * s), r6(math.cos(angle / 2))]


def polar(radius, degrees, y):
    a = math.radians(degrees)
    return [r6(radius * math.cos(a)), r6(y), r6(radius * math.sin(a))]


class Scene:
    def __init__(self):
        self.entities = []

    def add(self, name, *components, parent=None):
        entity_id = len(self.entities)
        items = [comp("vt::Name", {"value": name})]
        if parent is not None:
            items.append(comp("vt::Parent", {"entity": parent}))
        items.extend(components)
        self.entities.append({"id": entity_id, "components": items})
        return entity_id

    def component(self, entity_id, component):
        self.entities[entity_id]["components"].append(component)

    def json(self):
        return {"format": "verteron.scene", "version": 1, "entities": self.entities}


VERSIONS = {"vt::MeshRenderer": 2, "vt::Light": 2}


def comp(kind, fields):
    return {"type": kind, "version": VERSIONS.get(kind, 1), "fields": fields}


def transform(position=(0, 0, 0), rotation=(0, 0, 0, 1), scale=(1, 1, 1)):
    return comp("vt::LocalTransform", {"position": [r6(c) for c in position], "rotation": list(rotation),
                                       "scale": [r6(c) for c in scale]})


def mesh(mesh_name, material, shadows=True):
    return comp("vt::MeshRenderer", {"mesh": mesh_name, "material": material, "castShadows": shadows})


def box_collider(size=(1, 1, 1), trigger=False):
    return comp("vt::Collider", {"shape": 0, "size": list(size), "radius": 0.5, "height": 1.0, "offset": [0, 0, 0],
                                 "trigger": trigger})


def sphere_collider(radius=0.5):
    return comp("vt::Collider", {"shape": 1, "size": [1, 1, 1], "radius": radius, "height": 1.0, "offset": [0, 0, 0],
                                 "trigger": False})


def body(motion, mass=1.0, friction=0.5, sleeping=True, continuous=False, gravity=1.0, lock_rotation=False):
    return comp("vt::RigidBody", {"motion": motion, "mass": mass, "friction": friction, "restitution": 0.0,
                                  "linearDamping": 0.05, "angularDamping": 0.05, "gravityScale": gravity,
                                  "continuous": continuous, "allowSleeping": sleeping, "lockRotation": lock_rotation})


def light(kind, color, intensity, range_=10.0, shadows=False):
    return comp("vt::Light", {"type": kind, "color": list(color), "intensity": intensity, "range": range_,
                              "innerConeDegrees": 20, "outerConeDegrees": 30, "castShadows": shadows,
                              "shadowBias": 1.5})


def hidden():
    return comp("vt::Visibility", {"hiddenInEditor": False, "hiddenInGame": True})


# ---- UI ---------------------------------------------------------------------------------------------------

def ui_rect(anchor, pivot, offset, size, layer=0):
    return comp("vt::UiRect", {"anchor": list(anchor), "pivot": list(pivot), "offset": list(offset),
                               "size": list(size), "layer": layer})


def ui_text(text, size=32, color=(0.95, 0.96, 0.98, 1.0), align=1):
    return comp("vt::UiText", {"text": text, "color": list(color), "size": size, "align": align})


ORANGE = (0.91, 0.36, 0.02, 1.0)
BUTTON = {"color": [0.10, 0.13, 0.20, 1.0], "hoverColor": [0.16, 0.20, 0.30, 1.0],
          "pressedColor": list(ORANGE), "cornerRadius": 8, "interactable": True}


def page(scene, name, page_id, size, layer=10, parent=None):
    return scene.add(name, transform(), ui_rect((0.5, 0.5), (0.5, 0.5), (0, 0), size, layer),
                     comp("vt::UiPanel", {"color": [0.02, 0.025, 0.04, 0.88], "cornerRadius": 14}),
                     comp("spire::MenuPage", {"page": page_id}), parent=parent)


def label(scene, parent, text, y, size=32, width=440, color=(0.95, 0.96, 0.98, 1.0)):
    return scene.add(text if len(text) < 40 else "Text", transform(),
                     ui_rect((0.5, 0.0), (0.5, 0.0), (0, y), (width, size * 1.3)), ui_text(text, size, color),
                     parent=parent)


def button(scene, parent, text, action, y, width=300):
    return scene.add(text + " Button", transform(), ui_rect((0.5, 0.0), (0.5, 0.0), (0, y), (width, 56)),
                     comp("vt::UiButton", dict(BUTTON)), ui_text(text, 28),
                     comp("spire::MenuButton", {"action": action}), parent=parent)


def slider(scene, parent, setting, y, value, low, high):
    return scene.add("Slider", transform(), ui_rect((0.5, 0.0), (0.5, 0.0), (0, y), (360, 30)),
                     comp("vt::UiSlider", {"value": value, "min": low, "max": high,
                                           "trackColor": [0.10, 0.13, 0.20, 1.0], "fillColor": list(ORANGE),
                                           "handleColor": [0.95, 0.96, 0.98, 1.0], "interactable": True}),
                     comp("spire::SettingSlider", {"setting": setting}), parent=parent)


def build_ui(scene):
    # The menu pages are grouped under "Menus" and the HUD under "HUD": a group's eye in the Outliner hides all of
    # it in the editor. The groups have no UiRect, so the pages still lay out against the screen.
    menus = scene.add("Menus", transform())
    # Main menu (page 0)
    main = page(scene, "Main Menu", 0, (600, 500), parent=menus)
    label(scene, main, "SPIRE", 34, 80, color=ORANGE)
    label(scene, main, "Climb the tower. Shoot the targets.", 140, 26, 540)
    button(scene, main, "Play", 0, 210)
    button(scene, main, "Settings", 1, 280)
    muted = (0.62, 0.66, 0.74, 1.0)
    label(scene, main, "WASD move - Space jump - Shift run", 372, 20, 540, muted)
    label(scene, main, "Mouse aim - Left click shoot - P menu", 404, 20, 540, muted)
    # Pause (page 1)
    pause = page(scene, "Pause Menu", 1, (440, 470), parent=menus)
    label(scene, pause, "Paused", 28, 48)
    button(scene, pause, "Resume", 2, 110)
    button(scene, pause, "Back to checkpoint", 7, 175)
    button(scene, pause, "Restart", 3, 240)
    button(scene, pause, "Settings", 1, 305)
    button(scene, pause, "Main menu", 4, 370)
    # Settings (page 2)
    settings = page(scene, "Settings Menu", 2, (480, 460), 11, parent=menus)
    label(scene, settings, "Settings", 28, 48)
    label(scene, settings, "Mouse sensitivity", 105, 24)
    slider(scene, settings, 0, 145, 0.12, 0.02, 0.5)
    label(scene, settings, "Field of view", 195, 24)
    slider(scene, settings, 1, 235, 75.0, 60.0, 110.0)
    button(scene, settings, "Invert Y: Off", 6, 290)
    button(scene, settings, "Back", 5, 370)
    # HUD (page 3): each element is a root of its own, anchored to the screen.
    hud_group = scene.add("HUD", transform())
    hud = comp("spire::MenuPage", {"page": 3})
    scene.add("Crosshair", transform(), ui_rect((0.5, 0.5), (0.5, 0.5), (0, 0), (40, 40)), ui_text("+", 36), hud,
              parent=hud_group)
    scene.add("Timer", transform(), ui_rect((0.0, 0.0), (0.0, 0.0), (28, 20), (260, 44)), ui_text("00:00.0", 34, align=0),
              comp("spire::HudText", {"field": 0}), hud, parent=hud_group)
    scene.add("Targets", transform(), ui_rect((1.0, 0.0), (1.0, 0.0), (-28, 20), (320, 44)),
              ui_text("Targets 0 / 0", 30, align=2), comp("spire::HudText", {"field": 1}), hud, parent=hud_group)
    scene.add("Message", transform(), ui_rect((0.5, 0.0), (0.5, 0.0), (0, 140), (900, 50)),
              ui_text("", 34, ORANGE), comp("spire::HudText", {"field": 2}), hud, parent=hud_group)
    # Always on screen: the menu key (the browser keeps Escape while the pointer is locked, so the menu is on P).
    scene.add("Menu Hint", transform(), ui_rect((1.0, 1.0), (1.0, 1.0), (-28, -20), (300, 36)),
              ui_text("P  Menu", 24, (0.62, 0.66, 0.74, 1.0), align=2), hud, parent=hud_group)
    # Finish (page 4)
    finish = page(scene, "Finish Menu", 4, (620, 330), parent=menus)
    label(scene, finish, "You reached the top!", 30, 46, 560, ORANGE)
    scene.add("Result", transform(), ui_rect((0.5, 0.0), (0.5, 0.0), (0, 105), (580, 40)), ui_text("", 28),
              comp("spire::HudText", {"field": 3}), parent=finish)
    button(scene, finish, "Restart", 3, 175)
    button(scene, finish, "Main menu", 4, 245)


# ---- Level ------------------------------------------------------------------------------------------------

def slab(scene, name, center_top, size, material=MAT_LEDGE, rotation=(0, 0, 0, 1), extra=()):
    """A static platform: `center_top` is the middle of its top face."""
    x, top, z = center_top
    return scene.add(name, transform((x, top - size[1] / 2, z), rotation, size), mesh(MESH_CRATE, material),
                     box_collider(), *extra)


def build_level(scene):
    # Ambient: the inside of the tower gets little direct light; this keeps the unlit sides readable.
    scene.add("Ambient", transform((0, 20, 0)), light(3, (0.62, 0.68, 0.85), 0.1))  # about 0.06: the user found 0.22 too bright
    scene.add("Sun", transform((0, 60, 0), quat_mul(yaw(math.radians(35)), axis_angle((1, 0, 0), math.radians(-58)))),
              light(0, (1.0, 0.94, 0.86), 2.6, shadows=True))
    scene.add("Ground", transform((0, -0.5, 0)), mesh(MESH_GROUND, MAT_PAVING),
              comp("vt::Collider", {"shape": 0, "size": [90, 1, 90], "radius": 0.5, "height": 1, "offset": [0, 0, 0],
                                    "trigger": False}))
    # The tower: one wall mesh (UVs in metres), collision from boxes around it; the pillar in the middle.
    tower = scene.add("Tower", transform(), mesh(MESH_WALL, MAT_BRICK))
    segments = 28
    width = 2 * math.pi * (WALL_RADIUS + WALL_THICKNESS / 2) / segments + 0.15
    for i in range(segments):
        degrees = 360.0 * i / segments
        scene.add("Wall Collider", transform(polar(WALL_RADIUS + WALL_THICKNESS / 2, degrees, WALL_HEIGHT / 2),
                                             yaw(-math.radians(degrees) + math.pi / 2),
                                             (width, WALL_HEIGHT, WALL_THICKNESS)),
                  box_collider(), parent=tower)
    # The pillar's collision: eight bars through its axis, turned by 22.5 degrees each. Their 16 end faces form a
    # 16-sided prism between radius 2.5 and 2.55 around the round mesh, from the ground to the top. (A capsule
    # would be round at its ends: the player could walk under its lower cap into the pillar's foot.)
    pillar = scene.add("Pillar", transform((0, 0, 0)), mesh(MESH_PILLAR, MAT_STONE))
    bar = 2 * PILLAR_RADIUS * math.tan(math.radians(11.25)) + 0.002
    for k in range(8):
        scene.add("Pillar Collider", transform((0, PILLAR_HEIGHT / 2, 0), yaw(math.radians(22.5 * k)),
                                               (2 * PILLAR_RADIUS, PILLAR_HEIGHT, bar)),
                  box_collider(), parent=pillar)

    targets = []

    def target(name, position, kind=0, opens=None, rail=None, distance=0.0):
        components = [transform(position, scale=(0.9, 0.9, 0.9)), mesh("Sphere", "Sun", False), sphere_collider(0.5),
                      light(1, (1.0, 0.45, 0.1), 6.0, 4.0),
                      comp("spire::Target", {"kind": kind, "radius": 5.0, "impulse": 10.0,
                                             "opens": opens, "alive": True})]
        if kind == 2:
            components[1] = mesh("Sphere", "Sky", False)
            components[3] = light(1, (0.2, 0.6, 1.0), 8.0, 5.0)
        if rail is not None:
            components.append(body(1))
            components.append(comp("vt::PathFollower", {"curve": rail, "speed": 2.2, "distance": distance,
                                                        "loop": True, "orient": False}))
        targets.append(scene.add(name, *components))
        return targets[-1]

    def wall_target(name, degrees, y, kind=0, opens=None):
        return target(name, polar(WALL_RADIUS - 0.45, degrees, y), kind, opens)

    def checkpoint(index, label_, center_top, size):
        x, top, z = center_top
        spawn = [x, r6(top + 1.0), z]
        scene.add("Checkpoint " + str(index), transform((x, top + 1.0, z)),
                  box_collider((size - 0.4, 2.0, size - 0.4), trigger=True),
                  comp("spire::Checkpoint", {"index": index, "spawn": spawn, "label": label_}))
        scene.add("Checkpoint Lamp " + str(index), transform((x, top + 0.06, z), scale=(1.2, 0.12, 1.2)),
                  mesh(MESH_CYLINDER, "Green", False), light(1, (0.3, 1.0, 0.45), 10.0, 9.0))

    # Section 1, courtyard: stepping stones spiralling up around the pillar, a swept handrail beside them.
    stones = 13
    for i in range(stones):
        degrees = 120 + 30 * i
        slab(scene, "Stone " + str(i + 1), polar(6.0, degrees, 0.9 * (i + 1)), (2.4, 0.4, 2.4),
             rotation=yaw(-math.radians(degrees)))
    scene.add("Handrail", transform(), comp("vt::CurveSweep", {"curve": CURVE_HANDRAIL, "profile": 0, "width": 0.12,
                                                             "height": 0.12, "segments": 10, "uvScale": 1.0,
                                                             "material": "Pearl"}))
    landing1 = polar(7.2, 150 + 360, 12.6)
    slab(scene, "Landing 1", landing1, (4.6, 0.5, 4.6), rotation=yaw(-math.radians(150)))
    checkpoint(1, "Checkpoint: the shaft", landing1, 4.6)
    wall_target("Target 1", 200, 4.0)
    wall_target("Target 2", 330, 8.0)
    wall_target("Target 3", 60, 11.0)

    # Section 2, the shaft: ledges on the wall; two of them move (kinematic bodies driven by Animator clips).
    ledges = 11
    moving = {3: ANIM_PLATFORM_A, 7: ANIM_PLATFORM_B}
    ledge_positions = []
    for j in range(ledges):
        degrees = 150 + 32 * (j + 1)
        top = 12.6 + 1.0 * (j + 1)
        ledge_positions.append((degrees, top))
        if j in moving:
            x, _, z = polar(8.6, degrees, top)
            scene.add("Moving Ledge " + str(j + 1), transform((x, top - 0.2, z), yaw(-math.radians(degrees)), (2.2, 0.4, 2.2)),
                      mesh(MESH_CRATE, MAT_WOOD), box_collider(), body(1),
                      comp("vt::Animator", {"clip": moving[j], "wrap": 2, "time": 0.0, "speed": 1.0, "playing": True}))
        else:
            slab(scene, "Ledge " + str(j + 1), polar(8.6, degrees, top), (2.2, 0.4, 2.2),
                 rotation=yaw(-math.radians(degrees)))
    landing2_deg = 150 + 32 * (ledges + 1)
    landing2 = polar(7.4, landing2_deg, 24.6)
    slab(scene, "Landing 2", landing2, (4.6, 0.5, 4.6), rotation=yaw(-math.radians(landing2_deg)))
    checkpoint(2, "Checkpoint: the crates", landing2, 4.6)
    target("Rail Target 1", (4.2, 19.0, 0.0), 1, rail=CURVE_RAIL, distance=0.0)
    target("Rail Target 2", (-4.2, 19.0, 0.0), 1, rail=CURVE_RAIL, distance=13.0)
    wall_target("Target 4", 250, 16.0)
    wall_target("Target 5", 20, 21.0)

    # Section 3, crates: each platform is too high to jump onto without standing on a crate; the last gap needs
    # the lift stone, which rises when the key target is shot.
    platforms = [(214, 25.4), (254, 28.0), (294, 30.6)]
    crate_counts = [3, 2, 1]
    for k, (degrees, top) in enumerate(platforms):
        slab(scene, "Crate Platform " + str(k + 1), polar(7.6, degrees, top), (5.0, 0.5, 5.0),
             rotation=yaw(-math.radians(degrees)))
        for c in range(crate_counts[k]):
            x, _, z = polar(7.6 + (c - 1) * 1.3, degrees + 8, top + 0.5)
            scene.add("Crate", transform((x, top + 0.52, z), yaw(math.radians(17 * c + degrees))),
                      mesh(MESH_CRATE, MAT_WOOD), box_collider(), body(2, mass=15.0, friction=0.8))
    lift = scene.add("Lift Stone", transform(polar(7.6, 337, 26.0), yaw(-math.radians(337)), (2.6, 0.5, 2.6)),
                     mesh(MESH_CRATE, MAT_LEDGE), box_collider(), body(1),
                     comp("vt::Animator", {"clip": ANIM_LIFT, "wrap": 0, "time": 0.0, "speed": 1.0, "playing": False}))
    wall_target("Key Target", 318, 34.0, kind=2, opens=lift)
    wall_target("Target 6", 120, 30.0)
    landing3_deg = 380
    landing3 = polar(7.4, landing3_deg, 33.5)
    slab(scene, "Landing 3", landing3, (4.6, 0.5, 4.6), rotation=yaw(-math.radians(landing3_deg)))
    checkpoint(3, "Checkpoint: the crown", landing3, 4.6)

    # Section 4, the crown: narrow beams in the open air above the wall, spinning rings, the beacon on the pillar.
    beams = 9
    for k in range(beams):
        degrees = 20 + 36 * (k + 1)
        slab(scene, "Beam " + str(k + 1), polar(6.2, degrees, 33.5 + 1.1 * (k + 1)), (2.8, 0.35, 0.9),
             material=MAT_STONE, rotation=yaw(-math.radians(degrees) - math.pi / 2))
    for k, degrees in enumerate((74, 182, 290)):
        center = polar(6.2, degrees, 33.5 + 1.1 * (1.5 + 3 * k) + 1.6)
        # The ring's plane faces along the beams (local Z is the tangent of the spiral): jump through it.
        ring = scene.add("Ring " + str(k + 1), transform(center, yaw(-math.radians(degrees))),
                         comp("vt::Spin", {"axis": [0, 0, 1], "radiansPerSecond": 1.2 + 0.4 * k}))
        for s in range(8):
            a = 2 * math.pi * s / 8
            scene.add("Ring Part", transform((r6(1.5 * math.cos(a)), r6(1.5 * math.sin(a)), 0),
                                             axis_angle((0, 0, 1), a), (0.12, 1.2, 0.12)),
                      mesh(MESH_CRATE, "Sun", False), parent=ring)
    target("Target 7", polar(9.0, 100, 40.0))
    target("Target 8", polar(9.0, 250, 43.5))
    slab(scene, "Crown", (0, CROWN_TOP, 0), (8.0, 0.5, 8.0), material=MAT_STONE)
    beacon = scene.add("Beacon", transform((0, CROWN_TOP + 1.2, 0), scale=(0.8, 2.0, 0.8)),
                       mesh(MESH_CYLINDER, MAT_BEACON, False),
                       comp("vt::Spin", {"axis": [0, 1, 0], "radiansPerSecond": 0.8}),
                       comp("vt::Animator", {"clip": ANIM_BEACON, "wrap": 1, "time": 0.0, "speed": 1.0,
                                             "playing": True}))
    scene.add("Beacon Light", transform((0, CROWN_TOP + 3.0, 0)), light(1, (1.0, 0.75, 0.35), 40.0, 22.0))
    scene.add("Beacon Sparks", transform((0, CROWN_TOP + 2.4, 0)),
              comp("vt::ParticleEmitter", {"rate": 60, "burst": 0, "maxParticles": 600, "lifetimeMin": 1.2,
                                          "lifetimeMax": 2.6, "speedMin": 0.6, "speedMax": 2.2, "spreadDegrees": 35,
                                          "shapeRadius": 0.5, "acceleration": [0, 0.6, 0], "drag": 0.3,
                                          "startSize": 0.22, "endSize": 0.02, "startColor": [4.0, 2.4, 0.8, 1.0],
                                          "endColor": [1.2, 0.3, 0.05, 0.0], "blend": 0, "emitting": True}))
    # The whole crown platform finishes the run (not only the beacon's middle).
    scene.add("Finish", transform((0, CROWN_TOP + 1.5, 0)), box_collider((7.2, 3.0, 7.2), trigger=True),
              comp("spire::Finish", {"reached": False}))
    del beacon

    # Templates the game copies (hidden; the debris template rests outside the tower).
    scene.add("Explosion Template", transform((0, -5, 0)), hidden(),
              comp("vt::ParticleEmitter", {"rate": 0, "burst": 0, "maxParticles": 400, "lifetimeMin": 0.35,
                                          "lifetimeMax": 1.1, "speedMin": 3.0, "speedMax": 9.0, "spreadDegrees": 180,
                                          "shapeRadius": 0.3, "acceleration": [0, -6, 0], "drag": 1.5,
                                          "startSize": 0.5, "endSize": 0.05, "startColor": [6.0, 2.5, 0.6, 1.0],
                                          "endColor": [1.5, 0.2, 0.05, 0.0], "blend": 0, "emitting": True}),
              light(1, (1.0, 0.55, 0.2), 45.0, 10.0), comp("spire::Template", {"kind": 0}))
    # The shot: a muzzle flash (a short particle burst along the node's +Y and a flash light) and a tracer (a thin
    # glowing rod along its -Z) that flies to the hit point.
    scene.add("Muzzle Flash Template", transform((0, -5, 0)), hidden(),
              comp("vt::ParticleEmitter", {"rate": 0, "burst": 0, "maxParticles": 64, "lifetimeMin": 0.04,
                                          "lifetimeMax": 0.12, "speedMin": 2.0, "speedMax": 6.0, "spreadDegrees": 22,
                                          "shapeRadius": 0.02, "acceleration": [0, 0, 0], "drag": 4.0,
                                          "startSize": 0.09, "endSize": 0.01, "startColor": [8.0, 4.5, 1.2, 1.0],
                                          "endColor": [2.0, 0.5, 0.1, 0.0], "blend": 0, "emitting": True}),
              light(1, (1.0, 0.7, 0.35), 6.0, 4.0), comp("spire::Template", {"kind": 2}))
    scene.add("Tracer Template", transform((0, -5, 0), scale=(0.035, 0.035, 1.4)), hidden(),
              mesh(MESH_CRATE, "Sun", False), comp("spire::Template", {"kind": 3}))
    scene.add("Debris Template", transform((30, 0.16, 30), scale=(0.3, 0.3, 0.3)), hidden(),
              mesh(MESH_CRATE, MAT_STONE), box_collider(), body(2, mass=2.0), comp("spire::Template", {"kind": 1}))
    return targets


def build_actors(scene):
    game = scene.add("Game", comp("spire::Game", {"phase": 0}))
    del game
    player = scene.add("Player", transform((0, 1.0, 8.5)),
                       comp("vt::Collider", {"shape": 2, "size": [1, 1, 1], "radius": 0.4, "height": 1.0,
                                             "offset": [0, 0, 0], "trigger": False}),
                       body(2, mass=80.0, friction=0.0, sleeping=False, continuous=True, gravity=2.0, lock_rotation=True))
    eye = scene.add("Eye", transform((0, 0.7, 0)),
                    comp("vt::Camera", {"fovDegrees": 75, "nearPlane": 0.05, "farPlane": 400, "active": False}),
                    parent=player)
    # Gravity x2 (a snappier fall); jumpSpeed 9.0 keeps the jump about 2.06 m high (v^2 / 2g).
    scene.component(player, comp("spire::Player", {"jumpSpeed": 9.0, "respawn": [0, 1.2, 8.5], "eye": eye,
                                                   "killHeight": -20.0}))
    scene.add("Menu Camera", transform((0, 26, 34)),
              comp("vt::Camera", {"fovDegrees": 55, "nearPlane": 0.1, "farPlane": 400, "active": True}),
              comp("spire::OrbitCamera", {"angle": 0.0, "radius": 34.0, "height": 26.0, "speed": 0.12,
                                          "lookAt": [0, 22, 0]}))


# ---- Assets -----------------------------------------------------------------------------------------------

def write(path, text, mode="w"):
    full = os.path.join(ROOT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, mode) as f:
        f.write(text)


def curve_file(points, closed, samples):
    return json.dumps({"format": "verteron.curve", "version": 1, "kind": "bspline", "degree": 3, "closed": closed,
                       "points": points, "knots": None, "samples": samples, "interpolated": None}, indent=2) + "\n"


def anim_file(duration, tracks):
    return json.dumps({"format": "verteron.animation", "version": 1, "duration": duration, "tracks": tracks},
                      indent=2) + "\n"


def position_track(keys, interpolation="smooth"):
    return {"target": "", "component": "vt::LocalTransform", "field": "position", "interpolation": interpolation,
            "keys": [[t] + [r6(c) for c in p] for t, p in keys]}


class Obj:
    def __init__(self):
        self.lines = ["# Spire shapes (generated by tools/spire/build_spire.py). UVs are in metres: one tile = 2 m.",
                      "mtllib Spire.mtl"]
        self.v = self.vt = self.vn = 0

    def shape(self, name, material, quads):
        """quads: lists of 4 (position, normal, uv) corners, counter-clockwise seen from outside."""
        self.lines.append("o " + name)
        self.lines.append("usemtl " + material)
        for quad in quads:
            # Counter-clockwise seen from the side the normal points to (front faces).
            (p0, n, _), (p1, _, _), (p2, _, _) = quad[0], quad[1], quad[2]
            e1 = [p1[i] - p0[i] for i in range(3)]
            e2 = [p2[i] - p0[i] for i in range(3)]
            face = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
            if sum(face[i] * n[i] for i in range(3)) < 0:
                quad = list(reversed(quad))
            refs = []
            for p, n, uv in quad:
                self.lines.append("v %.5f %.5f %.5f" % tuple(p))
                self.lines.append("vn %.5f %.5f %.5f" % tuple(n))
                self.lines.append("vt %.5f %.5f" % tuple(uv))
                self.v += 1
                self.vt += 1
                self.vn += 1
                refs.append("%d/%d/%d" % (self.v, self.vt, self.vn))
            self.lines.append("f " + " ".join(refs))

    def text(self):
        return "\n".join(self.lines) + "\n"


def ring_quads(r_in, r_out, height, segments, tile, top=True, inner=True):
    quads = []
    for i in range(segments):
        a0 = 2 * math.pi * i / segments
        a1 = 2 * math.pi * (i + 1) / segments
        for radius, outward in ((r_out, True), (r_in, False)):
            if not outward and not inner:
                continue
            c0, s0, c1, s1 = math.cos(a0), math.sin(a0), math.cos(a1), math.sin(a1)
            u0 = radius * a0 / tile
            u1 = radius * a1 / tile
            v1 = height / tile
            n0 = (c0, 0, s0) if outward else (-c0, 0, -s0)
            n1 = (c1, 0, s1) if outward else (-c1, 0, -s1)
            p00 = (radius * c0, 0, radius * s0)
            p10 = (radius * c1, 0, radius * s1)
            p11 = (radius * c1, height, radius * s1)
            p01 = (radius * c0, height, radius * s0)
            if outward:  # counter-clockwise seen from outside: a1 -> a0 at the bottom is clockwise; flip
                quads.append([(p00, n0, (u0, 0)), (p01, n0, (u0, v1)), (p11, n1, (u1, v1)), (p10, n1, (u1, 0))])
            else:
                quads.append([(p00, n0, (u0, 0)), (p10, n1, (u1, 0)), (p11, n1, (u1, v1)), (p01, n0, (u0, v1))])
        if top:
            c0, s0, c1, s1 = math.cos(a0), math.sin(a0), math.cos(a1), math.sin(a1)
            up = (0, 1, 0)
            pts = [(r_in * c0, height, r_in * s0), (r_in * c1, height, r_in * s1), (r_out * c1, height, r_out * s1),
                   (r_out * c0, height, r_out * s0)]
            quads.append([(p, up, (p[0] / tile, p[2] / tile)) for p in reversed(pts)])
    return quads


def box_quads(size, tile):
    hx, hy, hz = (s / 2 for s in size)
    faces = [((1, 0, 0), (0, 0, -1), (0, 1, 0), hx, (size[2], size[1])),
             ((-1, 0, 0), (0, 0, 1), (0, 1, 0), hx, (size[2], size[1])),
             ((0, 1, 0), (1, 0, 0), (0, 0, -1), hy, (size[0], size[2])),
             ((0, -1, 0), (1, 0, 0), (0, 0, 1), hy, (size[0], size[2])),
             ((0, 0, 1), (1, 0, 0), (0, 1, 0), hz, (size[0], size[1])),
             ((0, 0, -1), (-1, 0, 0), (0, 1, 0), hz, (size[0], size[1]))]
    quads = []
    half = {0: hx, 1: hy, 2: hz}
    for n, u, v, d, (w, h) in faces:
        center = [c * d for c in n]
        du = [c * half[i] for i, c in enumerate(u)]
        dv = [c * half[i] for i, c in enumerate(v)]
        corners = []
        for su, sv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            p = [center[i] + su * du[i] + sv * dv[i] for i in range(3)]
            corners.append((p, n, ((su + 1) / 2 * w / tile, (sv + 1) / 2 * h / tile)))
        quads.append(corners)
    return quads


def build_obj():
    obj = Obj()
    obj.shape("Wall", "Brick", ring_quads(WALL_RADIUS, WALL_RADIUS + WALL_THICKNESS, WALL_HEIGHT, 56, 2.0))
    pillar = ring_quads(0.001, PILLAR_RADIUS, PILLAR_HEIGHT, 32, 2.0, top=True, inner=False)
    obj.shape("Pillar", "Stone", pillar)
    obj.shape("Ground", "Paving", box_quads((90, 1, 90), 2.0))
    obj.shape("Cylinder", "Beacon", ring_quads(0.001, 0.5, 1.0, 24, 1.0, top=True, inner=False))
    obj.shape("Crate", "Wood", box_quads((1, 1, 1), 1.0))
    # The cylinder is 0..1 high: centre it (meshes are placed by their origin).
    lines = obj.text().split("\n")
    out = []
    shape = None
    for line in lines:
        if line.startswith("o "):
            shape = line[2:]
        if shape in ("Cylinder",) and line.startswith("v "):
            x, y, z = (float(c) for c in line[2:].split())
            line = "v %.5f %.5f %.5f" % (x, y - 0.5, z)
        out.append(line)
    write(SHAPES.replace("assets/", "assets/") + ".obj", "\n".join(out))
    write(SHAPES + ".mtl", "\n".join([
        "# Spire materials (generated by tools/spire/build_spire.py). Relief: cone step mapping (the default).",
        "newmtl Brick", "Kd 0.62 0.36 0.26", "Ks 0.12 0.10 0.08", "Ns 24",
        "disp -bm 0.05 -s 1 1 1 bricks.png", "",
        "newmtl Stone", "Kd 0.55 0.56 0.6", "Ks 0.1 0.1 0.1", "Ns 16",
        "disp -bm 0.03 -s 1 1 1 bricks.png", "",
        "newmtl Paving", "Kd 0.42 0.4 0.38", "Ks 0.05 0.05 0.05", "Ns 8",
        "disp -bm 0.04 -s 1 1 1 bricks.png", "",
        "newmtl Wood", "Kd 0.55 0.36 0.18", "Ks 0.05 0.04 0.03", "Ns 12", "",
        "newmtl Ledge", "Kd 0.35 0.4 0.5", "Ks 0.2 0.2 0.25", "Ns 48", "",
        "newmtl Beacon", "Kd 1.0 0.8 0.4", "Ke 3.0 2.0 0.8", "Ns 8", ""]))


def png_gray(width, height, pixels):
    raw = b"".join(b"\x00" + bytes(pixels[y * width:(y + 1) * width]) for y in range(height))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def build_bricks():
    """Staggered bricks (2 x 4 per tile) with bevelled edges and mortar grooves; tiles seamlessly."""
    size = 256
    rows, columns = 4.0, 2.0
    pixels = []
    for y in range(size):
        for x in range(size):
            v = (y + 0.5) / size * rows
            row = math.floor(v)
            u = (x + 0.5) / size * columns + (0.0 if row % 2 == 0 else 0.5)
            fu, fv = u - math.floor(u), v - row
            edge = min(min(fu, 1 - fu) * 2.0, min(fv, 1 - fv))
            bevel = max(0.0, min(1.0, (edge - 0.03) / 0.08))
            noise = 0.04 * math.sin((x / size * 2 + row * 0.37) * 2 * math.pi) * math.sin(y / size * 3 * 2 * math.pi)
            pixels.append(int(255 * max(0.0, min(1.0, 0.1 + 0.8 * bevel + noise * bevel))))
    write("assets/shapes/bricks.png", png_gray(size, size, pixels), "wb")


def build_curves():
    # Above the outer part of the stepping stones (radius 6.0 +- 1.2), 1 m over their tops, from the first stone to
    # the last one (it ends before landing 1). A cubic B-spline of points on a circle runs inside it by (2 + cos step) / 3: the control points
    # sit that much further out, so the rail follows the stones' radius.
    radius = 6.85 * 3.0 / (2.0 + math.cos(math.radians(30)))
    handrail = [polar(radius, 120 + 30 * i, 0.9 * (i + 1) + 1.0) for i in range(13)]
    write(CURVE_HANDRAIL, curve_file(handrail, False, 256))
    rail = [polar(4.2 + (0.8 if i % 2 else 0.0), 45 * i, 19.0 + (1.2 if i % 4 == 1 else 0.0)) for i in range(8)]
    write(CURVE_RAIL, curve_file(rail, True, 192))


def build_animations():
    a_deg = 150 + 32 * 4
    a_top = 12.6 + 4.0 - 0.2
    write(ANIM_PLATFORM_A, anim_file(4.0, [position_track([(0.0, polar(8.6, a_deg, a_top)),
                                                           (4.0, polar(5.0, a_deg, a_top))])]))
    b_deg = 150 + 32 * 8
    b_top = 12.6 + 8.0 - 0.2
    write(ANIM_PLATFORM_B, anim_file(3.0, [position_track([(0.0, polar(8.6, b_deg, b_top - 1.4)),
                                                           (3.0, polar(8.6, b_deg, b_top + 0.2))])]))
    write(ANIM_LIFT, anim_file(3.0, [position_track([(0.0, polar(7.6, 337, 26.0)), (3.0, polar(7.6, 337, 31.75))])]))
    base = CROWN_TOP + 1.2
    write(ANIM_BEACON, anim_file(4.0, [position_track([(0.0, (0, base, 0)), (2.0, (0, base + 0.4, 0)),
                                                       (4.0, (0, base, 0))])]))


def main():
    scene = Scene()
    build_level(scene)
    build_actors(scene)
    build_ui(scene)
    write("scenes/main.vtscene", json.dumps(scene.json(), indent=1) + "\n")
    build_obj()
    build_bricks()
    build_curves()
    build_animations()
    print("Spire: %d entities written to %s" % (len(scene.entities), os.path.normpath(ROOT)))


if __name__ == "__main__":
    main()
