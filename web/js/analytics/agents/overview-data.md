# overview-data.js

The overview and type tiles share the same file statistics. Tiles stay in configuration type order while the overview ranks types by file count, keeping the tile order for ties. Missing server statistics stay absent so the view can distinguish unavailable measurements from zero.

Size ranges use powers of two because a few large files can dwarf the rest. The chart keeps the existing eight-column maximum by widening size ranges or folding the deepest paths into the last depth column. Symlinks count for placement but their stored size measures a path, so they are excluded from size ranges.
