# activity-grid.css

The activity grid observes the width of `.activity-ticks` to fit the date labels. Reserve one row before any labels exist so inserting them leaves the observed height unchanged. The container owns the label font size so its `1lh` row follows the same typography as the labels, including when text size changes.
