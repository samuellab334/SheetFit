# SheetFit press brake preview

Open the Press Brake tab beside Stock Order. Use Add Parts to load a project or DXFs. Double-click a part or select it and click Open Bend Simulation. The viewer opens in your default browser from a temporary local file. Use a modern browser such as Edge or Chrome. No server is required. Close the viewer before quitting SheetFit. Edits only last in the current viewer tab.

Use Play, Next bend and Earlier or Later. Zoom with the wheel. Move Section to inspect a different slice. The dotted line on the flat pattern shows the location. The top view uses orange for Down, blue for Up and teal for the selected line. The punch is always drawn above the sheet. The DXF directions refer to the flat pattern.

## Check the inputs

- Use a DXF in millimetres with OUTER_LOOP, INTERIOR_LOOPS and straight UP_CENTERLINES or DOWN_CENTERLINES. The viewer approximates arcs with chords. It has a limited fallback for layer 0.
- Put the matching PDF beside the DXF with the same name. The cut-list importer also looks for it in the ZIP or folder. The preview reads PDFs up to 4 MB using the two tested export layouts. It does not read scans. View PDF lets you check the source. Loading a replacement drawing resets the sequence and angle edits.
- Check the material thickness. Standalone DXFs require manual entry.
- DXF line IDs and their initial order are independent of drawing numbers. The initial order is file order, not a recommended bend sequence. Matching requires consistent direction counts and a unique angle and radius for each direction. Collinear fragments can be grouped when confirmed by those counts. Verify all associations and confirm angles are rotations from flat. Enter missing rotations manually. Radius is shown for reference only.
- Change the example tool values to compare simple profiles. Angles for the punch and die are included angles. The gap field sets a warning threshold, not an acceptance limit.

## Scope

This is a visual planning aid only. It cannot verify setup safety or generate a press program. The profile uses rigid strips and sharp hinges. It samples the stroke at intervals of at most 2 degrees for the selected slice. It checks shoulder reach, angle compatibility, earlier flanges against simplified tools and nonadjacent sheet segments against one another. Overlap and minimum distances are estimates. Intended contacts at the two active legs are excluded. Between-sample contact can be missed.

Only earlier parallel folds crossing the connected strip are shown. Other sections and folds, real tool radii, bend allowance, stretch, springback, tooling segments, goosenecks, holders, frame, backgauge, motion between setups and machine limits are outside this model. No tonnage, ram depth, safe sequence or machine clearance is certified.
