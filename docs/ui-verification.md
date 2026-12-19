# Desktop interface verification

Release build on Arch Linux with Qt 6.12.1. The desktop tests used real Qt widget interactions with Qt's offscreen platform at 760 × 570 for the main window and 760 × 650 for the inspector. The same workflow passed with the default palette and a simulated dark system palette. The standalone executable launched offscreen and stayed open until stopped. Native window-manager dialogs were outside this test run because Xvfb could not bind a display socket in the sandbox.

## Interaction results

| Control | Observed result |
| --- | --- |
| Add Files | The file picker accepted two files and the queue displayed both names and sizes. |
| Compression method | Selecting Store disabled the chain level. Selecting the hybrid enabled it. |
| Hash chain level | The level picker accepted Fast. |
| Create Archive | The save dialog created `demo.marc`. The table reported the hybrid and Store fallback, and the status bar displayed elapsed time. |
| Open Archive | Reopened the archive and showed the processing time. Opening a malformed file showed a warning and retained the active archive. |
| File table | Selecting the first row enabled Extract Selected and supplied that row to Inspect. |
| Extract Selected | The first file was written byte for byte. The second file was absent. |
| Extract All | Both files were written byte for byte. A second extraction produced a destination conflict warning. |
| Inspect | Opened the selected entry's sample in the LZ77 tab. |
| Use Text | Applied an eight-byte text sample to both tabs. Enter applied an empty sample and displayed the empty state. |
| Load File Sample | The picker opened a binary fixture and the sample label showed its name. |
| Match finder | Hash Chain and Brute Force were both selected, and the table reported their different candidate counts. |
| LZ77 Previous, Next, Reset | Moved to the preceding and following encoder events and returned to step one. Both finders reached the final step. |
| Huffman tab | Opened from the tab bar and displayed the priority queue and frequency table. |
| Huffman Previous, Next, Reset | Moved through node selection and merging, displayed the expected final bitstream, and returned to step one. |
| Huffman tree | Left and Right collapsed and expanded the root using the keyboard. |
| Focus, dialog dismissal | Tab advanced focus in the inspector. Escape dismissed the inspector and the malformed archive warning. |

## Design decisions

- The native toolbar and archive table organize the workflow around the files and preserve desktop keyboard behavior.
- System text is used for controls. The fixed-width font aligns offsets, bytes, tokens, and codes for comparison.
- The system highlight identifies the current match and selected tree nodes. Underlining identifies candidate bytes and bold text marks the current step.
- The file table takes the available space. In the inspector, tighter step controls leave space for the byte grid and tree, with scrollable views for longer lists.
- The application name is text. The algorithm displays draw their content from the real samples and encoder events.

## Delivery gate

### Hard gate

- R-02 PASS. Source and interface copy contain no em dashes.
- R-03 PASS. The supported resizable Linux desktop views were rendered at the compact sizes listed above. Mobile is outside the target.
- R-17 PASS. Archive metrics and inspector counters come from file data and encoder events.
- R-18 PASS. The application contains no testimonial content.
- R-23 PASS. The supplied brief specifies the toolbar and tabs. The app uses its text name and native widgets.
- R-24 PASS. The two tabs open their implemented views and all toolbar actions have real destinations.
- R-25 PASS. Active selection text is checked against the palette highlight and adjusted to at least 4.5:1. Normal text uses Qt's native foreground and background colors.
- R-26 PASS. The interaction results cover all application buttons and selectors.
- R-27 PASS. The window shows an empty queue, reports work in the status bar, and presents operation errors. Both replays have empty-sample states.
- R-28 PASS. No FAQ is included.
- R-32 PASS. Native widgets retain their focus outlines. The workflow exercises Tab, Enter, Escape, and tree navigation by keyboard.
- R-33 PASS. The views are implemented in C++ widget source.
- R-34 PASS. The desktop interaction sequence passed with both tested system palettes.
- R-35 PASS. The application built and launched. The per-control results above record the desktop interactions.
- R-36 PASS. The benchmark CSV contains measured values. The UI derives counts and timings from the current operation.
- R-37 PASS. The design follows the brief's native Qt Widgets direction for a HUST algorithm demonstration.
- R-38 PASS. The initial text sample is visible and editable. Data displays derive from that sample or a selected file.
- R-39 PASS. Actions, menus, fields, and tabs use native controls with accessible names or visible labels. The views have no continuous motion.
- R-40 PASS. This Qt desktop application uses no HTML, browser media, or third-party scripts. Reported timing figures are measured.

### Purpose gate

- R-01 PASS. The system highlight marks the selected bytes and nodes.
- R-04 PASS. Toolbar actions use descriptive text labels.
- R-06 PASS. Fixed-width glyphs align offsets, byte values, and binary codes.
- R-07 PASS. Grid lines appear in tables to associate bytes with offsets.
- R-08 PASS. Arrows communicate chain and queue order within the algorithm data.
- R-09 PASS. File state and replay progress use ordinary labels.
- R-10 PASS. Views use native opaque surfaces.
- R-12 PASS. Elevation follows native desktop window behavior.
- R-13 PASS. The single system accent is used for selection and current operations.
- R-14 PASS. Files and algorithm states use tables, a tree, and scrollable outputs.
- R-19 PASS. The user advances replay frames explicitly.
- R-22 PASS. Byte grids and tree data provide the visual content.

### Liveliness

- Dials PASS. ENERGY 1 / RHYTHM 2 / MOTION 1.
- Consistency PASS. The archive table is quiet, the two algorithms have distinct compositions, and replay changes are immediate.
- Focal point PASS. The archive centers on the file list. Each inspector tab centers on its active match or tree.
- Whitespace PASS. The spacing separates settings and step controls from the algorithm outputs.
- Accent PASS. The system selection color identifies active rows, bytes, and tree nodes.
- Identity motif PASS. Byte values, explicit offsets, bits, and tree edges carry the same technical vocabulary across the inspector.
- Design read PASS. The desktop teaching-tool direction and three dials were declared before building the interface.

### Craftsmanship and quality locks

- C-1 PASS. Design decisions above explain the layout, typography, states, and accent.
- C-2 PASS. The click-through exercised every application control.
- C-3 PASS. The views contain the file workflow and the two requested algorithm replays.
- C-4 PASS. The tested desktop sizes and palettes preserved layout. Tests exercised empty, success, and error states.
- C-5 PASS. The archive and inspector obtain their metrics from the files and encoder operations.
- R-05 PASS. The table, byte grid, and tree use layouts based on their data.
- R-11 PASS. Widget shapes and borders follow the native Qt style.
- R-15 PASS. Actions name their results, such as Create Archive and Extract Selected.
- R-16 PASS. Status messages describe actual operations and feedback.
- R-20 PASS. The visual identity comes from inspectable byte offsets and real algorithm state.
- R-21 PASS. The application uses the platform palette and works with the tested light and dark settings.
- R-29 PASS. The views use native neutrals and the system selection accent.
- R-30 PASS. The desktop composition follows the project brief with original algorithm views.
- R-31 PASS. The design decisions above state the reasons for layout, accent, type, spacing, and assets.
