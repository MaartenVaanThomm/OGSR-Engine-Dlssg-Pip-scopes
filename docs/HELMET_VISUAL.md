# The helmet on the actor in third person, and the free camera

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. The game never showed the helmet the actor wears: a helmet is only an item, the models of the outfits have a bare head.

## Free camera

`cam_3` ("Third-person view, free camera" in the key settings) is back. The mouse turns only the camera, the actor keeps his direction and walks along it; the wheel moves the camera in and out, as in `cam_2`. The limits are in `[actor_free_cam]` of `system.ltx` (0.4 to 10 m in the original). OGSR had left this camera only for the death of the actor. Leaving it for the first person turns the actor to where the camera looked.

## Helmets

`configs\helmet_visual.ltx` says how each helmet is worn. Without this file nothing changes. `CActor::UpdateHelmetVisual` makes the models again when the helmet or the model of the actor changes, `CActor::renderable_Render` draws them, so they cast shadows too. In first person the actor is drawn only into the shadow maps (`CHUDManager::Render_Actor_Shadow`), with his helmet. The renderer does not calculate bones there, so `CActor::UpdateCL` does it for these models every frame.

```
[actor_visual]                       ; a suit with a helmet of its own: the whole model of the actor
exo_outfit = actors\stalker_neutral\stalker_neutral_4.ogf

[helm_hardhat]
visual   = dynamics\outfit\helm_hardhat
position = 0.0197, -0.0001, -0.0481  ; on bip01_head: x up, y to the side, z forward
rotation = 27.683, 0.287, 89.849     ; heading, pitch, bank in degrees
collar   = dynamics\outfit\golf\low_ ; optional, the name of the actor's model is added
dressed  = dynamics\outfit\dressed\  ; optional, the name of the actor's model is added

[head]                               ; model of the actor = shift x, y, z of his head and its size
stalker_hero_military = 0.0119, 0.0002, 0.0185, 1.0
```

- The ground models of the helmets are the same meshes as on the heads of the stalkers. Their place on the bone was worked out by matching the texture coordinates of the two (0 to 2 mm of error), then moved a little, because the stalkers have no hair under the helmet and the actor does.
- The models of the outfits share one head, but it sits up to 25 mm away and is 5 % smaller to 6 % larger from one outfit to another. `[head]` holds these differences against `stalker_hero_stalker_1`.
- The collar is a skinned mesh with the skeleton of the actor. It takes his bones after its own were calculated (`WornBones`), so it bends with the neck. It is made for each model of the actor; when there is none, only the helmet is drawn.
- `dressed` is a model of the whole actor with the helmet on, for example with the hood pulled up over a gas mask. When there is one for his model, it is drawn in place of it, without the helmet and the collar, and takes his bones like the collar. The actor keeps his own visual, so saves, hits and the ragdoll do not see it.
- The resistances in the user data of a stalker's model are read only by `CAI_Stalker`, so a model from `[actor_visual]` does not change what the actor withstands.
