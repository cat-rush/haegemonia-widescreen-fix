# Haegemonia — decompilation reference

Use this index to go from a symptom or log address to the relevant game routine, object fields and [working hook](hghook.c). Search for the six hex digits after any leading zeroes: `FUN_0047523a` → `47523A`.

[Coordinates](#address-conventions) · [Display](#display-and-device) · [Draw owners](#draw-owners) · [Fonts](#text-and-fonts) · [Input](#input-and-widgets) · [Map](#starmap-and-tech-tree) · [Scenes](#scenes-and-messages) · [Flares](#flare-occlusion) · [Camera](#camera) · [Audio and effects](#sound-and-effects) · [AI](#scenario-and-ai) · [Files](#maps-and-scripts)

## Address conventions

**Steam LOI `Game.exe`, PE i386.** On 2026-12-13 the workspace and installed executable shared SHA-256 `54E0F8F7571E04E4793A4496E437C1D1E51066D98B0366EBDA384C695843CD52`. This identifies the local baseline, not every historical capture. Recheck the target before carrying findings to another build.

- Unless labeled otherwise, addresses are hexadecimal **virtual addresses (VA)** in the Steam image. Preferred base `0x400000`; `RVA = VA − 0x400000`. Example: `RVA 0x4728E` → `VA 0x44728E`. A file offset is a separate coordinate. `+0x…` is a byte offset within an object; vtable slots are decimal and zero-based.
- `Game.exe` section starts: `.text 0x401000`, `.rdata 0xB2E000`, `.data 0xC04000`, `.data1 0xC6E000`, `.rsrc 0xC6F000`. The `0x873000` in `patch_occ_compute` is an image **size** check. Pointers in game structures are 32-bit. `[x]` means dereference.
- `g_crash_filter` prints an address and subtracts `0x400000` for its RVA field. Check which module owns the address first. `worker` and `DllMain` show when code is installed; a helper definition alone is insufficient. Some sites are retried during startup. The on-disk image, a running game and a captured memory dump can differ.
- **Source** = behavior or constants in the working hook; runtime installation can be conditional. **RE** = analysis or observation from the linked notes/reports; names are descriptive. **Open** = unresolved or conflicting evidence. These entries summarize existing work; they are not a fresh decompilation of every routine.

## Display and device

**Release 1.1, static dependency:** `worker` loads `d3d8.dll`. The bundled d3d8to9 v1.16.0 imports `Direct3DCreate9` from `d3d9.dll` (PE import table). The removed dgVoodoo set included **both** `D3D8.dll` and `D3D9.dll`. Copying only the payload leaves the latter active. [Setup](assets/release-1.1/Setup.ps1) backs up and removes the conflicting local D3D9 wrapper. See previous rendering comparison.

**Source:** `design_width_override`, `patch_mode_caps`, `my_Direct3DCreate8`, `my_CreateDevice`, `my_SetTransform`. [Display calculations](hghook.c#L1563-L1617) · [Device slots](hghook.c#L598-L640)

| VA / interface | Meaning |
| --- | --- |
| `0xC5127C`, `0xC51280`, `0xC51284` | Screen width, height, pixel format (format from flare RE). |
| `0xC0A790`, `0xC0A794` | Design width and height. Base layout 800×600; widescreen width becomes `600 × W/H`. |
| `0xB316D4`, `0xB316D0`, `0xB3A848` | Layout width, height, center X. The mod updates width and center. |
| `0x447AD3` | RE mode list builder. `patch_mode_caps`: caps `0x447B66`, `0x447B73`; aspect filter `0x447BCF`. |
| `IDirect3D8` | Hook slots 6/7 enumerate modes, 15 creates the device. |
| `IDirect3DDevice8` | Steam v90 hooks slots 37 SetTransform, 63 SetTextureStageState (D3D9 loaded), 70 DrawIndexedPrimitive. Slot 79 SetVertexShaderConstant is called directly. Slot 41 GetViewport writes **six** DWORDs including MinZ/MaxZ. |

At `W/H > 1.34`, `scale = H/600`, `g_shift = (W − 800 × scale)/2` **pixels**, `g_pick_shift = g_shift/scale` **design units**. At 1920×1080 these are 240 px and 133.33 units. Right anchoring uses twice the center shift. A visual correction and a pick correction use opposite directions.

**RE:** `0xC59C4C` device reference, `0x4BBF63` aspect getter, `0xC512D0` line scratch matrix. The wrapper analysis describes a separate `d3d8.dll` image. Its reported CreateDevice slot 16 conflicts with the root hook's 15; use the actual interface and build when comparing. The old device table also mislabels D3D8 slot 63 (SetTextureStageState). Keep D3D9 diagnostics separate.

## Draw owners

**Source:** `patch_quad_traces`, `walk_owner_ret`, `walk_owner_chain`. The draw functions receive screen pixels. The immediate caller identifies a draw path; the higher-level owner identifies the UI element. `walk_owner_ret` returns a **VA**, skipping `0x438670–0x4398D0`, `0x44EC00–0x44F800` and `0x4EF000–0x4F3000`. [Stack walk](hghook.c#L1648-L1695) · Historical owner traces

| Draw entry (VA) | Caller / return fingerprint | Interpretation |
| --- | --- | --- |
| `0x4471F6` | RE stride `0x14` | Plain quads, strips and two-vertex lines. |
| `0x44728E` | RVA `0x38670–0x398D0` | Indexed quads, RE stride `0x1C`; text queue. RVA `0x3864F` is a reported exception. |
| `0x44728E` | RVA `0x4ECD6–0x4F22A`, return RVA `0x4EF9E` | Glyph/icon builder `0x44ECD6`. Higher return VAs: cursor `0x43520F`, scrollbar `0x53137D`, map `0x780B24`, `0x782DF9`. |
| `0x44728E` | Return RVA `0x4F2D4` | Second icon builder `0x44EFAC`; see also `0x44F648`. Slider return `0x53140F`. |

**Owner lookup** (VA unless marked RVA; ranges identify candidates, not unconditional shifts):

| Screen / element | Distinguishing frames and exceptions |
| --- | --- |
| Main menu | RE `0x690C9B` menu text, `0x69E24E` strategic dispatcher, `0x6C3B4D` strip renderer. Historical RVAs `0x153ACA` menu items, `0x120D6E` / `0x120E57` settings. |
| Version suffix | RE return VA `0x7D4870` = RVA `0x3D4870`. [v90 capture](hghook.c#L3195-L3257) compares `owner` directly with the RVA although the walker returns a VA. The v91 branch compares VAs (Hgm `0x7C7AFA`). Position near design `(646,582)` and leading `Ver` glyphs identify the batch even when the owner walk fails. |
| Loading / quit | `0x717243` init, `0x717BA5` frame. Bar RVAs `0x317F05`, `0x317F7B`; label RVAs `0x317AA7`, `0x317FFD`, `0x318430`, `0x3184C4`, `0x31856B`. Quit `0x7A5C71`, fade RVAs `0x3A5F85`, `0x3A5FE7`. |
| Empire / planet | Right-anchored `0x77AE14–0x77D5A2`, text `0x77D5A3`; planet icons `0x74D20C–0x750E80`. Text owners `0x536A0F–0x5374F3` also serve messages. Planet bars RVA `0xEBDBB` share a draw signature with world sprites; check the chain. |
| Squad HUD | `0x77EFC8–0x780C82`; Max labels `0x77FB2D`, `0x77FB87`, `0x77FBE1` have a separate nudge. RE ship names `0x77F162`, production icon `0x77F3CC`, class return `0x77F400`. HUD global `0xC68274`, getter `0x76BB6E`. |
| Top-left hover name | Steam `1.1-v88-diag`: `0x77498E` references `EntityName` (`0xC2D0C8`), stored at HUD `+0x48` by `0x7749BE`. REA `0x79D25B` positions its centered 100-unit box at projected `(x−50,y+13)` via `0x53DA70`. Hover callers. `0x536A2D` saves widget ECX at `[EBP−0xD0]`. [Text hook](hghook.c#L3010-L3023) uses `walk_owner_ret`'s caller frame at return `0x536CDC` or `0x5374C8` to skip centering for that exact widget. Player verified in-game. |
| Lines / bars | `0x711C0A` draws via `0x711D46`. Progress `0x712755–0x712984` excludes map; stats `0x712C5E–0x712DA6` right-anchor. Bottom-right stripe owner RVAs `0x2C4A2C`, `0x2C4A50`. |
| Setup | `0x7CE33C–0x7CEF09` player rows, `0x7C3968–0x7C4D7A` settings/AI. `0x71A9E0–0x71AAA9` draws both the thin setup border and map plates. |
| RE time / status | `0x71092A` mission time, call `0x710B3F`, return `0x710B44`; `0x719F0A` HUD text. Job strings `0xC327E8` time, `0xC286E0` / `0xC28730` menu pause/speed, `0xC2D974` / `0xC2D9C4` squad pause. |

## Text and fonts

**Source (1.1):** `ver_suffix_glyphs` reuses the game's version font and draw arguments for a second `0x44728E` batch. The [glyph buffer](hghook.c#L1968-L2046) is sized from `g_menu_suffix` (four vertices per ASCII character), highlights `HG_BUILD_ID` and fits the X coordinates to the remaining screen width. `g_suffix_draw` prevents recursive processing. The log and menu use the same compile-time ID.

**RE:** Font format and layout · [Font tool](tools/font/src/chrtool_chr.c). Text funnel `0x4EF060`, layout `0x4F014E`, text system `0x4F0A57`, queue `0x438670`. `0x437BB4` is a non-queue caret path; EditField ctor `0x5060FF`, vtable `0xB3179C`, draw `0x5074C9–0x507CF7`.

- `0xC65D10` → current text object. Origin `+0x24/+0x28`; font vector `+0x08/+0x0C`, stride `0x14`; font via `[wrapper+4]`. `0xB2E418` is shared with the picker; `0xB30F40` controls space advance.
- Font factory `0x439580`, loader `0x435DA3`, record loop `0x436C4D`, metric refresh `0x4390FD`. Font: image W/H `+0x18/+0x1C`, scaled metrics `+0x20/+0x24`, quad height `+0x30`, first character `+0x34`, cell H `+0x38`, count `+0x3C`, cell W `+0x40`, glyph table `+0x4C`.
- `.chr` starts `INFO`; names precede cell W/H, first character and count. Each 10-byte record has five `u16` values: **atlas page**, u0, v0, u1, v1. Runtime records use stride `0x14` with normalized UVs. Keep design metrics separate from atlas pixels.

**Source:** `font_metrics_scan`, `patch_rowh_sites`. `0x4F21C2` returns pixel height; row compensation converts to design pitch. The 18 call sites are `0x500E8D`, `0x500ECB`, `0x506EE4`, `0x507EF3`, `0x507F28`, `0x517FDE`, `0x51FAD0`, `0x520C0F`, `0x521581`, `0x522006`, `0x529DE4`, `0x52D9D7`, `0x52DA15`, `0x718819`, `0x73EEB3`, `0x75E452`, `0x75C69D`, `0x7CEE6B`.

## Input and widgets

**Source:** `patch_pick_sites`, `row_is_tr`, `patch_slide_click`, `patch_setrect_sites`, `patch_popup_clamp`. [Picker notes](hghook.c#L23-L51) · Object layouts

| VA | Role |
| --- | --- |
| `0xC68030`, `0xC68034` | Design mouse X/Y. RE `0xC68064` screen object's `+8` was 1 on multiple screens; unreliable discriminator. |
| `0x551CA5` | Strip picker. Calls `0x54F035` and `0x53572B`. Box test `0x6CC5D5`, call `0x6CDA1F`. |
| `0x44864E` | Renderer SetRect; sites `0x43CFF9`, `0x4474A2`, `0x517996`, `0x5208EE`, `0x7DDF79`. |
| `0x50DB50` | RE slider draw; thumb `0x50DCF2`. Event handler `0x50E183`, click `0x50E3CE` → `0x50E3D4`. Scrollbar `0x5311B4–0x5317D5`, events `0x52B36C`. |
| `0x50F465` | RE widget icons; returns `0x50F58D`, `0x50F5E7`. Generic update `0x54E90F`, draw `0x5400CF`. |
| `0x553274–0x553C20` | Tooltip builder. Check higher frames too: text and box already use the full design area. RE mouse update `0x53975A`. |

**Strip layout (RE):** `[this+0x30] + row × 0x18`, first index `+0`, list `+8`; each packed entry has low span index and high next index. Span table `[[this+0x38]+4]`, stride 8, `{u16 min, u16 max, u32 id}`. Picker and callers use half-open spans; a miss returns −1 and `0x54F002` returns no widget.

**Steam LOI `1.1-v89-diag` (player verified):** `Inf/Prism/Starmap.inf` defines Background over the full 800×600, Info at `(523,5,271,89)`. Captured rows show Background on both sides of Info. The old X=2000 sentinel lost Background commands. Both sites now share `pick_expand_a` and [pick_top_x](hghook.c#L3822-L3831): subtract twice `g_pick_shift` for the right panel; to its left keep world scaling for the `5..80` system column and cap hits that would enter Info at 522. Only the picker argument changes.

**Popups (RE):** `0x52388F` ctor, size `0xE8`, vtable `0xB31A14`; open `0x526CE8`, AutoWidth `0x525BF5`, height `0x525CD9`, clamp `0x525D66`, render `0x525E9E`, clamp call `0x525F18`. Width `+0x7C`, open `+0x80`, X/Y `+0x88/+0x8C`, H `+0x90`, items `+0xA4/+0xA8`, AutoWidth `+0xE3`. The shared bounds `0xB31A54/0xB31A50` are 790/590. Row renderer `0x52A0E0` returns `0x52A188/0x52A1FD` already follow the object X. `0x536CDC` also appears in planet and setup text; popup bounds alone misclassify it. [Source exceptions](hghook.c#L3072-L3087)

## Starmap and tech tree

- **Source:** `patch_grid_fns`: unbounded mark `0x77ED6A`, bounded mark `0x77EDDE`, check `0x77EE70`. The [map owner check](hghook.c#L3047-L3050) uses `0x780FA1–0x787958` inclusive. Grid disassembly
- **RE:** original grid `map+0x1140`, 800×600 bytes, stride 600; re-placement counter `+0x1124`, label X/Y `+0x94/+0x98`. Calls `0x78438E`, `0x78457B`, `0x7843E6`, `0x7845B5`, `0x782F34`. Spiral radius `0xB39900`, step `0xB2E570`, angle `0xB30AB0`, wrap `0xB3AD78`; plate height `0xB3AB78`.
- **Source:** research owner `0x75BFA3–0x75D517`, caller `0x541EF1`. Tech tree `0x7D527C–0x7DF406`, `patch_techhit` at `0x7D7CB5` targeting the hover path through `0x9E15BC`. **RE:** open `0x714237`, factory `0x7D51A0`, ctor `0x7D9E89`, nodes `0x7D8FB4`, edges `0x7DB62B`. Screen owners

## Scenes and messages

**Source:** `patch_scene_hook`, `msg_strip_get`, `my_ReadFile`, `my_SetTransform`. Scene RE · [Message picking](hghook.c#L3695-L3704)

- `0x47523A` scene renderer. RE `ECX` = scene, camera `[scene+0x40]` with view `+0x60`, projection `+0x164`; model slot `scene+0x7C`. Scene widget `0x52F0FF`, calls `0x52F118/0x52F15C`.
- `0xC6818C` → message screen. RE ctor `0x71D214`, size `0x110`, vtable `0xB3AB9C`; model `+0xD8`, OK/Accept/Decline `+0xDC/+0xE0/+0xE4`, current message `+0xE8`. Pick strip `[[msg+8]+0x38]`. Moving the widget AREA did not move the hit test. `patch_action_hooks` is a no-op; former handler entries `0x722DD8/0x723378/0x7234A1` caused a crash.
- **RE:** BMOD loader vtable `0xB2F664`: MESH `0x48CF81`, MBOX `0x48BE3D`, BLST `0x48C5CA`, OBST `0x48CC8A`. Corner assets and draw-time matrix compensation interact. Static moon slots first seen during the planet row or its grace interval are excluded from compensation.
- **RE:** getter `0x71D0D1` allocates the screen. Queue selection writes `[[0xC6818C]+0xE8]` **before** `0x720F31`. The old proxy instead reads `0xC68274`, the HUD pointer. Its v18 `MSGFLAG`/Present experiment cannot establish the timing of the flash.

### Background stars (Steam LOI, 1.1-v87-diag)

- **Static RE (VAs):** pass `0x4CB68E` calls `0x4CA305` per texture layer. It binds via `0x43ED9B`, sets TexCoordIndex (state 11) directly via `0x43B716` and TextureTransformFlags (24) via `0x43B592` (cache `0xC50DD8`, 29 DWORDs per stage, written before device call). `0x447176` changes vertex shader/FVF and invalidates render/stage caches via `0x447889/0x44798E` on crossing `0xFFFF`. REA evidence: archived trace, archived trace, archived trace, archived trace.
- **Installed assets:** `GFX/SpaceEntity/Backgrnd_01` through `_13` use `backgroundsphere.BMOD` VERT `0x212`, 40 bytes per vertex. `star_subset` records the four top-detail FSEC ranges including `_12`'s variant. `Shaders/Materials/starfield.mat` decoded by InfTool: unlit, UV0 clamped, UV1 wrapped, stage 1 ColorOp 18. `GFX/Textures/Star-Loop.dds` header is **1024² DXT3**, so the old `is_starloop_tex` 256² DXT1 check misses it. `d3d9proxy.c`'s `fix82` logs D3D9 DrawIndexedPrimitive args in reverse (a1 start index, a2 vertex count, a3 min, a4 base, a5 primitive type, a6 device); slot 89 is SetFVF. `0x112` draws lack UV1.
- **Source:** [install_star_uv / star_draw](hghook.c#L482-L577) use a VS 1.1 passthrough for both UV sets with current world × view × projection, restoring c0–c3 and FVF. Bound by mesh ranges, FVF and ColorOp, independent of message timing. Keep the sign material split; global transform changes broke atmospheres.
- **Steam v90 (source and wrapper test):** removed `star_trace`. The v18 proxy logged `TCI FIX` in the v89 session, contradicting the earlier dormant-gate assumption. [set_stage_state](hghook.c#L578-L620) preserves its paired rule at D3D8 slot 63: only stage 1 index `0x30000` followed by COUNT2 becomes index 1 and disabled transform. The standalone wrapper test also checked the camera-normal negative control. No capture proxy required for this rule.
- **Verified in-game (2026-12-13):** player confirmed the campaign blink resolved on `1.1-v87-diag`. `star_trace` logged 19 message-open histories with `hr=00000000`, stable projection and stage 1 TCI/TTF `1/0`. The wrapper test reproduces a forced half-scale transform; the original transient's exact cause remains unproven.

## Flare occlusion

**Source (v90):** `worker` always calls `patch_occ_compute` at startup and on retries. The image and byte checks still guard `occ_compute_stub`; no INI key controls it. [Source explanation](hghook.c#L1-L23) · Steam/GOG comparison

| Stage | Steam VA / data |
| --- | --- |
| Collect `0x4A2EE5` | Enabled `obj+0x23C`. Projected `{x,y,z,w,color}` at `0xC5AC60`, stride `0x14`; `{flag,obj}` at `0xC5AC70`, stride 8; count `0xC5AC78`. |
| Reset `0x4A3428`, compute `0x440226` | Soft buffer `0xC50134`, pitch `0xC50130`. The format `0x15/0x16` path at `0x440525` lacked the `0xF8F8F8` marker test and erase; restored loop continues at `0x440648`. |
| Apply `0x4A32E1` | Visibility `obj+0x23D`. RE `0x4A1EA4` propagates to child layers. Ghosts should follow source visibility. |

**GOG 1.07 `Hgm.exe` only (RE):** collect `0x4A2C73`, compute `0x440564`, apply `0x4A3062`; tables `0xC44360/0xC44370`, buffer `0xC39834`, pitch `0xC39830`, dimensions/format `0xC3A97C/0xC3A980/0xC3A984`. Use this as a behavioral comparison.

## Camera

**Source:** `patch_rotation_sens_entry`, `patch_rotation_smooth`. Camera field map

- Mouse handler `0x78FB7E` resumes `0x78FB87`. Camera `[battle+0x54]`, anchors `+0x90/+0x94`; `battle+0x7647C` marks zoom mode. Mouse driver getter `0x4F42FB`, RE setter `0x4F4295`, singleton `0xC65D54`, X/Y `+0x2C/+0x30`.
- Pitch `0x790052` → `0x65E00C`; rotate `0x7900BA` → `0x65DE73`. RE zoom `0x78FFF3` → `0x65DDB4`. Sensitivity changes drag distance; boost changes approach speed.
- **RE:** current distance/rotation/pitch `+0x98/+0x9C/+0xA0`. Target/flag/speed triples start at `+0xBC/+0xC8/+0xD4` respectively. Animator `0x65B0E2`, position `0x65BE76`, view rebuild `0x65D1DB`, variable registry `0x65FF59`.

## Sound and effects

**Source:** `patch_sound_fix`, `sfx_teardown_site`, `sfx_notify_site_ignorable`, `patch_effect_guard`. Sound decompile · [Effect check](hghook.c#L1209-L1229)

| VA | Meaning |
| --- | --- |
| `0x58917E`, `0x589239`, `0x589275`, `0x5892C7` | Init calls to `0x581D27`; disabled flag `0xC66FA0`, init exit `0x5892D7`. Retry `0x58921B`, continuation `0x58923E`. |
| `0x582D3F` | Runtime fatal call to `0x582DCD`. SoundFix logs caller **RVA**. |
| `0x57DAF3`, `0x57DB27`, `0x57DC31` | Teardown/pause return VAs. The source matches these by site; `0x589E59` additionally requires HRESULT `0x88780032`. |
| `0x5CACD8` | Effect event dispatch via vtable byte offset `+0xEC`; `sfx_guard_obj` checks array `+0x34` and count `+0x14` for stale state. |

## Scenario and AI

**Steam only:** start at `patch_ai_qol` and `[QoL] QoLFeaturesEnabled`. [Source inventory](hghook.c#L4971-L4984) · Event handler report · Scenario research

**Data model.** `0xC68604` → row list, vector base `+8`, count `+0x10`, stride `0x1FC`. RE static rows come from `0xC66E98` separately. A row has name `+8`, flag `+0x88`, empire slot `+0x8C`, team `+0x90`, race `+0x94`, AI ID `+0x98`, active `+0x9C`. The loop count `+0x1CC` differs from the screen selection count `+0xAB8`. Three legacy arrays begin `+0x1D4/+0x1E0/+0x1EC`. Screen `+0xAB0/+0xAB4` selects map configuration; `+0xABC` is click selection.

| Source path | Sites and continuations (VA) |
| --- | --- |
| Rebuild / row construction | `0x7D1EF2` → `0x7D1EF7` invalidates preserved edits; `0x7CC609` → `0x7CC65D` builds from map slots. `0x7CC75E`, `0x7CC765` govern removal through 8, body `0x7CC76B`, exit `0x7CC820`. |
| Header / bounds | `0x7CC9B2` → `0x7CC9BC`; `0x7C3C99` copies selected row directly to `0x7C3CF9`, skipping `0x7C3CBB` and `0x7C3CDD` on that path. `0x7C3CD7` is a clamp continuation. |
| Row edits | `0x7BEB90` → `0x7BEB97`; bounds pairs `0x7BE8E4→0x7BE8EE`, `0x7BE906→0x7BE910`, `0x7BE93A→0x7BE946`, `0x7BE965→0x7BE971`, `0x7BE993→0x7BE99F`, `0x7BE9F1→0x7BE9FD`. |
| Selection | `0x7C4711` table render, `0x7C49BA` auto-select, `0x7C4A3F` → `0x7C4A4F` highlight by click position. |
| Slot claims | Reserve `0x7BE194` → `0x7BE19E`, count `0x7BE415` → `0x7BE421`, legacy array cap `0x7BE37D` → `0x7BE383` or `0x7BE3E9`. |
| Launch | `0x7BF88D` start condition; `0x7C8347` → `0x7C83D1` marks a matching vector row with nonnegative AI ID. `mark_empire_if_ai` uses `0x6676EF`, `[empire+0x30]`, and logger `0x42A8AC` with `0xC4FEC8`. v90 removed the unused `patch_gamelog_hook` capture. |
| Campaign | `patch_campaign_aiarm` handles **both** type `0x939090` → `0x939096` and mode `0x938FC8` → `0x938FCE` despite the older single-site comment. `is_kariak_marker` reads `[ctrl+0x2C]`, empire flag `+0x34`, and `8/1/5` at `+0x13C/+0x140/+0x144`. [Implementation](hghook.c#L4882-L4969) |

**RE lookup:** Row and launch details

- `0x7ACE1B` screen builder, `0x54F4EE` widget lookup, `0x7BDA04` popup change (7 count, 9/10/11 team/empire/race), `0x7D30FC` count setter, store `0x7D3129`. `0x7CB3F4` event handler; `0x7BEBF4` ready, `0x7BF616` name Enter.
- Row vtable `0xB3249C`: assign `0x570DB0`, deserialize `0x570220`, serialize `0x5707D0`, reconcile `0x81F880`. List `0x827FB0` count, `0x827FD5` validity, `0x827FF2` copy, `0x828FF4` click to vector index, `0x828312` append, `0x828663` upsert by name, `0x828B49` remove.
- `0x7C5DC6` launch from `0x56B9B0`, `0x667637` empire state check, `0x66154E` battle loader, `0xAC0B30` case-insensitive name comparison. Distinguish the empire slot, AI ID and clicked position when debugging a human becoming AI.

## Maps and scripts

**Tool observation:** [InfTool](tools/inf/src/inftool.c) `check` reads the installed binary Friends level and its decoded text copy (417 sections, 2,605 items each). It rejects the root `Start.inf.mod` with `expected '['`; this alone does not establish a game parser error.

**RE:** [Level discovery and INF grammar](MAP_SUBPROJECT.md#L21-L41) · [SCP command catalog](SCRIPTING_REFERENCE.md#L92-L223) · [INF converter](tools/inf/README.md)

- `0x72BF5E` enumerates `game_inf/levels` (`0xC28F64`), checks `level.inf` via `0x41CC99`, reads `MultiPlayerName`. Cache `0xC681BC`, consumers `0x7CEF0A` and `0x7CD3F1`. Missing empire section was linked to `0x72C5EB`. Map config lookup `0x72DF01`.
- `0x4242EC` identifies binary INF magic `0xFFFFA5AD`. Text tokenizer `0x427770`, tree builder `0x424AC1`, section finder `0x42B660`, error path `0x423BB0` → `0x42A8AC`. Preserve CRLF; quote names containing `#` because the tokenizer treats it as preprocessing syntax.

### Campaign names

**Steam language selection (metadata):** [App 294770](https://api.steamcmd.net/v1/info/294770) has language-specific Windows depots 294772–294776 (English, French, German, Spanish, Italian). Local `appmanifest_294770.acf` reports `english` in both `UserConfig` and `MountedConfig` despite German text files also being present. Folder presence alone does not establish the active language. `load_config` does not select a language.

**Installer (source and isolated tests):** [Find-Language](assets/release-1.1/Setup.ps1) prefers `MountedConfig` over `UserConfig`, then uses a unique text set or matching `GFX_<language>` folder and prompts on ambiguity. GameText paths use E/G/F/I/S. `Merge-Names` preserves existing entries and uses local `INIT_*` and `PR_N_MINEL` labels when present. The backup index records the selected language. Tests used the known executable with simulated language depots; other executable hashes and gameplay are unverified.

**Steam English, verified in-game 2026-12-13:** the player confirmed Interceptor labels in Earth 2 and restored hero names throughout the campaign after installing only the English localization table. The [multilingual data](assets/release-1.1/CampaignNames.tsv) reproduces that table byte-for-byte from the stock English patch file. No script or hook change was required.

**Steam test trigger (script evidence):** Earth 2, “Mopping Up”: first wave follows a player squad reaching a solar distance greater than Mars's plus 1,000. Alternate trigger: fewer than three player squads before that objective. Both issue `VC_1_2_4` and spawn Martian fighters named via `JAPAN_941/942` (Interceptor).

**Observed in local data, 2026-12-13:** Steam LOI (English/German) vs Russian 1.07 at a separate installation.

- 79 paired `Game_Inf/Levels/Episode*/*.scp` files per install. Packed SCP: little-endian uncompressed length at byte 0, zlib stream at byte 4. In 23 files, 124 `CreateEntity` Name values refer to 116 keys, `#iJAPAN_941#` through `#iJAPAN_1056#`. None of those keys is defined in either installed Steam language's checked GameText tables. Counts include `cheat.scp`; static occurrences do not imply execution. Other names use valid keys (e.g. `MAINUNIT_24`) or literals.
- The 23 paired bodies match after normalizing the JAPAN references and editor selection/expansion flags. Russian scripts resolve 123 of 124 uses via 42 keys in `Gametext_R.txt`. Key numbers cannot be copied directly. `JAPAN_1049` maps to two older names (`028/034`), as does `1055` (`041/043`). `1028` is the Darzok minelayer, absent in both checked releases. Japanese-only fields in map INFs are a separate case.
- Example: `Episode2 m2a/Ep2m2.scp`, Steam SHA-256 `eefbf7662e55acc71843798252091e2b01b66e1aa3c2e8c949d99c86d64d7fe0` (REA archived trace) vs 1.07 `ead7e9345eaa280fa81c3652e76b2358ac02d42d8e463c312da5e7a70034968d` (archived trace). Hero entries: Steam `1003/1004` = Russian `103/102` = Jack Garner/Nilea Cortilliari. Steam `Ep2m2_old.scp` preserves literal names. This does not date the change to a specific patch; no retail 1.0 comparison.
- **Fix:** append `[JAPAN_N]` plus a value to the language-specific `GAMETEXT_PATCH_*.txt` referenced by `GameText/gametexts.inf`. Four labels use Steam `INIT_05/07/08/12`, 14 use older Steam literals, 97 use proposed translations (including the two shared keys), one uses `PR_N_MINEL`. Runtime confirmation validates the lookup mechanism, not the historical wording of every entry. Separate unrelated missing `MAINUNIT_77` is a jump-node label in Episode 4 mission 1.

