# Future project — Unreal Asset & Level Import

**Status: a future project, not scheduled (the user, 2026-12-26).** It was Phase 36. It takes the next phase number when it is scheduled, and its plan, `PLAN.md`'s roadmap and
the references to it are updated then. Phase numbers below that name another phase are those phases' own.

Revised against the engine on 2026-12-26.

**Depends on:** built already: Phase 22 (asset pipeline and glTF import), Phase 17 (ECS), Phase 25 (physics), Phase 26 (audio), Phase 28 (sky, terrain, instances), Phase 30 (navigation), Phase 31 (particles), Phase 35 (shadows). Not a
dependency: the editor (future), which would make imported content editable.
**Goal:** load geometry, textures, materials, animation and level layout authored in a real Unreal Engine project into this engine, without Epic's editor tools and without cooked game formats. The offline import tool links a DLL built from
Unreal's own source to parse (root `PLAN.md` assumption #6); that dependency stays in this tool.
**Definition of done:** pointed at a real, unmodified UE 5.3+ project's `Content/` folder, the tool mints engine assets for its static and skeletal meshes, textures, materials (best effort), animations and at least one level, which load, render and
collide correctly in this engine; everything it could not bring over is listed by name.

## BLOCKING — Epic UE EULA review (before any other work)

Root `PLAN.md` assumption #6: Unreal's source is under Epic's UE EULA, a source-available licence with its own rules on use and redistribution, and this project builds a competing engine. Read the terms and get an explicit go or no-go from the user
before writing any code here, the DLL build spike included.

## What the engine already gives the importer

| Unreal | Engine | Notes |
|---|---|---|
| Static and skeletal mesh | `MESH` (`BuildMeshBlob`) | packed or full layout, vertex colours, skin, up to 64 morph targets, 8 LODs, 64 material slots |
| Skeleton, `UAnimSequence` | `SKEL`, `ANIM` | 256 joints, 4 influences a vertex, 256 tracks |
| `UTexture2D`, cube | `TEXR` through `MintTextureFromPixels` | the mint makes mips and BC1/4/5/7 itself; up to 16384 |
| Material, material instance | `MATL` on the built-in G-buffer templates | base colour, normal, metallic-roughness, occlusion, emissive, alpha test, alpha blend, two-sided, unlit |
| Level actors | `LEVL` | transforms in doubles, parents, names, includes, mesh and material slots, lights, camera, skeleton and clip, rigid bodies and static colliders, particle emitters, navigation |
| Collision | `MCOL`, `HULL`, box, sphere, capsule | |
| Sound wave | `ACLP` | |
| Sky light, sky | cube map and sky settings | a program's setting, not a level component |

`engine/asset_import` (the glTF importer) is the model and supplies most of the machinery: blobs built in memory, `IdSource` and `ImportManifest` (a re-import keeps ids), `ImportIntoBackend`, limits, an error naming the source object, warnings
for what was dropped. The Unreal tool writes through the same blob builders and behaves the same way; move what both need into a shared place rather than copying it. `engine/unreal_import/` is an empty placeholder: the importer is a tool, so it
belongs under `tools/`, and no engine module may depend on it (add it to `asset_boundary_check`).

## What the engine lacks (decide each: build it, or report it as not imported)

- **A level cannot hold terrain, instanced meshes or sound sources.** `scene::Terrain`, `scene::InstancedMesh` and `audio::AudioSource` are not stored components (they hold shared pointers). The data formats exist (`HGHT`, `INST`, `ITRE`,
  `ACLP`), so Landscape, foliage and ambient sounds each need a stored component that names the asset. This is new engine work this project has to do, or those actors are left out.
- **Material graphs.** Materials name built-in templates; shaders are compiled offline and no asset brings its own. A graph is reduced to the template's inputs. Translating graphs to Slang would be a separate decision.
- **Material slot overrides** in a level stop at 16; a mesh has 64.
- **Lights:** directional, point and spot only. No rect lights, IES profiles or baked lighting.
- **No decals, post-process volumes (beyond tonemap and anti-aliasing), reflection captures, volumetric fog, sequencer.**
- **Limits:** a skeleton above 256 joints (MetaHuman) or more than 4 influences is reported (the extra influences dropped with a warning, as glTF does), never silently truncated.

## Things the first plan had wrong

- **Textures:** an uncooked project holds source art, not GPU-compressed platform data, which the editor derives. The importer reads the source pixels and lets our minter compress them.
- **Space:** Unreal is left-handed, Z up, in centimetres; the engine is right-handed, Y up, in metres. One conversion, applied to positions, normals, tangents, winding, joint transforms, clips, collision and lights, with a test per kind.
- **Light units** differ too; the glTF importer's intensity scale settings are the precedent.

## Still hard

- **A headless UE DLL.** The smallest module set that loads packages (`Core`, `CoreUObject`, parts of `Engine` and `AssetRegistry`) without the renderer or editor. Its size and feasibility are unknown until tried: a spike.
- **Versions.** Whether one build covers 5.3 and later is unknown until real projects are tried.
- **Mapping** `UStaticMesh`, `UTexture2D`, `UMaterial` and `UWorld` data to ours. UE 5 levels may keep each actor in its own file (World Partition); Nanite meshes need their fallback or source data. Check both against real projects.

## Sub-tracks (day files are written when the project is scheduled)

0. EULA review, then the DLL spike on one real sample project.
1. The tool: DLL embedding, package loading, the shared import machinery, the space conversion, the report of what was skipped.
2. Static meshes with their LODs, material slots and collision.
3. Textures.
4. Materials.
5. Skeletal meshes, skeletons, morph targets and animation.
6. Levels: actors, hierarchy, lights, cameras, streaming sublevels as includes.
7. The engine gaps chosen above: stored components for terrain, instances and sounds; then Landscape, foliage and ambient sounds.
8. Sounds and Niagara: waves mint directly; Niagara has no translation to our particle description worth promising and is reported.

## Decisions for the user

- **DLL or export from Unreal.** Assumption #6 (the tool links a UE-built DLL, no Epic editor) stands. The alternative worth weighing in the EULA review is to have the project's owner export from Unreal (to glTF, which we import today). It
  removes the linking question and most of sub-track 1, and gives up "without Epic's tools". It does not cover Blueprints. Check what Unreal's exporter really carries before counting on it.
- Which of the engine gaps are part of this project.
- The sample project(s) to build against (the user's choice).

## Notes

- Uncooked, editor-format projects only (root `PLAN.md` assumption #5); UE 5.3+ (assumption #7).
- Imported output is blobs, while the editor design edits `.src` sources. If both are built, decide whether the importer writes sources.
