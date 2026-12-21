# Billboard Card World (W32, Windows)

An optional 3D authored show level can set world_cards with schema
billboard-card-world-v1 and declare a standard show_timeline. Existing
3D previews, flat plates, match control, and old cameras omit this feature.

Use an adjacent project RGBA PNG atlas, dimensions 64--3840 x 64--2160,
columns/rows 1--16, 1--64 variants per style row. Art indices use
art + style * variant_stride. Every one of the four style ranges must fit
and the atlas cells need edge padding. Use no more than 32 inline cards;
prefer cards_file for up to 1000 cards. This separate strict JSON array
is limited to 512 KiB; normal presentation file limits are unchanged.
Position and height use cm; orientation uses millidegrees. The supported
world coordinate box is +/-18 km per axis. A card can face camera yaw or
keep its authored fixed orientation, and can have replay-relative reveal
ticks and base opacity. Data is read only; starts are not hardcoded to a film.

The camera uses the existing W6/W8 authored timeline. Only opted-in card
worlds may explicitly increase world_far_m (400--18000). Take keys accept
roll_tenths_degrees (-180..180); default roll zero is unchanged.
Long-range preview adjusts its near clip to 0.6 m for depth stability.
Turn world_cards.enabled off without changing the long-range shot, to
make a true render-control comparison.

The single indexed drawable uses transparent blend, depth test and no depth
write. CPU uses a bounded camera/frustum list, camera-distance buckets for
budget accounting and a stable exact far-to-near sort (author ID breaks ties);
the visible cap admits near cards first. Optional near_lod_percent/far_lod_percent
classify bands using fade_end_m, and far_stride gently thins only IDs outside
the far band. This is an independent textured-card batch; it does not replace
the W1 gltf static opaque instance pool or scene_models interface.

Atmospheric wash is exponential by distance. Set fade_start_m/fade_end_m,
wash_distance_m, foot_softness_cm and air_rgb. Optional second-stage horizon
wash: horizon_rgb (24-bit sRGB, default = air_rgb), horizon_distance_m
(50–18000, default 15000) and horizon_mix_percent (0–100, default 0; 70
matches the OpenShanshui reference strength). Optional unified night/shadow
multiply: night_rgb (default 0x243040) and night_mix_percent (0–100, default
0). Defaults 0 leave the single-stage output untouched. Card-foot fading
blends toward the fog/background; it is **not** the W33 cloud sea. The
picture source, camera, and alpha masks remain wholly original (see
`tools/cinema/billboard-card-world-v1/`). No Windows-to-mobile portability or
full reference-film reproduction is implied.
