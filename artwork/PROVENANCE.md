# Procedural bezel provenance

`frontal-hd.bmp` is an original procedural design created for this project in
October 2026, with design direction and approval by Andrew Silverman and
implementation assistance from OpenAI Codex. It depicts a dark molded-plastic
frame with four geometrically symmetric openings. It is a contemporary design,
not a reproduction or claim of authentic original cabinet artwork.

The source archive includes the generator at `tools/generate_bezel.py`. It
constructs the image using analytic rounded rectangles, diffuse shading,
edge rolls and seeded isotropic grain. The generator reads no reference images,
photographs, textures, fonts, game graphics, ROMs or media. Opening sizes are
numerical layout choices fitted to the emulator's displayed regions. No earlier
bezel contours were traced or sampled. No third-party artwork is incorporated.

The image contains only generated frame colors and exact RGB `(255,0,255)`
transparent-key pixels. It is a 1440x1080, uncompressed 24-bit BMP.

Canonical SHA-256:

```text
29bc3c03e7bbcbff2dd7f3cc30b8215b6daa7a7707220f923725bc6caf39718e
```

To regenerate from the repository root:

```sh
python -m pip install numpy Pillow
python tools/generate_bezel.py /path/to/output/frontal-hd.bmp
```

The canonical bitmap was reproduced with Python 3.14, NumPy 2.4.4 and Pillow
12.2.0. Other numerical-library versions may affect pixel rounding; compare
the printed SHA-256 when reproducing the exact supplied file.

This records the asset's construction and input provenance. It does not assert
copyright registration or a finding about the copyright eligibility of
procedurally generated artwork, and grants no rights in the original game.
