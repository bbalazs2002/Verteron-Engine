# Building a game

The building blocks of a scene. Everything here is a component on an entity: the **Create** menu makes ready
entities, and the Details panel adds single components. Game code reaches the same components through the
[SDK](sdk.md).

## Shapes, models and lights

- *Create* has basic shapes, groups and the models of your project (OBJ).
- Lights are directional, point, spot or ambient. Directional, spot and point lights can cast shadows.
- A scene needs a **camera** for the game: *Create > Camera* makes one where you are looking from.
- Materials can have a height map: the surface then shows real depth (relief mapping) without more triangles.

## Curves and surfaces

![A curve selected in the editor, with its control points](../../server/public/img/editor-curve.webp)

*Create > Curve* and *Create > Surface* make Bézier and B-spline shapes. Select one and drag its control points
in the Viewport. Curves are useful for more than drawing:

- **Curve Sweep** builds a road, rail or tube along the curve;
- **Path Follower** moves an entity along it at a constant speed.

## Physics

*Create > Physics* makes ready bodies. By hand, add two components:

- **Rigid Body:** static (never moves), kinematic (moved by you) or dynamic (moved by the physics). Lock its
  rotation to keep a character upright.
- **Collider:** box, sphere or capsule. A *trigger* reports contacts but does not block.

Gravity and global forces belong to the scene and are set in *Window > Physics*. The simulation is made by
[Jolt Physics](https://github.com/jrouwe/JoltPhysics).

## Animation

*Window > Animation* animates the fields of components with keyframes: position, rotation, colours and others.
Select an entity, choose **Animate**, set the time, and key a value. Clips are `.vtanim` files played by an
**Animator** component: once, looped or back and forth. Skeletal animation is not supported yet.

## Particles

*Create > Particle emitter* makes a GPU particle effect. Set the rate or a single burst, lifetime, speed,
cone, sizes, colours and blending in Details. A selected emitter previews in the Viewport.

## Game UI

*Create > UI* makes panels, texts, buttons and sliders, drawn by the engine over the scene. Positions are in UI
pixels on a screen 1080 tall, so the layout fits every window size. Game code reads `clicked` of a button and
`value` of a slider. *View > Game UI* shows or hides it while you edit.

## Input

*Window > Input* lists the actions of the project, such as "Jump" or "Move X". An action is a **button** or an
**axis** and can have several keys, mouse buttons or mouse movements. Game code asks for an action by its name,
so you can change the keys without changing the code. The panel shows where the code uses each action, and
lists the names the code asks for that do not exist yet. Touch and gamepads are not supported yet.
